#!/bin/sh
# Replaces src/vendor/libbacktrace by a commit of https://github.com/krlmlr/libbacktrace,
# a fork of https://github.com/ianlancetaylor/libbacktrace that builds under R CMD check,
# re-applies libbacktrace.patch, and records the imported commit in libbacktrace.commit.
#
# Usage: src/vendor/update-libbacktrace.sh [<branch, tag or full commit SHA>]

set -eu

url=https://github.com/krlmlr/libbacktrace
rev=${1:-main}

cd "$(dirname "$0")"

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

git init -q --bare "$tmp"
git -C "$tmp" fetch -q --depth 1 "$url" "$rev"
sha=$(git -C "$tmp" rev-parse FETCH_HEAD)

rm -rf libbacktrace
mkdir libbacktrace
git -C "$tmp" archive "$sha" | tar -x -C libbacktrace
patch -p1 -d libbacktrace --no-backup-if-mismatch < libbacktrace.patch
echo "$sha" > libbacktrace.commit

echo "Imported $url@$sha"
