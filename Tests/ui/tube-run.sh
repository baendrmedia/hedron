#!/bin/sh
# Builds the app and runs the tube's click-through scripts (Tests/ui/tube*.txt, or the ones named) on Linux.
#   Tests/ui/tube-run.sh                 all of them
#   Tests/ui/tube-run.sh tube-set        just these (names without .txt)
# BUILD: the build folder (default build). OUT: where the logs go (default $TMPDIR/hedron-tube-ui).
here=$(cd "$(dirname "$0")" && pwd)
root=$here/../..
build=${BUILD:-$root/build}
out=${OUT:-${TMPDIR:-/tmp}/hedron-tube-ui}
cmake --build "$build" --target Hedron_Standalone --parallel 24 2>&1 | grep -E "error:|^FAILED: [^ ]* [^ ]*\.o" | cut -c1-400
[ -x "$build/Hedron_artefacts/Release/Standalone/Hedron" ] || { echo "no app in $build"; exit 1; }
if [ $# -eq 0 ]; then set -- $(cd "$here" && ls tube*.txt | grep -v '\.2\.txt$' | sed 's/\.txt$//'); fi
files=""
for n in "$@"; do files="$files $here/$n.txt"; done
unset WAYLAND_DISPLAY
HEDRON_APP="$build/Hedron_artefacts/Release/Standalone/Hedron" HEDRON_UI_OUT="$out" HEDRON_UI_PREFIX="${PREFIX:-tubeui}" xvfb-run -a -s "-screen 0 1600x1000x24" sh "$here/run.sh" $files 2>&1 | grep -E "^(PASS|FAIL) " -A1 | grep -v "^--$" | grep -E "^FAIL|^PASS +[a-z]|^ " | head -${LINES_MAX:-60}
