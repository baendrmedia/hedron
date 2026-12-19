#pragma once

// The Hedron app's tests: each part has its own file and run function, called from EngineTests.cpp's main.
#include <cstdio>

#define APP_CHECK(cond) do { if (! (cond)) { std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

void runTempoMapTests (int& failures);
void runSetIoTests (int& failures);
void runSetCollectTests (int& failures);   // Save as: the set as a folder with its files (and as a zip)
void runRppImportTests (int& failures);
void runRppExportTests (int& failures);   // a set as a REAPER project and back
void runPlayerTests (int& failures);
void runRecordTests (int& failures);    // REC: the inputs to a folder per take, its REAPER project, drum stems
void runVoiceTests (int& failures);     // the spoken cues' voice: a take cut at its pauses, the best system voice, recordings win
void runAppHostTests (int& failures);
void runAppShellTests (int& failures);
void runAppControlTests (int& failures);   // the foot switch's mapping, what Stage mode shows
void runReportTests (int& failures);       // Save a report...: what goes into the zip, no secrets
void runAppIntegrationTests (int& failures);
void runLineUpTests (int& failures);         // lining up an original song with the click
void runChartTests (int& failures);          // the chart reader: a light's DMX chart from a photo
void runMixerTests (int& failures);          // the X32 / XR18 mixer: fader law, OSC paths, Stage's rows, echo, throttle
void runRigTests (int& failures);            // My looks follow the rig; a set with several rigs, one per place
void runLookPreviewTests (int& failures);    // the library's look previews, "lights nothing here", the Starter page
void runStage3DTests (int& failures);        // the 3D stage view: where lights stand and point, the cameras, dragging
void runTriggerTests (int& failures);        // the drummer's triggers: notes to drums, how they sound and where
void runSectionTests (int& failures);        // the starter light show's section finder (Source/SongSections)
void runLighterTests (int& failures);        // Lighter drawing: Auto's judgement of a slow computer, the stage view's own movement
int sectionsTool (const char* setPath);      // HedronTests --sections-set <set>: what it finds against the songs' own markers
int chartTool (int argc, char** argv);        // HedronTests --chart-images <folder> | --ocr <picture>
void runStressTests (int& failures);   // only with HEDRON_STRESS_DIR set (Tests/StressTests.cpp)
