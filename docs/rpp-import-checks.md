# Checking the REAPER importer against real projects

`importRpp` (Source/RppImport.cpp) must never crash or hang on a project, however damaged, and must say what it left out.

## Batch check

Put one project path per line in a text file (`.RPP`, `.rpp`, and the `.RPP-bak` backups) and run the test binary with:

    HEDRON_GENERATED_DIR=/some/scratch/folder HEDRON_RPP_SWEEP=/path/to/list.txt ./build/HedronTests_artefacts/Release/HedronTests > sweep.out 2> sweep.err

- One line per project on stdout: `OK` with tracks, clips, MIDI items, notes, CCs, regions, markers, tempo points, missing files, skipped lines and the time, or `REFUSED` with the error. The last line is `SWEEP imported N refused M`.
- stderr gets a `START <path>` line before each import: if the process dies or hangs, the last one is the file.
- `HEDRON_RPP_VERBOSE=1` also prints every skipped line (what was left out); `HEDRON_RPP_DUMP=1` prints regions, tempo points, audio clips and the first notes of every MIDI item, to compare with the file's text by hand.
- The process exits after the sweep; the other tests don't run.
- The importer writes generated beep files into `HEDRON_GENERATED_DIR`, never next to the projects. Projects are only read.

## Sanitizers

    cmake -B build-asan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSL_COPY_AFTER_BUILD=OFF \
          -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
          -DCMAKE_C_FLAGS="-fsanitize=address,undefined" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
    cmake --build build-asan --target HedronTests

Run the same sweep with that binary; any `runtime error` or `AddressSanitizer` text on stderr is a bug.

## Damaged files

Truncated at random points, bytes flipped, digits replaced, empty, binary, NUL-filled, UTF-16, one 50 MB line, 2 million nested blocks, a 50 MB project: the importer returns an error or a partial import. Tests/RppImportTests.cpp (`oddAndDamagedProjects`) covers the same with small synthetic snippets.

## Limits the importer applies

Blocks nested deeper than 64 are refused. Numbers are clamped (NaN and infinity count as missing). Tempo points later than 10^7 s are dropped. A click item longer than 20 minutes gets no beeps; at most 200000 beats per item. A looped MIDI item stops after a million rounds or 50 million note visits or 3 million events. Each of these is named in the import report.

## Action markers, partial measures, and the way back

A marker named `!` and a number (`!1016`) runs that REAPER action when playback passes it: the importer doesn't make it
a part marker. Stop and pause actions (1016 Transport: Stop, 40667/40668, 40044 and 40328 Play/stop, 1008, 40073;
ids checked against REAPER 7's action table) make the song before them wait for PLAY. Only a project with a plain
stop (`!1016`, 40667, 40668; what Hedron's export writes) sets the songs without one before the next song to go on.
A tempo point whose flags have 4 ("allow a partial measure before this marker") starts its bars right on it
(`TempoPoint::barPhase` 0).

Set > Save as a REAPER project (Source/RppExport.cpp) writes what the importer reads; Tests/RppExportTests.cpp
round-trips a made-up set and, with `HEDRON_RPP_FILES` naming the Post Void project, checks that the Hedron plugin's
state is encoded byte for byte as REAPER wrote it and that Post Void -> .RPP -> Hedron gives the same set.
`HEDRON_RPP_EXPORT_KEEP=<folder>` keeps two exports of Post Void there to open in REAPER.
