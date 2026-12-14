# syntax=docker/dockerfile:1
FROM ubuntu:24.04

ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        wine wine64 xvfb xdotool imagemagick libgl1 libgl1-mesa-dri mesa-utils python3 \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /smoke
RUN mkdir -p tools/native_visual tests
COPY --chmod=0644 tools/native_visual/__init__.py tools/native_visual/common.py tools/native_visual/recognition.py tools/native_visual/
COPY --chmod=0644 tests/SharedArenaImageAssertions.py tests/
COPY --chmod=0644 docker/nightly-windows-smoke.py docker/nightly_local_play.py ./

USER 10001:10001
ENV PYTHONDONTWRITEBYTECODE=1
ENTRYPOINT ["timeout", "--kill-after=5s", "150s", "python3", "/smoke/nightly-windows-smoke.py"]
