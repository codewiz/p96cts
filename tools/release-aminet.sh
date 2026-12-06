#!/bin/bash
# SPDX-License-Identifier: 0BSD
#
# Upload a release to Aminet: the p96cts-X.Y.lha attached to the tag's GitHub
# release, as p96cts.lha, and the p96cts.readme packed inside it, by anonymous
# FTP to the new/ directory, from where Aminet's moderators publish them as
# dev/misc/p96cts.
#
#   tools/release-aminet.sh TAG [--confirm]
#
# The files go to tmp/TAG/. The readme must name TAG's version. Without
# --confirm it only prints what it would upload.

set -Eeuo pipefail
trap 'echo "$0: line $LINENO: $BASH_COMMAND failed" >&2' ERR

if [ $# -lt 1 ] || [ $# -gt 2 ] || { [ $# -eq 2 ] && [ "$2" != --confirm ]; }; then
    echo "Usage: $0 <tag> [--confirm]" >&2
    exit 1
fi

tag=$1 confirm=${2-}
remote=codewiz
aminet=ftp://main.aminet.net/new/

cd "$(dirname "$0")/.."

die() {
    echo "$0: $*" >&2
    exit 1
}

[[ $tag =~ ^v[0-9]+\.[0-9]+(\.[0-9]+)?$ ]] || die "$tag: not a vX.Y release tag"
ver=${tag#v}
repo=$(git remote get-url "$remote" | sed -E 's#^.*github\.com[:/]##; s#\.git$##')

dir=tmp/$tag
rm -rf "$dir"
mkdir -p "$dir"
gh release download "$tag" -R "$repo" -p "p96cts-$ver.lha" -O "$dir/p96cts.lha" ||
    die "no p96cts-$ver.lha on the $tag release"
lha pq "$dir/p96cts.lha" P96CTS/p96cts.readme > "$dir/p96cts.readme"

grep -q "^Version: *$ver\$" "$dir/p96cts.readme" ||
    die "$dir/p96cts.readme does not say Version: $ver"

ls -l "$dir/p96cts.lha" "$dir/p96cts.readme"

if [ "$confirm" != --confirm ]; then
    echo "Dry run: add --confirm (CONFIRM=yes with make) to upload them to $aminet."
    exit 0
fi

# The .lha first: Aminet pairs it with the readme of the same name.
curl -sS --connect-timeout 30 -T "$dir/p96cts.lha" "$aminet"
curl -sS --connect-timeout 30 -T "$dir/p96cts.readme" "$aminet"
echo "uploaded $tag to $aminet: it appears as dev/misc/p96cts after moderation"
