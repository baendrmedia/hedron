#!/bin/sh
# Runs the click-through scripts against the built app: one fresh start per script, with its own throwaway settings
# and its own folder for everything it writes. See Source/AppScript.h for the steps.
#
#   Tests/ui/run.sh                     all scripts in Tests/ui
#   Tests/ui/run.sh Tests/ui/pads.txt   just these
#
# HEDRON_APP       the app's binary (default: the Release build in build/)
# HEDRON_UI_OUT    where logs, snapshots and the scripts' files go (default: $TMPDIR/hedron-ui)
# HEDRON_UI_PREFIX the start of the throwaway settings' names (default: ui), so two runs at once (two checkouts) don't
#                  share them
# HEDRON_UI_RPP    a REAPER project for the scripts that say "# needs: rpp" (they're skipped without it). It is
#                  copied into the run's folder with a link to its Media folder: nothing is written next to the original.
# The run plays on the computer's real audio interface, very quietly (HEDRON_APP_TESTGAIN, default 0.05).
# Exit code: 0 when every script passed; 2 when another run is going (one at a time on a computer: every run makes
# up MIDI devices with the same names, and two runs take them from each other). The lock is
# ${TMPDIR:-/tmp}/hedron-ui.lock with the run's PID; a lock whose run is gone is taken over.

here=$(cd "$(dirname "$0")" && pwd)
app=${HEDRON_APP:-$here/../../build/Hedron_artefacts/Release/Standalone/Hedron.app/Contents/MacOS/Hedron}
out=${HEDRON_UI_OUT:-${TMPDIR:-/tmp}/hedron-ui}
prefix=${HEDRON_UI_PREFIX:-ui}
case "$(uname)" in
    Darwin) settings="$HOME/Library/Application Support/Hedron" ;;
    *)      settings="$HOME/.config/Hedron" ;;
esac
lock="${TMPDIR:-/tmp}/hedron-ui.lock"
take_lock() { ( set -C; echo $$ > "$lock" ) 2>/dev/null; }
if ! take_lock; then
    other=$(cat "$lock" 2>/dev/null)
    case "$other" in ''|*[!0-9]*) other= ;; esac
    if [ -n "$other" ] && kill -0 "$other" 2>/dev/null && ps -p "$other" -o command= 2>/dev/null | grep -q 'run\.sh'; then
        echo "Another run of the click-through scripts is going (PID $other, lock $lock): one at a time. Try again when it's done."
        exit 2
    fi
    # the run that wrote it is gone (killed, or the computer went down): its lock is stale
    rm -f "$lock"
    if ! take_lock; then echo "Another run took the lock just now ($lock): try again when it's done."; exit 2; fi
fi
trap 'rm -f "$lock"' EXIT
trap 'exit 130' INT TERM HUP
[ $# -eq 0 ] && set -- $(ls "$here"/*.txt | grep -v '\.2\.txt$')
failed=0
for script in "$@"; do
    [ -f "$script" ] || { echo "FAIL  $script: no such script"; failed=1; continue; }
    name=$(basename "$script" .txt)
    dir="$out/$name"
    rm -rf "$dir"; mkdir -p "$dir"
    rm -f "$settings/$prefix-$name.settings" "$settings/$prefix-$name ui.settings"; rm -rf "$settings/$prefix-$name files"
    rm -f "$HOME/Hedron/$prefix-$name.settings" "$HOME/Hedron/$prefix-$name ui.settings"   # (where Linux keeps them)
    import=
    tubefirst=; grep -q "^# starts: tube" "$script" && tubefirst=1   # the tube from the start, as the app starts by itself
    if grep -q '^# needs: rpp' "$script"; then
        if [ -z "$HEDRON_UI_RPP" ] || [ ! -f "$HEDRON_UI_RPP" ]; then echo "SKIP  $name (set HEDRON_UI_RPP to a REAPER project)"; continue; fi
        mkdir -p "$dir/project"
        cp "$HEDRON_UI_RPP" "$dir/project/Set.RPP"
        ln -s "$(dirname "$HEDRON_UI_RPP")/Media" "$dir/project/Media"
        import="$dir/project/Set.RPP"
    fi
    if grep -q '^# needs: drums' "$script"; then
        if [ -z "$HEDRON_UI_DRUMS" ] || [ ! -e "$HEDRON_UI_DRUMS" ]; then echo "SKIP  $name (set HEDRON_UI_DRUMS to TestDrums.vst3, built with -DHEDRON_TEST_PLUGIN=ON)"; continue; fi
        cp -R "$HEDRON_UI_DRUMS" "$dir/TestDrums.vst3"
    fi
    HEDRON_APP_TUBE="$tubefirst" HEDRON_APP_SETTINGS="$prefix-$name" HEDRON_APP_SCRIPT="$script" HEDRON_APP_SCRIPT_LOG="$dir/log.txt" HEDRON_APP_SCRIPT_TMP="$dir" \
        HEDRON_GENERATED_DIR="$dir/generated" HEDRON_APP_IMPORT="$import" "$app" > "$dir/stdout.txt" 2>&1
    code=$?
    # <name>.2.txt: a second start with the same settings (what the app does when it's opened again)
    if [ $code -eq 0 ] && [ -f "${script%.txt}.2.txt" ]; then
        mv "$dir/log.txt" "$dir/log-first-start.txt"
        HEDRON_APP_SETTINGS="$prefix-$name" HEDRON_APP_SCRIPT="${script%.txt}.2.txt" HEDRON_APP_SCRIPT_LOG="$dir/log.txt" HEDRON_APP_SCRIPT_TMP="$dir" \
            HEDRON_GENERATED_DIR="$dir/generated" "$app" >> "$dir/stdout.txt" 2>&1
        code=$?
    fi
    if [ $code -eq 0 ] && grep -q '^ALL PASSED' "$dir/log.txt" 2>/dev/null; then echo "PASS  $name"; else echo "FAIL  $name (exit $code): $dir/log.txt"; grep -A1 '^FAIL' "$dir/log.txt"; failed=1; fi
    rm -f "$settings/$prefix-$name.settings" "$settings/$prefix-$name ui.settings"; rm -rf "$settings/$prefix-$name files"
    rm -f "$HOME/Hedron/$prefix-$name.settings" "$HOME/Hedron/$prefix-$name ui.settings"   # (where Linux keeps them)
done
exit $failed
