#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 4 || ! "$3" =~ ^[0-9a-f]{40}$ ]]; then
    echo "Usage: $0 IMAGE NIGHTLY_ZIP SOURCE_SHA NEW_EVIDENCE_DIRECTORY" >&2
    exit 2
fi
image="$1" zip="$2" source_sha="$3" evidence="$4"
mkdir "$evidence"

container=""
transfer=""
phase="container-create"
cleanup() {
    local status=$?
    if [[ -n "$transfer" ]]; then rm -rf "$transfer"; fi
    if [[ -n "$container" ]]; then
        if ! timeout -k 5s 30s docker cp "$container:/tmp/evidence/." "$evidence/"; then
            echo "Could not retrieve container evidence." >&2
            if (( status == 0 )); then status=1; fi
        fi
        if ! timeout -k 5s 30s docker rm -f "$container" >/dev/null; then
            echo "Could not remove smoke container $container." >&2
            if (( status == 0 )); then status=1; fi
        fi
    fi
    if (( status == 0 )) && [[ ! -s "$evidence/passed-zip-sha256.txt" ]]; then
        echo "Smoke container returned without a success receipt." >&2
        status=1
    fi
    if (( status != 0 )); then rm -f "$evidence/passed-zip-sha256.txt"; fi
    printf 'phase=%s exit=%s\n' "$phase" "$status" | tee -a "$evidence/runner.log"
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

run() { timeout -k 5s "$@"; }
{
    printf 'source_sha=%s\nimage_reference=%s\n' "$source_sha" "$image"
    run 30s docker image inspect --format 'image_id={{.Id}}' "$image"
} >"$evidence/runner.log"
container="$(run 30s docker create --platform linux/amd64 --network none --init \
    "$image" /tmp/duel6r-nightly.zip "$source_sha")"
phase="transfer-zip"
# The runner checkout need not be visible on the Docker daemon host.
# Keep private input files readable to the container's unprivileged user.
transfer="$(mktemp -d)"
run 30s cp "$zip" "$transfer/duel6r-nightly.zip"
chmod 0644 "$transfer/duel6r-nightly.zip"
run 30s docker cp "$transfer/duel6r-nightly.zip" "$container:/tmp/duel6r-nightly.zip"
phase="run-smoke"
run 165s docker start --attach "$container" 2>&1 | tee "$evidence/container.log"
