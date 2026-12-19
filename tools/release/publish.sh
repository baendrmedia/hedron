#!/bin/sh
# Publishes the next build (run from the private repository, on a clean, committed tree):
#  1. the source: tools/release/export-public.sh puts it in the public repository, tagged build-<n> (the AGPL's
#     "source for every build");
#  2. the build: CI in the public repository (free there) builds that tag for Windows, macOS and Linux;
#  3. the zips for the shop: Hedron-Windows.zip, Hedron-macOS.zip and Hedron-Linux.zip in <builds folder>/Builds/Build <n> (and at its top, in place of the last ones), to upload there;
#     the builds folder is HEDRON_OUT, else the folder in ~/.hedron-out, else ~/Desktop/Hedron;
# Then upload the zips to the shop and publish the product there, and only then announce it:
#   tools/release/announce.sh <n>   the release on the releases page (what every installed Hedron's update check sees)
#   tools/release/publish.sh
# The shop's address is the first line of tools/release/shop-url.txt.
set -e
DEV_DIR=$(git rev-parse --show-toplevel)
PUB_SRC="baendrmedia/hedron"
PUB_REL="baendrmedia/hedron-releases"
PUBLIC_DIR="${HEDRON_PUBLIC_DIR:-$HOME/Code/hedron-public}"
cd "$DEV_DIR"
[ -z "$(git status --porcelain)" ] || { echo "Commit first: the build is made from what's committed."; exit 1; }
SHOP=$(head -1 tools/release/shop-url.txt 2>/dev/null | tr -d '[:space:]')
if [ -z "$SHOP" ]; then
  SHOP="https://github.com/baendrmedia/hedron#get-it"
  echo "No shop address in tools/release/shop-url.txt: the release points to $SHOP"
fi

PREV=$(gh release list --repo "$PUB_REL" --limit 1 --json tagName --jq '.[0].tagName' 2>/dev/null || true)
LAST=${PREV#build-}; [ -n "$LAST" ] || LAST=0
# (a build that was made but never announced has its number already: its tag is in the public repository)
MADE=$(git ls-remote --tags "https://github.com/$PUB_SRC.git" 'build-*' | sed -n 's#.*refs/tags/build-\([0-9][0-9]*\)$#\1#p' | sort -n | tail -1)
[ -n "$MADE" ] && [ "$MADE" -gt "$LAST" ] && LAST=$MADE
N=$(( LAST + 1 ))
SHA=$(git rev-parse HEAD)
echo "Publishing build $N from $SHA"

# 1. the source
VER=$(sed -n 's/^project(Hedron VERSION \([0-9][0-9.]*\).*/\1/p' CMakeLists.txt | sed 's/\.0$//')
tools/release/export-public.sh "$PUBLIC_DIR" "Hedron $VER, build $N"
(cd "$PUBLIC_DIR" && git tag "build-$N" && git push -q origin main "build-$N")

# 2. the build
gh workflow run Build --repo "$PUB_SRC" --ref "build-$N" -f build="$N"
RUN=""
for i in 1 2 3 4 5 6 7 8 9 10 11 12; do
  sleep 5
  RUN=$(gh run list --repo "$PUB_SRC" --workflow Build --branch "build-$N" --limit 1 --json databaseId --jq '.[0].databaseId')
  [ -n "$RUN" ] && break
done
[ -n "$RUN" ] || { echo "The build didn't start"; exit 1; }
gh run watch "$RUN" --repo "$PUB_SRC" --exit-status

# 3. the zips for the shop
# where the builds go: HEDRON_OUT, else the folder named in ~/.hedron-out (one line), else ~/Desktop/Hedron
HEDRON_HOME="${HEDRON_OUT:-}"
[ -z "$HEDRON_HOME" ] && [ -f "$HOME/.hedron-out" ] && HEDRON_HOME=$(head -1 "$HOME/.hedron-out")
[ -n "$HEDRON_HOME" ] || HEDRON_HOME="$HOME/Desktop/Hedron"
OUT="$HEDRON_HOME/Builds/Build $N"
WORK=$(mktemp -d)
mkdir -p "$OUT"
gh run download "$RUN" --repo "$PUB_SRC" --dir "$WORK"
for P in Windows macOS Linux; do
  (cd "$WORK/Hedron-$P" && zip -qry "$OUT/Hedron-$P.zip" .)
done

printf '%s\n' "$SHA" > "$OUT/.commit"
# the newest zips at the top of the builds folder too, in place of the last ones (a link to them stays the same)
for P in Windows macOS Linux; do cp "$OUT/Hedron-$P.zip" "$HEDRON_HOME/Hedron-$P.zip"; done
echo "Build $N is in $OUT. Upload the three zips to the shop, publish the product there, then run: tools/release/announce.sh $N"
