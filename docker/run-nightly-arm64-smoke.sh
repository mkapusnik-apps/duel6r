#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 4 || ! "$3" =~ ^[0-9a-f]{40}$ ]]; then
    echo "Usage: $0 TOOL_IMAGE CANDIDATE_TAR_GZ SOURCE_SHA NEW_EVIDENCE_DIRECTORY" >&2
    exit 2
fi
image="$1" archive="$2" source_sha="$3" evidence="$4"
mkdir "$evidence"

root="$(cd "$(dirname "$0")/.." && pwd)"
archive="$(realpath "$archive")"
evidence="$(realpath "$evidence")"
{
    printf 'source_sha=%s\nimage_reference=%s\n' "$source_sha" "$image"
    host_arch="$(uname -m)"
    daemon_arch="$(docker info --format '{{.Architecture}}')"
    printf 'host_arch=%s\ndaemon_arch=%s\n' "$host_arch" "$daemon_arch"
    if [[ "$host_arch" != aarch64 || ( "$daemon_arch" != aarch64 && "$daemon_arch" != arm64 ) ]]; then
        echo "Native ARM64 runner and Docker daemon required; emulation is not a pass."
        exit 1
    fi
    docker image inspect --format 'image_id={{.Id}} architecture={{.Architecture}}' "$image"
    test "$(docker image inspect --format '{{.Architecture}}' "$image")" = arm64
    # This hosted runner has a local daemon. Only the read-only checkout and
    # archive, and a fresh directory for evidence, are visible to the container.
    timeout -k 5s 160s docker run --rm --init --network none --user "$(id -u):$(id -g)" \
        -v "$root:/smoke:ro" -v "$archive:/input/duel6r-linux-aarch64.tar.gz:ro" \
        -v "$evidence:/evidence" --entrypoint timeout "$image" --kill-after=5s 145s \
        python3 -B /smoke/docker/nightly-native-smoke.py smoke linux-aarch64 \
        /input/duel6r-linux-aarch64.tar.gz "$source_sha" /evidence/observations
} 2>&1 | tee "$evidence/runner.log"
