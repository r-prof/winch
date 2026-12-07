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

# Work next to the vendored tree, so that the final swap is a rename on one file system.
tmp=$(mktemp -d ./libbacktrace.tmp.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
# dash skips the EXIT trap when a signal kills the script, so turn signals into a normal exit.
trap 'exit 1' INT TERM HUP

git init -q --bare "$tmp/git"
git -C "$tmp/git" fetch -q --depth 1 "$url" "$rev"
sha=$(git -C "$tmp/git" rev-parse FETCH_HEAD)

# Extract and patch in the temporary directory, a failure leaves the vendored tree and the commit file untouched.
mkdir "$tmp/libbacktrace"
git -C "$tmp/git" archive "$sha" | tar -x -C "$tmp/libbacktrace"
patch -p1 -d "$tmp/libbacktrace" < libbacktrace.patch
# A patch that applied with fuzz or offset can leave backup files, and a partly applied one leaves rejects.
leftover=$(find "$tmp/libbacktrace" -name '*.orig' -o -name '*.rej')
if [ -n "$leftover" ]; then
  echo "libbacktrace.patch did not apply cleanly, left behind:" >&2
  echo "$leftover" >&2
  exit 1
fi

rm -rf libbacktrace
mv "$tmp/libbacktrace" libbacktrace
echo "$sha" > libbacktrace.commit

echo "Imported $url@$sha"
