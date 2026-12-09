#!/bin/sh
# Runs the auto show generator in its own Python environment (made on first use).
# Example: tools/autoshow/run_transcribe.sh examples/banshee/banshee.json [--project <set project>]
set -e
here="$(cd "$(dirname "$0")" && pwd)"
if [ ! -x "$here/.venv/bin/python" ]; then
    uv venv -q --python 3.12 "$here/.venv"
    uv pip install -q --python "$here/.venv/bin/python" -r "$here/requirements.txt"
fi
exec "$here/.venv/bin/python" "$here/transcribe.py" "$@"
