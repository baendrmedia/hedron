#include "TubeSheetsSong.h"
#include "TubeSheetsCommon.h"
#include "TubeSet.h"
#include "AppRecord.h"
#include "RppExport.h"
#include "FilePick.h"

// REC's setup, the recordings and a take as drum tracks; Save as a REAPER project. As the old Set tab's sheets have
// them (AppSheets.cpp: RecordSheet, RppExportSheet), doing the work through the same session calls.

namespace sl::tube
{

using namespace sl::app;

namespace
{
    /** REC's setup for the place in use: the interface's inputs with a live meter each, tick and name what to keep,
        Check levels, where the takes go, the whole rehearsal. Then the recordings, and drum tracks from a take. */
    struct RecordSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        enum Page { pageRecord, pageTakes, pageDrums } page = pageRecord;
        std::unique_ptr<juce::FileChooser> chooser;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);
        // the meters and Check levels, per input as recordInputs() lists them
        std::vector<float> level, peaks;
        std::vector<int> clipShown;
        std::vector<bool> clips;
        std::vector<juce::String> said;      // "silent", "clips", "ok" after Check levels
        double checkUntil = 0.0, lastFrame = 0.0;
        juce::String checkText;
        // the recordings
        juce::Array<juce::File> takes;
        int picked = 0;
        // a take's files as drum tracks
        juce::File drumTake;
        TakeRecorder::TakeFolder drumFolder;
        std::vector<int> kinds;
        juce::String drumText;
        bool drumsAdded = false;

        RecordSheet (Frontend& f, const juce::String& p) : front (f), session (f.session)
        {
            session.setRecordSetupOpen (true);
            width = 720; height = 480;
            if (p == "drums" && session.lastTake.isDirectory()) openDrums (session.lastTake);
            else show (p == "takes" ? pageTakes : pageRecord);
        }
        ~RecordSheet() override { session.setRecordSetupOpen (false); }

        void show (Page p)
        {
            page = p;
            if (p == pageTakes)
            {
                takes = TakeRecorder::takesIn (session.settings.recordingsFolder());
                picked = 0;
                for (int i = 0; i < takes.size(); ++i) if (takes[i] == session.lastTake) picked = i;
            }
        }

        void openDrums (const juce::File& take)
        {
            drumTake = take;
            page = pageDrums;
            drumsAdded = false;
            kinds.clear();
            drumFolder = {};
            juce::String error;
            if (! TakeRecorder::readTakeFolder (drumTake, drumFolder, error)) { drumText = "Couldn't read the take: " + error; return; }
            for (const auto& f : drumFolder.files) kinds.push_back (TakeRecorder::guessDrumKind (f.getFileNameWithoutExtension()));
            int aligned = 0;
            for (const auto& pl : drumFolder.placed) if (pl.aligned) ++aligned;
            drumText = aligned == 0 ? juce::String ("Nothing of this take was played in the set (it was recorded while stopped): there is nowhere to put it.")
                                    : juce::String ("Which drum is each file? They go on muted tracks of the set (they never sound), where they were recorded. A newer take replaces an older one "
                                                    "where both were played. Then Timeline > Song > Flashes from the drums takes each drum from its own track.");
        }

        void setInputs (std::function<void (std::vector<RecordInput>&)> fn)
        {
            auto ins = session.recordInputs();
            fn (ins);
            session.setRecordInputs (ins);
        }

        void startCheck (size_t n)
        {
            peaks.assign (n, 0.0f);
            clips.assign (n, false);
            said.assign (n, {});
            checkUntil = juce::Time::getMillisecondCounterHiRes() + 10000.0;
            checkText = "Listening for 10 seconds: play every ticked input (each drum, each instrument, each mic)...";
        }

        //==============================================================================
        void draw (Ui& u, int x, int y, int w, int h) override
        {
            // which part: the lamps at the top
            int bx = x + 6;
            bx += lamp (u, "rc_pagerecord", bx, y, "Inputs", page == pageRecord, [this] { show (pageRecord); }, "What to record here: the inputs, Check levels, the folder") + 6;
            bx += lamp (u, "rc_pagetakes", bx, y, "Takes", page == pageTakes, [this] { show (pageTakes); }, "The recordings so far") + 6;
            if (drumTake != juce::File()) lamp (u, "rc_pagedrums", bx, y, "Drums", page == pageDrums, [this] { openDrums (drumTake); }, "A take's files as drum tracks for the light show");
            const int top = y + 24;
            if (page == pageRecord) record (u, x, top, w, y + h - top);
            else if (page == pageTakes) takesPage (u, x, top, w, y + h - top);
            else drums (u, x, top, w, y + h - top);
        }

        void record (Ui& u, int x, int y, int w, int h)
        {
            auto& s = u.s; const auto& c = u.c;
            const auto ins = session.recordInputs();
            const auto place = session.layout().name;
            title = "Record: " + place;
            int ry = y;
            ry += u.wrap (x + 6, ry, w - 12, "Tick the inputs to keep and name them (Kick, Snare, OH L...). REC (in Stage mode, or the foot switch) records each ticked input as "
                                             "its own file, a folder per take. Remembered for \"" + place + "\".", c.ink) + 3;
            const int open = session.engine.numInputs(), has = session.engine.inputsOfInterface();
            const auto dev = session.engine.deviceName().isNotEmpty() ? session.engine.deviceName() : juce::String ("No audio interface");
            sayLine (u, x + 6, ry, w - 12, has == 0 ? "\"" + dev + "\" has no inputs: nothing to record from here."
                                          : open > 0 ? "\"" + dev + "\": " + juce::String (open) + (open == 1 ? " input" : " inputs") + (session.engine.fakeInputs() > 0 ? " (made up, a test run)" : "")
                                                     : "\"" + dev + "\": opening its inputs..." + (session.isPlaying() ? " (when the set stands still)" : ""),
                     has == 0 ? c.warn : c.dim, "rc_interface");
            ry += 18;

            // the meters: each input's peak, falling back; the clip light holds a moment
            const size_t n = ins.size();
            if (level.size() != n) { level.assign (n, 0.0f); clipShown.assign (n, 0); said.assign (n, {}); }
            const double now = juce::Time::getMillisecondCounterHiRes();
            const double dt = juce::jlimit (0.0, 0.5, (now - lastFrame) * 0.001);
            lastFrame = now;
            for (size_t i = 0; i < n; ++i)
            {
                bool clipped = false;
                const float peak = session.engine.takeInputPeak (ins[i].channel, &clipped);
                level[i] = juce::jmax (peak, level[i] * (float) std::pow (0.8, dt * 20.0));
                if (clipped) clipShown[i] = 45; else if (clipShown[i] > 0) --clipShown[i];
                if (checkUntil > 0.0 && i < peaks.size()) { peaks[i] = juce::jmax (peaks[i], peak); clips[i] = clips[i] || clipped; }
            }
            if (checkUntil > 0.0 && now >= checkUntil)
            {
                checkUntil = 0.0;
                juce::StringArray silent, loud, fine;
                for (size_t i = 0; i < n && i < peaks.size(); ++i)
                {
                    if (! ins[i].on) continue;
                    const auto nm = ins[i].name.isNotEmpty() ? ins[i].name : "Input " + juce::String (ins[i].channel + 1);
                    if (clips[i]) { loud.add (nm); said[i] = "clips"; }
                    else if (peaks[i] < 0.001f) { silent.add (nm); said[i] = "silent"; }
                    else { fine.add (nm); said[i] = "ok"; }
                }
                juce::String text;
                if (silent.isEmpty() && loud.isEmpty() && fine.isEmpty()) text = "Nothing is ticked: tick the inputs to keep first.";
                else
                {
                    if (! silent.isEmpty()) text << "Silent: " << silent.joinIntoString (", ") << " (nothing came in: is it on that input, and up on the mixer?).  ";
                    if (! loud.isEmpty()) text << "Clips: " << loud.joinIntoString (", ") << " (too loud: turn its gain down on the mixer).  ";
                    if (! fine.isEmpty()) text << "Fine: " << fine.joinIntoString (", ") << ".";
                }
                checkText = text.trim();
            }

            // from below: the disk, the whole rehearsal, the folder, the check's line, the buttons
            const int diskY = y + h - 12, wholeY = diskY - 6 - 18, folderY = wholeY - 3 - 18, checkY = folderY - 6 - 24, buttonsY = checkY - 3 - 18;
            const int listH = buttonsY - 6 - ry;
            u.list ("rc_inputs", x + 6, ry, w - 12, listH, (int) n, 21, [&] (int i, int rx, int rowY, int rw)
            {
                const auto& in = ins[(size_t) i];
                const int ch = in.channel;
                lamp (u, id ("rc_tick", i), rx, rowY, "", in.on, [this, ch, on = in.on] { setInputs ([ch, on] (std::vector<RecordInput>& all) { for (auto& r : all) if (r.channel == ch) r.on = ! on; }); },
                      (in.on ? "Don't record input " : "Record input ") + juce::String (ch + 1));
                u.tx (rx + 24, rowY + 3, "Input " + juce::String (ch + 1), c.dim);
                FieldOpts o; o.hint = "Input " + juce::String (ch + 1); o.tip = "The name of input " + juce::String (ch + 1) + ": its file is called so (Return keeps it)";
                o.commit = [this, ch] (const juce::String& t)
                {
                    const auto nm = t.trim();
                    setInputs ([ch, nm] (std::vector<RecordInput>& all) { for (auto& r : all) if (r.channel == ch) r.name = nm.isNotEmpty() ? nm : "Input " + juce::String (ch + 1); });
                };
                u.field (id ("rc_name", i), rx + 84, rowY, 150, in.name, o);
                const int mx = rx + 246, mw = rw - 246 - 54;
                const float db = level[(size_t) i] > 0.0f ? 20.0f * std::log10 (level[(size_t) i]) : -100.0f;
                u.meter (mx, rowY + 6, mw, 6, juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f));
                const auto& sd = said[(size_t) i];
                const bool clipNow = clipShown[(size_t) i] > 0;
                const auto text = clipNow ? juce::String ("CLIPS") : sd;
                u.tx (mx + mw + 6, rowY + 3, text, clipNow || sd == "clips" ? c.bad : sd == "silent" ? c.warn : c.dim);
                u.region (id ("rc_meter", i), mx, rowY, mw + 54, 18).tip = "Input " + juce::String (ch + 1) + ": what comes in now" + (text.isNotEmpty() ? " (" + text + ")" : juce::String());
                s.dots (rx, rowY + 19, rw, 1, c.faint);
            });
            if (n == 0) u.tx (x + 6, ry + 3, "No inputs to show.", c.dim);
            int ax = x + 6;
            ax += action (u, "rc_tickall", ax, buttonsY, "Tick", "check", [this] { setInputs ([] (std::vector<RecordInput>& all) { for (auto& r : all) r.on = true; }); }, "Tick every input", n == 0) + 6;
            ax += action (u, "rc_ticknone", ax, buttonsY, "Untick", "close", [this] { setInputs ([] (std::vector<RecordInput>& all) { for (auto& r : all) r.on = false; }); }, "Untick every input", n == 0) + 6;
            action (u, "rc_check", ax, buttonsY, "Check", "eye", [this, n] { startCheck (n); },
                    "Check levels: listens for 10 seconds (play or speak into every ticked input meanwhile) and says which inputs stay silent and which clip", n == 0 || checkUntil > 0.0);
            u.wrap (x + 6, checkY, w - 12, Ui::fit (checkText, ((w - 12) / 6) * 2 - 4), checkText.startsWith ("Fine") || checkText.startsWith ("Listening") ? c.dim : c.warn);
            if (checkText.isNotEmpty()) u.region ("rc_checksays", x + 6, checkY, w - 12, 24).tip = checkText;
            {
                const int cw = Ui::btnW ("Choose");
                sayLine (u, x + 6, folderY + 3, w - 12 - cw - 6, "The takes go to: " + session.settings.recordingsFolder().getFullPathName(), c.ink, "rc_folder");
                action (u, "rc_choose", x + w - 6 - cw, folderY, "Choose", "folder", [this]
                {
                    pickFiles (chooser, "The folder for the recordings", session.settings.recordingsFolder(), {},
                               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                               [&sess = session] (const juce::Array<juce::File>& chosen)
                    {
                        if (chosen.isEmpty()) return;
                        const auto f = chosen.getFirst();
                        if (! f.isDirectory() && f.createDirectory().failed()) return;
                        sess.settings.setRecordingsFolder (f);
                    });
                }, "Where the takes go: a folder per take, named by date, time, set and place");
            }
            {
                const bool off = session.recState() != AppSession::Rec::Off;
                lamp (u, "rc_whole", x + 6, wholeY, "Whole rehearsal", session.settings.recordWhole(), [this, on = session.settings.recordWhole()] { session.settings.setRecordWhole (! on); },
                      "Record the whole rehearsal: one take from the first PLAY until REC is switched off, through the stops and the talk between songs" + juce::String (off ? " (not while REC is on)" : ""), off);
                const int lw = Ui::btnW ("Whole rehearsal") + 6;
                u.tx (x + 6 + lw, wholeY + 3, Ui::fit ("one take from the first PLAY until REC is off", (w - 12 - lw) / 6), c.dim);
            }
            int ticked = 0;
            for (const auto& in : ins) if (in.on) ++ticked;
            auto dir = session.settings.recordingsFolder();
            while (! dir.isDirectory() && dir.getParentDirectory() != dir) dir = dir.getParentDirectory();
            const double left = TakeRecorder::secondsLeft (dir.getBytesFreeOnVolume(), ticked, juce::jmax (1.0, session.engine.sampleRate()));
            sayLine (u, x + 6, diskY, w - 12, ticked == 0 ? juce::String ("Nothing ticked yet: REC has nothing to record.")
                                                  : juce::String (ticked) + (ticked == 1 ? " input" : " inputs") + " ticked, "
                                                    + (session.engine.sampleRate() > 0.0 ? juce::String (session.engine.sampleRate(), 0) + " Hz, " : juce::String())
                                                    + "24 bit: " + TakeRecorder::timeLeftText (left) + " fit on the disk.", ticked == 0 ? c.warn : c.dim, "rc_disk");
        }

        void takesPage (Ui& u, int x, int y, int w, int h)
        {
            auto& s = u.s; const auto& c = u.c;
            title = "Recordings";
            const int lw = juce::jmin (300, (w - 12) / 2), by = y + h - 18;
            if (takes.isEmpty())
            {
                u.wrap (x + 6, y + 3, w - 12, "No recordings in " + session.settings.recordingsFolder().getFullPathName() + " yet.", c.dim);
                return;
            }
            picked = juce::jlimit (0, takes.size() - 1, picked);
            u.list ("rc_takes", x + 6, y, lw, by - 6 - y, takes.size(), 12, [&] (int i, int rx, int rowY, int rw)
            {
                const auto rid = id ("rc_take", i);
                const bool on = i == picked, over = u.hot (rid);
                if (on) s.block (rx, rowY, rw, 12, over ? c.selhi : c.sel, 1); else if (over) s.block (rx, rowY, rw, 12, c.faint, 1);
                u.tx (rx + 3, rowY, Ui::fit (takes[i].getFileName(), (rw - 6) / 6), on ? c.on : c.ink);
                auto& r = u.region (rid, rx, rowY, rw, 12);
                r.on = on; r.tip = takes[i].getFullPathName(); r.click = [this, i] { picked = i; };
            }, picked);
            const auto take = takes[picked];
            const int ix = x + 6 + lw + 12, iw = x + w - 6 - ix;
            s.vline (ix - 6, y, by - 6 - y, c.line);
            const auto lines = wrapped (take.getChildFile ("take.txt").loadFileAsString(), iw / 6);
            u.list ("rc_info", ix, y, iw, by - 6 - y, lines.size(), 12, [&] (int i, int rx, int rowY, int rw) { u.tx (rx, rowY, Ui::fit (lines[i], rw / 6), c.ink); });
            int bx = x + 6;
            bx += action (u, "rc_reveal", bx, by, "Show", "folder", [take] { take.revealToUser(); }, "Shows the take's folder in the Finder (Explorer on Windows)") + 6;
            action (u, "rc_drums", bx, by, "Use", "note", [this, take] { openDrums (take); },
                    "Use these as drum tracks for the light show: the take's drum files on muted tracks of the set, so Timeline > Song > Flashes from the drums reads each drum from its own track");
        }

        void drums (Ui& u, int x, int y, int w, int h)
        {
            auto& s = u.s; const auto& c = u.c;
            title = "Drum tracks from \"" + drumTake.getFileName() + "\"";
            int ry = y;
            ry += u.wrap (x + 6, ry, w - 12, drumText, drumsAdded ? c.ok : c.ink) + 6;
            const int by = y + h - 18;
            static const juce::StringArray kindNames { "Not a drum", "Kick", "Snare", "Overheads, cymbals (crashes)", "Toms", "Hi-hat, ride" };
            // (the list's order: DrumKind's, Kick 0, Snare 1, Crash 2, Toms 3, HiHat 4; -1 not a drum)
            u.list ("rc_drumfiles", x + 6, ry, w - 12, by - 6 - ry, (int) drumFolder.files.size(), 21, [&] (int i, int rx, int rowY, int rw)
            {
                const auto& f = drumFolder.files[(size_t) i];
                u.tx (rx, rowY + 3, Ui::fit (f.getFileName(), (rw / 2 - 6) / 6), c.hi);
                const int k = (size_t) i < kinds.size() ? kinds[(size_t) i] : -1;
                u.choice (id ("rc_drumkind", i), rx + rw / 2, rowY, juce::jmin (240, rw / 2), kindNames, k + 1, [this, i] (int v) { if ((size_t) i < kinds.size()) kinds[(size_t) i] = v - 1; },
                          "Which drum " + f.getFileNameWithoutExtension() + " is");
                s.dots (rx, rowY + 19, rw, 1, c.faint);
            });
            int aligned = 0;
            for (const auto& pl : drumFolder.placed) if (pl.aligned) ++aligned;
            action (u, "rc_adddrums", x + w - 6 - Ui::btnW ("Add"), by, "Add", "plus", [this]
            {
                if (std::all_of (kinds.begin(), kinds.end(), [] (int k) { return k < 0; })) { drumText = "Pick which drum at least one file is."; return; }
                const int added = session.useAsDrumStems (drumFolder, kinds);
                session.lastTakeSaid = juce::String (added) + " drum stem clips added (muted tracks \"... (drum stem)\"): Timeline > Song > Flashes from the drums.";
                drumText = juce::String (added) + " clips went on the drum stem tracks (muted). On the Timeline page: Song > Flashes from the drums, and pick each drum's own track. Undo takes them out again.";
                drumsAdded = true;
            }, "Add them to the set, on muted drum stem tracks where they were recorded. One step for Undo", aligned == 0 || drumFolder.files.empty());
        }
    };

    //==============================================================================
    /** Save as a REAPER project: which place's outputs, what doesn't go over, then where (the file dialog); then
        what came over to REAPER. */
    struct RppExportSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        juce::String place, report;
        bool done = false, ok = false;
        std::unique_ptr<juce::FileChooser> chooser;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);

        explicit RppExportSheet (Frontend& f) : front (f), session (f.session)
        {
            title = "Save as a REAPER project";
            width = 640; height = 400;
            place = session.layout().name;
            // the spoken cues' voice files that aren't made yet: made now, so they go into the project
            if (session.voicesMissing() > 0) session.makeVoices();
        }

        void save()
        {
            std::weak_ptr<bool> was = alive;
            pickFiles (chooser, "Save as a REAPER project", session.reaperExportTarget(), "*.RPP;*.rpp",
                       juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                       [this, was] (const juce::Array<juce::File>& picked)
            {
                if (was.expired() || picked.isEmpty() || picked.getFirst() == juce::File()) return;
                auto f = picked.getFirst();
                if (! f.hasFileExtension ("rpp")) f = f.withFileExtension ("RPP");
                juce::String text;
                ok = session.exportReaperProject (f, place, text);
                report = text;
                done = true;
            });
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            auto& s = u.s; const auto& c = u.c;
            const int by = y + h - 18;
            if (done)
            {
                title = ok ? "What came over to REAPER" : "Couldn't save as a REAPER project";
                const auto lines = wrapped (report, (w - 12) / 6 - 1);
                u.list ("rx_report", x + 6, y + 3, w - 12, by - 6 - y - 3, lines.size(), 12, [&] (int i, int rx, int rowY, int rw) { u.tx (rx, rowY, Ui::fit (lines[i], rw / 6), c.ink); });
                if (ok) action (u, "rx_reveal", x + 6, by, "Show", "folder", [this] { if (session.lastExport.existsAsFile()) session.lastExport.revealToUser(); },
                                "Shows the REAPER project in the Finder (Explorer on Windows)");
                return;
            }
            int ry = y + 3;
            ry += u.wrap (x + 6, ry, w - 12, "Hedron writes this set as a REAPER project that REAPER opens and plays like your own: the songs as regions, the tempo, every track "
                                             "with its files and outputs, the Helix changes, the light show in the Hedron plugin, the click and the spoken cues. Your set isn't changed.", c.ink) + 6;
            const auto places = session.layouts();
            juce::StringArray names;
            int cur = 0;
            for (size_t i = 0; i < places.size(); ++i) { names.add (places[i].name); if (places[i].name == place) cur = (int) i; }
            if (! names.contains (place) && ! names.isEmpty()) place = names[0];
            u.tx (x + 6, ry + 3, "Outputs as in", c.dim);
            u.choice ("rx_place", x + 6 + 90, ry, juce::jmin (240, w - 12 - 90), names, cur, [this, names] (int i) { place = names[i]; },
                      "Each track goes to the outputs its role has in this place (the click to the in-ears, the backing track to the PA...), as hardware outputs in REAPER");
            ry += 27;
            OutputLayout chosen = session.layout();
            for (const auto& l : places) if (l.name == place) chosen = l;
            u.tx (x + 6, ry, "Not in REAPER, or different", c.info);
            s.hline (x + 6, ry + 13, w - 12, c.line);
            ry += 15;
            // the voice files for the spoken cues, while they're made
            const int missing = session.voicesMissing();
            const bool making = session.makingVoices();
            const int voicesY = by - 6 - 24;
            juce::StringArray lines;
            for (const auto& l : rppExportLosses (session.set(), chosen)) lines.addArray (wrapped ("- " + l, (w - 12) / 6 - 1));
            u.list ("rx_losses", x + 6, ry + 3, w - 12, (missing > 0 ? voicesY - 6 : by - 6) - ry - 3, lines.size(), 12, [&] (int i, int rx, int rowY, int rw) { u.tx (rx, rowY, Ui::fit (lines[i], rw / 6), c.ink); });
            if (missing > 0)
                u.wrap (x + 6, voicesY, w - 12, making ? "Making the voice files for the spoken cues (" + juce::String (missing) + " to go): wait for them, or they're left out."
                                                       : juce::String (missing) + " spoken cue(s) have no voice file"
                                                         + (session.voiceProblem.isNotEmpty() ? " (" + session.voiceProblem + ")" : juce::String()) + ": they're left out of the project.", c.warn);
            action (u, "rx_save", x + w - 6 - Ui::btnW ("Save"), by, "Save", "save", [this] { save(); },
                    "Asks where to write it (next to the set, as \"<set> (from Hedron).RPP\"), then writes it and says what came over");
        }
    };
}

std::unique_ptr<Sheet> makeRecordSheet (Frontend& f, const juce::String& page) { return std::make_unique<RecordSheet> (f, page); }
std::unique_ptr<Sheet> makeRppExportSheet (Frontend& f) { return std::make_unique<RppExportSheet> (f); }

}
