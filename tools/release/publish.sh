#!/bin/sh
# Publishes a finished CI build as an update: the built plugin, app and manual (no source) go to the public
# releases repository, tagged build-<run number>; Hedron's updater finds them there.
#   tools/release/publish.sh <run id>
set -e
RUN="$1"
REPO_SRC="baendrmedia/hedron"
REPO_PUB="baendrmedia/hedron-releases"
[ -n "$RUN" ] || { echo "usage: $0 <run id>"; exit 1; }
NUM=$(gh run view "$RUN" --repo "$REPO_SRC" --json number --jq .number)
SHA=$(gh run view "$RUN" --repo "$REPO_SRC" --json headSha --jq .headSha)
WORK=$(mktemp -d)
gh run download "$RUN" --repo "$REPO_SRC" --dir "$WORK"
for P in Windows macOS; do
  (cd "$WORK/Hedron-$P" && zip -qry "$WORK/Hedron-$P.zip" .)
done
# what's new: commit subjects since the previous published build
PREV=$(gh release list --repo "$REPO_PUB" --limit 1 --json tagName --jq '.[0].tagName' 2>/dev/null || true)
NOTES="$WORK/notes.md"
if [ -n "$PREV" ] && PREV_SHA=$(gh release view "$PREV" --repo "$REPO_PUB" --json body --jq .body | sed -n 's/^Commit: //p' | head -1) && [ -n "$PREV_SHA" ]; then
  gh api "repos/$REPO_SRC/compare/$PREV_SHA...$SHA" --jq '.commits[].commit.message | split("\n")[0] | "- " + .' > "$NOTES"
else
  gh api "repos/$REPO_SRC/commits?sha=$SHA&per_page=10" --jq '.[].commit.message | split("\n")[0] | "- " + .' > "$NOTES"
fi
printf '\nCommit: %s\n' "$SHA" >> "$NOTES"
# Steinberg's ASIO Compatible logo and notices: the ASIO licence asks for them on every page offering the Windows build
# (the logo, Resources/asio-compatible.png, and tools/release/releases-readme.md as README.md are in the releases
# repository's root)
cat >> "$NOTES" <<'NOTICE'

<img src="https://raw.githubusercontent.com/baendrmedia/hedron-releases/main/asio-compatible.png" alt="ASIO Compatible" width="150">

ASIO is a registered trademark of Steinberg Media Technologies GmbH.
ASIO is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries.
NOTICE
gh release create "build-$NUM" --repo "$REPO_PUB" --title "Hedron build $NUM" --notes-file "$NOTES" \
  "$WORK/Hedron-Windows.zip" "$WORK/Hedron-macOS.zip"
echo "published build-$NUM"
