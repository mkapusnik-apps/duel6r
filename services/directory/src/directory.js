import { createHash, randomBytes, timingSafeEqual } from 'node:crypto';
import { FieldPath, Timestamp } from '@google-cloud/firestore';

export const LEASE_MS = 60_000;
export const PAGE_SIZE = 25;
export const MAX_BODY_BYTES = 2048;
const idPattern = /^[a-f0-9]{32}$/;
const tokenPattern = /^[a-f0-9]{64}$/;
const encodedNamePattern = /^[A-Za-z0-9_-]{2,86}$/;
const forbiddenNameCharacters = /[\u0000-\u001f\u007f-\u009f\u061c\u200e\u200f\u2028-\u202e\u2066-\u2069]/u;
const nameDecoder = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true });

export class DirectoryError extends Error {
  constructor(status) { super('Directory request failed.'); this.status = status; }
}

function requireValue(condition, status = 400) {
  if (!condition) throw new DirectoryError(status);
}

function exactKeys(value, keys) {
  return value && typeof value === 'object' && !Array.isArray(value)
    && Object.keys(value).length === keys.length && keys.every(key => Object.hasOwn(value, key));
}

// The endpoint is data, never a URL fetched by the directory. Reject special-use
// destinations, but do not mistake public-unicast or a private .255 for broadcast.
function validAddress(address) {
  if (typeof address !== 'string') return false;
  const parts = address.split('.');
  if (parts.length !== 4 || !parts.every(p => /^(0|[1-9][0-9]{0,2})$/.test(p) && Number(p) <= 255)) return false;
  const [a, b] = parts.map(Number);
  return a !== 0 && a < 224 && !(a === 169 && b === 254);
}

export function validateListing(value) {
  const legacy = ['sessionId', 'address', 'port', 'mode', 'players', 'capacity', 'passwordRequired', 'phase'];
  const old = exactKeys(value, legacy);
  requireValue(old || exactKeys(value, [...legacy, 'hosting', 'protection', 'admission']));
  requireValue(typeof value.sessionId === 'string' && idPattern.test(value.sessionId) && value.sessionId !== '0'.repeat(32));
  const hosting = old ? 'player-hosted' : value.hosting;
  requireValue(['player-hosted', 'dedicated'].includes(hosting));
  const dedicated = hosting === 'dedicated';
  requireValue(dedicated ? validFrontend(value.address) : validAddress(value.address));
  requireValue(Number.isInteger(value.port) && value.port >= 1 && value.port <= 65535);
  requireValue(['deathmatch', 'predator', 'teams'].includes(value.mode));
  requireValue(Number.isInteger(value.capacity) && value.capacity >= 1 && value.capacity <= 15);
  requireValue(Number.isInteger(value.players) && value.players >= (dedicated && value.phase === 'idle' ? 0 : 1) && value.players <= value.capacity);
  requireValue(typeof value.passwordRequired === 'boolean');
  const protection = old ? (value.passwordRequired ? 'password' : 'none') : value.protection;
  const admission = old ? (value.phase === 'closed' ? 'closed' : value.players === value.capacity ? 'full' : 'open') : value.admission;
  requireValue(protection === (value.passwordRequired ? 'password' : 'none'));
  requireValue((dedicated ? ['idle', 'lobby', 'first-round', 'started', 'final-round', 'closed', 'reserved', 'cleanup'] : ['lobby', 'first-round', 'started', 'final-round', 'closed']).includes(value.phase));
  requireValue(['open', 'full', 'closed', 'busy'].includes(admission));
  requireValue(admission !== 'open' || value.players < value.capacity);
  requireValue(admission !== 'full' || value.players === value.capacity);
  requireValue(value.phase !== 'idle' || (value.players === 0 && admission === 'open'));
  requireValue(value.phase !== 'reserved' || admission === 'closed');
  requireValue(value.phase !== 'closed' || admission === 'closed');
  requireValue((value.phase === 'cleanup') === (admission === 'busy'));
    return { ...value, hosting, protection, admission };
}

// The optional wire fields use unpadded base64url for UTF-8 names.
// It is safe for old JSON readers that cannot skip escaped strings.
function decodeName(value) {
  if (typeof value !== 'string' || !encodedNamePattern.test(value)) return undefined;
  const bytes = Buffer.from(value, 'base64url');
  if (bytes.length === 0 || bytes.length > 64 || bytes.toString('base64url') !== value) return undefined;
  try {
    const name = nameDecoder.decode(bytes);
    if (!forbiddenNameCharacters.test(name)) return name;
  } catch { /* Invalid UTF-8. */ }
}

function validateSessionName(value) {
  const name = decodeName(value);
  return name !== undefined && /[^\p{White_Space}]/u.test(name) ? value : undefined;
}

function validateRoster(value, occupancy) {
  if (!Array.isArray(value) || value.length > 15 || value.length > occupancy) return undefined;
  for (const item of value) if (decodeName(item) === undefined) return undefined;
  return value.slice();
}

function listingInput(value, connectedRoster) {
  if (!value || typeof value !== 'object' || Array.isArray(value)) return { listing: validateListing(value) };
  const { connectedPlayers, sessionName, ...core } = value;
  const listing = validateListing(core);
  return { listing, names: connectedRoster ? validateRoster(connectedPlayers, listing.players) : undefined,
    sessionName: listing.hosting === 'player-hosted' ? validateSessionName(sessionName) : undefined };
}

export function validFrontend(address) {
  if (typeof address !== 'string' || address.length > 253 || !address.length || address.toLowerCase() === 'localhost') return false;
  if (/^[0-9.]+$/.test(address)) return validAddress(address) && Number(address.split('.')[0]) !== 127;
  return address.split('.').every(label => label.length >= 1 && label.length <= 63
    && /^[a-z0-9](?:[a-z0-9-]*[a-z0-9])?$/i.test(label));
}

function digest(value) { return createHash('sha256').update(value).digest('hex'); }

function publicListing(id, data, mixed = true, withRoster = false, withSessionName = false) {
  const listing = validateListing(data.listing);
  if (mixed && withSessionName && listing.hosting === 'player-hosted' && data.sessionNameRevision === data.revision) {
    const name = validateSessionName(data.sessionName);
    if (name !== undefined) listing.sessionName = name;
  }
  if (!mixed) { delete listing.hosting; delete listing.protection; delete listing.admission; }
  // Older writers may retain unknown document fields while incrementing the
  // revision. Never present that old roster as part of their replacement.
  if (mixed && withRoster && data.rosterRevision === data.revision) {
    const names = validateRoster(data.rosterNames, listing.players);
    if (names !== undefined) listing.connectedPlayers = names;
  }
  return { id, ...listing, expiresAt: data.expiresAt, revision: data.revision };
}

export class Directory {
  constructor(db, { now = Date.now, collection = 'directoryListings', connectedRoster = false } = {}) {
    this.db = db;
    this.now = now;
    this.connectedRoster = connectedRoster === true;
    this.listings = db.collection(collection);
    this.limits = db.collection(`${collection}Limits`);
  }

  // Shared fixed-window quotas bound admitted operations across stateless instances.
  // Rejected requests still perform quota transactions. Deployment ingress and
  // scaling limits must bound that work; these quotas are not a database DoS shield.
  // These are deliberately global limits for a small directory, not identities.
  // A busy or abused directory may become unavailable; gameplay remains separate.
  async quota(kind) {
    const maximum = { read: 240, register: 30, mutate: 600 }[kind];
    requireValue(maximum !== undefined);
    const ref = this.limits.doc(kind);
    await this.db.runTransaction(async tx => {
      const doc = await tx.get(ref);
      const window = Math.floor(this.now() / 60_000);
      const count = doc.exists && doc.data().window === window ? doc.data().count : 0;
      requireValue(count < maximum, 429);
      tx.set(ref, { window, count: count + 1 });
    }, { maxAttempts: 3 });
  }

  async register(input, mixed = false) {
    const { listing, names, sessionName } = listingInput(input, this.connectedRoster);
    requireValue(mixed || listing.hosting === 'player-hosted');
    await this.quota('register');
    const id = randomBytes(16).toString('hex');
    const ownerToken = randomBytes(32).toString('hex');
    const expiresAt = this.now() + LEASE_MS;
    const data = { listing, ownerHash: digest(ownerToken), revision: 1, expiresAt,
      leaseExpiry: Timestamp.fromMillis(expiresAt) };
    // Keep names in one top-level leaf for index exemption, not inside an indexed map.
    if (names !== undefined) {
      data.rosterNames = names;
      data.rosterRevision = data.revision;
    }
    if (sessionName !== undefined) {
      data.sessionName = sessionName;
      data.sessionNameRevision = data.revision;
    }
    await this.listings.doc(id).create(data);
    return { ...publicListing(id, data), ownerToken,
      ...(listing.hosting === 'player-hosted' ? { sessionNameSupported: true } : {}),
      ...(this.connectedRoster ? { connectedRosterSupported: true } : {}) };
  }

  async mutate(id, ownerToken, revision, input, mixed = false) {
    requireValue(typeof id === 'string' && idPattern.test(id));
    requireValue(typeof ownerToken === 'string' && tokenPattern.test(ownerToken), 401);
    requireValue(Number.isSafeInteger(revision) && revision >= 1);
    const { listing, names, sessionName } = input === null ? { listing: null } : listingInput(input, this.connectedRoster);
    await this.quota('mutate');
    const ref = this.listings.doc(id);
    return this.db.runTransaction(async tx => {
      const doc = await tx.get(ref);
      const data = doc.data();
      // Same response for a nonexistent, expired, or incorrectly owned listing.
      requireValue(doc.exists && data.expiresAt > this.now()
        && timingSafeEqual(Buffer.from(data.ownerHash, 'hex'), Buffer.from(digest(ownerToken), 'hex')), 401);
      requireValue(data.revision === revision, 409);
      const original = validateListing(data.listing);
      requireValue(mixed || original.hosting === 'player-hosted');
      if (listing === null) { tx.delete(ref); return null; }
      requireValue(listing.sessionId === data.listing.sessionId);
      // A session password is fixed until session end, including lobby return.
      requireValue(listing.passwordRequired === data.listing.passwordRequired);
      requireValue(listing.hosting === original.hosting && listing.protection === original.protection);
      const expiresAt = this.now() + LEASE_MS;
      const replacement = { ...data, listing, revision: revision + 1, expiresAt,
        leaseExpiry: Timestamp.fromMillis(expiresAt) };
      delete replacement.roster;
      delete replacement.rosterNames;
      delete replacement.rosterRevision;
      if (names !== undefined) {
        replacement.rosterNames = names;
        replacement.rosterRevision = replacement.revision;
      }
      // Negotiation can supply the first valid name after registration. Once
      // accepted it belongs to this lease, even when a renewal omits it or an
      // older writer advanced the revision without republishing it.
      const currentName = original.hosting === 'player-hosted' ? validateSessionName(data.sessionName) : undefined;
      const acceptedName = currentName ?? sessionName;
      if (acceptedName !== undefined) {
        replacement.sessionName = acceptedName;
        replacement.sessionNameRevision = replacement.revision;
      } else {
        delete replacement.sessionName;
        delete replacement.sessionNameRevision;
      }
      tx.set(ref, replacement);
      return { ...publicListing(id, replacement),
        ...(listing.hosting === 'player-hosted' ? { sessionNameSupported: true } : {}),
        ...(this.connectedRoster ? { connectedRosterSupported: true } : {}) };
    }, { maxAttempts: 3 });
  }

  async list(cursor, mixed = false) {
    let position;
    if (cursor !== undefined) {
      requireValue(typeof cursor === 'string' && cursor.length <= 64);
      requireValue(mixed === cursor.startsWith('m2_'));
      const match = /^([0-9]{1,16})-([a-f0-9]{32})$/.exec(mixed ? cursor.slice(3) : cursor);
      requireValue(match !== null && Number.isSafeInteger(Number(match[1])));
      position = { expiry: Number(match[1]), id: match[2] };
    }
    await this.quota('read');
    const now = this.now();
    // The index excludes expired history before the result limit is applied.
    // Renewals can move a row forward across pages. Identity is the stable ID,
    // not a row position; a traversal is a live view, not a frozen snapshot.
    let query = this.listings.where('leaseExpiry', '>', Timestamp.fromMillis(now))
      .orderBy('leaseExpiry').orderBy(FieldPath.documentId()).limit(PAGE_SIZE + 1);
    if (position) query = query.startAfter(Timestamp.fromMillis(position.expiry), position.id);
    const snapshot = await query.get();
    const page = snapshot.docs.slice(0, PAGE_SIZE);
    const readTime = this.now();
    return {
      ...(mixed ? { contract: 'mixed-v2' } : {}),
      // Filter within each bounded page, preserving the cursor over all records.
      // Legacy readers can continue empty pages but never receive dedicated rows.
      listings: page.filter(doc => doc.data().expiresAt > readTime
        && doc.data().listing.protection !== 'invite' // Retired records expire; never reinterpret them.
        && (mixed || validateListing(doc.data().listing).hosting === 'player-hosted'))
        .map(doc => publicListing(doc.id, doc.data(), mixed, this.connectedRoster, true)),
      nextCursor: snapshot.size > PAGE_SIZE ? `${mixed ? 'm2_' : ''}${page.at(-1).data().expiresAt}-${page.at(-1).id}` : null
    };
  }
}
