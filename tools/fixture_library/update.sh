#!/bin/sh
# Refreshes the fixture library built into Hedron (Resources/fixture-library.zip) from the Open Fixture Library
# (github.com/OpenLightingProject/open-fixture-library, MIT licence, shipped with its LICENSE).
# Compacts the JSON and drops what Hedron doesn't use (links, physical sizes, comments), then zips it.
set -e
HERE="$(cd "$(dirname "$0")/../.." && pwd)"
WORK=$(mktemp -d)
git clone -q --depth 1 --filter=blob:none --sparse https://github.com/OpenLightingProject/open-fixture-library.git "$WORK/repo"
(cd "$WORK/repo" && git sparse-checkout set fixtures)
python3 - "$WORK/repo/fixtures" "$WORK/pack" <<'PY'
import json, pathlib, sys
src, dst = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
for f in src.rglob("*.json"):
    d = json.loads(f.read_text())
    if f.name != "manufacturers.json":
        for k in ("$schema", "meta", "links", "comment", "rdm", "physical"):
            d.pop(k, None)
    out = dst / f.relative_to(src)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(d, separators=(",", ":")))
PY
cp "$WORK/repo/LICENSE" "$WORK/pack/LICENSE.txt"
(cd "$WORK/repo" && git log -1 --format=%cs) > "$WORK/pack/VERSION.txt"
rm -f "$HERE/Resources/fixture-library.zip"
(cd "$WORK/pack" && zip -qr -9 "$HERE/Resources/fixture-library.zip" .)
ls -la "$HERE/Resources/fixture-library.zip"
