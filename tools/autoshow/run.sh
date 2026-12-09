#!/bin/sh
# Runs the auto show generator in its own Python environment (made on first use).
# Example: tools/autoshow/run.sh "Song full.mp3" --drums "Song drums.mp3" --name "Song" --bpm 90
set -e
here="$(cd "$(dirname "$0")" && pwd)"
if [ ! -x "$here/.venv/bin/python" ]; then
    uv venv -q --python 3.12 "$here/.venv"
    uv pip install -q --python "$here/.venv/bin/python" -r "$here/requirements.txt"
fi
exec "$here/.venv/bin/python" "$here/autoshow.py" "$@"
