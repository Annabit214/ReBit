#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p dist
docker build -t rebit-builder .
docker run --rm -v "$PWD:/src:ro" -v "$PWD/dist:/out" \
    -e OWNER="$(id -u):$(id -g)" rebit-builder sh assemble.sh
