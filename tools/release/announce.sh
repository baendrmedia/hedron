#!/bin/sh
# Announces a published build on the releases page (after its zips are on the shop and the product is published):
# what's new, "Get it: <shop>", where the source is, and Steinberg's ASIO logo and notices; with the three zips as
# Hedron-<system>-update.zip, which an installed Hedron (build 45 on) downloads and installs itself when Update is
# pressed. (Builds 44 and older look for Hedron-<system>.zip, which they'd unpack without the programs' execute
# rights: those names are never put there, so they open the shop's page instead.)
#   tools/release/announce.sh <n>      (n: the build tools/release/publish.sh made)
set -e
N="$1"
[ -n "$N" ] || { echo "usage: $0 <build number>"; exit 1; }
DEV_DIR=$(git rev-parse --show-toplevel)
cd "$DEV_DIR"
PUB_SRC="baendrmedia/hedron"
PUB_REL="baendrmedia/hedron-releases"
# where the builds go: HEDRON_OUT, else the folder named in ~/.hedron-out (one line), else ~/Desktop/Hedron
HEDRON_HOME="${HEDRON_OUT:-}"
[ -z "$HEDRON_HOME" ] && [ -f "$HOME/.hedron-out" ] && HEDRON_HOME=$(head -1 "$HOME/.hedron-out")
[ -n "$HEDRON_HOME" ] || HEDRON_HOME="$HOME/Desktop/Hedron"
OUT="$HEDRON_HOME/Builds/Build $N"
SHA=$(cat "$OUT/.commit" 2>/dev/null) || { echo "No $OUT/.commit: run tools/release/publish.sh first"; exit 1; }
SHOP=$(head -1 tools/release/shop-url.txt 2>/dev/null | tr -d '[:space:]')
[ -n "$SHOP" ] || SHOP="https://github.com/baendrmedia/hedron#get-it"
PREV=$(gh release list --repo "$PUB_REL" --limit 1 --json tagName --jq '.[0].tagName' 2>/dev/null || true)
WORK=$(mktemp -d)

# the releases page's own README and the logo it shows (once, or when they changed)
put_file() {   # put_file <local file> <path in the releases repository>
  OLD_SHA=$(gh api "repos/$PUB_REL/contents/$2" --jq .sha 2>/dev/null || true)
  NEW_SHA=$(git hash-object "$1")
  [ "$OLD_SHA" = "$NEW_SHA" ] && return 0
  B64=$(base64 < "$1" | tr -d '\n')
  if [ -n "$OLD_SHA" ]; then
    gh api -X PUT "repos/$PUB_REL/contents/$2" -f message="$2" -f content="$B64" -f sha="$OLD_SHA" > /dev/null
  else
    gh api -X PUT "repos/$PUB_REL/contents/$2" -f message="$2" -f content="$B64" > /dev/null
  fi
}
put_file Resources/asio-compatible.png asio-compatible.png
put_file tools/release/releases-readme.md README.md

# what's new: commit subjects since the previous published build
NOTES="$WORK/notes.md"
PREV_SHA=""
[ -n "$PREV" ] && PREV_SHA=$(gh release view "$PREV" --repo "$PUB_REL" --json body --jq .body | sed -n 's/^Commit: //p' | head -1)
if [ -f "tools/release/notes-$N.md" ]; then
  cp "tools/release/notes-$N.md" "$NOTES"     # written by hand (a long gap since the last build)
elif [ -n "$PREV_SHA" ] && git cat-file -e "$PREV_SHA" 2>/dev/null; then
  git log --format='- %s' "$PREV_SHA..$SHA" > "$NOTES"
else
  git log --format='- %s' -10 "$SHA" > "$NOTES"
fi
cat >> "$NOTES" <<NOTES

Get it: $SHOP

Source code (free, AGPLv3): https://github.com/$PUB_SRC/tree/build-$N

Commit: $SHA
NOTES
# Steinberg's ASIO Compatible logo and notices: the ASIO usage guidelines ask for them on every page offering the build
cat >> "$NOTES" <<'NOTICE'

<img src="https://raw.githubusercontent.com/baendrmedia/hedron-releases/main/asio-compatible.png" alt="ASIO Compatible" width="150">

ASIO is a registered trademark of Steinberg Media Technologies GmbH.
ASIO is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries.
NOTICE
# the title: the version (CMakeLists' project line, without a .0 at the end) and the build
VER=$(sed -n 's/^project(Hedron VERSION \([0-9][0-9.]*\).*/\1/p' CMakeLists.txt | sed 's/\.0$//')
# the zips, for the app's Update button
for P in Windows macOS Linux; do cp "$OUT/Hedron-$P.zip" "$WORK/Hedron-$P-update.zip"; done
gh release create "build-$N" --repo "$PUB_REL" --title "Hedron $VER, build $N" --notes-file "$NOTES" \
  "$WORK/Hedron-Windows-update.zip" "$WORK/Hedron-macOS-update.zip" "$WORK/Hedron-Linux-update.zip"
echo "published build-$N, with its zips for the app's Update button"
