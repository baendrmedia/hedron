"""Builds the starter project that ships with every build: an empty REAPER project with Hedron on a track, holding
the band's rig, look library and flash pads but no songs, for anyone to try Hedron with their own songs.

    python3 tools/release/make_starter.py <out folder>

examples/starter/template.RPP is the empty project as REAPER saved it (a "Song audio" track, a "Hedron" track with a
fresh Hedron, one region "Song 1", 120 BPM). The show goes into its Hedron state; the README and the note names go
next to it."""
import json, pathlib, shutil, sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "autoshow"))
import plugin_state  # noqa: E402


def main():
    out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "Hedron starter")
    out.mkdir(parents=True, exist_ok=True)
    show = json.loads((ROOT / "examples" / "band-show.hedron").read_text(encoding="utf-8"))
    show["songs"] = []
    (out / "Hedron starter show.hedron").write_text(json.dumps(show, indent=1) + "\n", encoding="utf-8")
    project = out / "Hedron starter.RPP"
    shutil.copyfile(ROOT / "examples" / "starter" / "template.RPP", project)
    plugin_state.set_show(project, show, keep_output=False)
    back = plugin_state.get_show(project)
    assert back["songs"] == [] and len(back["presets"]) == len(show["presets"]), "the show didn't go into the project"
    shutil.copyfile(ROOT / "examples" / "starter" / "README.txt", out / "README.txt")
    shutil.copyfile(ROOT / "examples" / "Hedron note names.txt", out / "Hedron note names.txt")
    print(f"wrote {out}: {len(show['fixtures'])} lights, {len(show['presets'])} looks, {len(show['flashes'])} pads")


if __name__ == "__main__":
    main()
