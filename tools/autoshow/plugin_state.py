"""Writes a show into the Hedron plugin state stored in a REAPER project, so the project opens with it.

REAPER keeps a VST3's state as base64 lines inside <VST ...>: a 60-byte header (its 13th int is the size of the
component state), then the component state, then one line with the program name. Hedron's component state is a
JUCE block: int32 size (component size - 16), int32 1, the show JSON with a null byte, then JUCE's private data.
Only the two sizes depend on the JSON, so they move with it."""
import base64, json, pathlib, struct

def _split(b64, width=128):
    return [b64[i:i + width] for i in range(0, len(b64), width)]

def set_show(project, show, keep_output=True):
    raw = pathlib.Path(project).read_bytes().decode("utf-8")
    nl = "\r\n" if "\r\n" in raw else "\n"
    L = raw.split(nl)
    t = L.index("    NAME Hedron")
    v = next(i for i in range(t, len(L)) if L[i].strip().startswith('<VST "VST3: Hedron'))
    e = next(i for i in range(v + 1, len(L)) if L[i].strip() == ">")
    indent = L[v + 1][:len(L[v + 1]) - len(L[v + 1].lstrip())]
    lines = [l.strip() for l in L[v + 1:e]]
    head = bytearray(base64.b64decode(lines[0]))
    comp = base64.b64decode("".join(lines[1:-1]))
    tail_line = lines[-1]
    assert struct.unpack_from("<I", head, 48)[0] == len(comp), "unexpected Hedron state layout"
    assert struct.unpack_from("<I", comp, 0)[0] == len(comp) - 16 and comp[8:9] == b"{"
    end = comp.index(b"\x00", 8)
    old = json.loads(comp[8:end].decode("utf-8"))
    new_show = dict(show)
    if keep_output and "output" in old:
        new_show["output"] = old["output"]
    for k in ("master", "blackout"):
        if k in old:
            new_show[k] = old[k]
    # the band's own looks ("My looks", library index 128+) aren't part of the generated show: keep them
    # (the show's own My looks win where both have one)
    taken = {p.get("index") for p in new_show.get("presets", [])}
    mine = [p for p in old.get("presets", []) if p.get("index", 0) >= 128 and p.get("index") not in taken]
    if mine:
        new_show["presets"] = list(new_show.get("presets", [])) + mine
    new_show.update({"activePreset": 0, "currentSong": 0, "currentPart": -1})
    body = json.dumps(new_show).encode("utf-8") + b"\x00"
    new_comp = bytearray(comp[:8] + body + comp[end + 1:])
    struct.pack_into("<I", new_comp, 0, len(new_comp) - 16)
    struct.pack_into("<I", head, 48, len(new_comp))
    new_lines = [base64.b64encode(bytes(head)).decode()] + _split(base64.b64encode(bytes(new_comp)).decode()) + [tail_line]
    L[v + 1:e] = [indent + l for l in new_lines]
    pathlib.Path(project).write_bytes(nl.join(L).encode("utf-8"))
    return len(body)

def get_show(project):
    raw = pathlib.Path(project).read_bytes().decode("utf-8")
    L = raw.replace("\r\n", "\n").split("\n")
    t = L.index("    NAME Hedron")
    v = next(i for i in range(t, len(L)) if L[i].strip().startswith('<VST "VST3: Hedron'))
    e = next(i for i in range(v + 1, len(L)) if L[i].strip() == ">")
    lines = [l.strip() for l in L[v + 1:e]]
    comp = base64.b64decode("".join(lines[1:-1]))
    return json.loads(comp[8:comp.index(b"\x00", 8)].decode("utf-8"))

if __name__ == "__main__":
    import sys
    show = json.loads(pathlib.Path(sys.argv[2]).read_text())
    print("wrote", set_show(sys.argv[1], show), "bytes of show into", sys.argv[1])
