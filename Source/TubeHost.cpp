#include "TubeHost.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "ReaperBridge.h"
#include "Timeline.h"
#include "FilePick.h"
#include "UiCommon.h"
#include "TubePages.h"
#include "TubeSheetsCommon.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    //==============================================================================
    /** What the old editor's timer did for both: the lights shown as they are heard, and the setlist following the
        regions (REAPER's, or the app's set's through AppHost). */
    struct Follow
    {
        explicit Follow (HedronProcessor& p) : processor (p) {}
        void tick()
        {
            // the lights shown as they are heard: while REAPER plays, the frame for what sounds right now (REAPER
            // processes ahead of that); stopped, Hedron had played on to where REAPER had worked ahead: back to where
            // it stopped (as the old editor did)
            sl::DmxFrame frame;
            std::optional<double> audible;
            auto& reaper = processor.getReaper();
            const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
            if (reaper.isConnected())
            {
                if (const auto t = reaper.transport(); t.playing)
                {
                    audible = t.playPosition - processor.getStageDelay() * 0.001;
                    heardAt = t.playPosition;
                    heardWhen = now;
                    wasPlaying = true;
                }
                else if (wasPlaying)
                {
                    wasPlaying = false;
                    processor.rewindTo (heardAt + juce::jmin (0.04, now - heardWhen));
                }
            }
            processor.updateShown (audible, frame);

            // the setlist follows REAPER's regions (about once a second, when the project changed)
            if (! reaper.isConnected() || now - regionsCheckedAt < 1.0) return;
            regionsCheckedAt = now;
            const int count = reaper.changeCount();
            if (count == regionsSeenAt) return;
            regionsSeenAt = count;
            std::vector<TimelineMarker> markers;
            if (! reaper.readMarkers (markers)) return;
            auto songList = processor.readShow ([] (const Show& s) { return s.songs; });
            if (! sl::followRegions (songList, markers)) return;
            processor.editShow ([&] (Show& s)
            {
                // only names, regions and new songs at the end: what changed meanwhile in the parts stays
                for (size_t i = 0; i < songList.size(); ++i)
                {
                    if (i < s.songs.size()) { s.songs[i].name = songList[i].name; s.songs[i].region = songList[i].region; s.songs[i].regionName = songList[i].regionName; }
                    else s.songs.push_back (songList[i]);
                }
            });
        }


        HedronProcessor& processor;
        double heardAt = 0.0, heardWhen = 0.0, regionsCheckedAt = 0.0;
        bool wasPlaying = false;
        int regionsSeenAt = -1;
    };

    //==============================================================================
    /** The app: everything as its session has it. */
    class AppSessionHost final : public Host
    {
    public:
        explicit AppSessionHost (AppSession& s) : session_ (s) {}

        bool isApp() const override { return true; }
        bool isPlaying() const override { return session_.isPlaying(); }
        double position() const override { return session_.position(); }
        void play() override { session_.play(); }
        void stop() override { session_.stop(); }
        void togglePlay() override { session_.togglePlay(); }
        void togglePause() override { session_.togglePause(); }
        void seek (double s) override { session_.seek (s); }

        std::vector<SongInfo> songs() const override { return songsOf (session_.set()); }
        int currentSong() const override { return session_.currentSong(); }
        void goToSong (int song, bool andPlay) override { session_.goToSong (song, andPlay); }
        void stepSong (int delta) override { session_.stepSong (delta); }
        void stepPart (int delta) override { session_.stepPart (delta); }
        int showSong (int song) const override { return session_.showSong (song); }
        bool isLeftoverSong (int k) const override { return session_.isLeftoverSong (k); }
        bool removeLeftoverSong (int k) override { return session_.removeLeftoverSong (k); }
        bool setShowSongColours (int k, const SongPalette& p) override { return session_.setShowSongColours (k, p); }
        void addSong (Frontend&) override { session_.addSongFromFiles(); }
        double bpmAt (double t) const override { return session_.set().tempo.bpmAt (t); }
        juce::String barAt (double from, double t) const override { return barText (session_.set().tempo, from, t); }
        StageView stageView() override { return session_.stageView(); }

        bool blackout() const override { return session_.blackout(); }
        void setBlackout (bool on) override { session_.setBlackout (on); }
        bool workLight() const override { return session_.workLight(); }
        void setWorkLight (bool on) override { session_.setWorkLight (on); }
        void panic() override { session_.panic(); }

        juce::String setName() const override { return session_.setName(); }
        bool looksDirty() const override { return session_.looksDirty(); }
        void saveLightShow (Frontend&) override { if (auto* h = session_.processor.appHooks; h != nullptr && h->exportLightShow) h->exportLightShow(); }
        void loadLightShow (Frontend&) override { if (auto* h = session_.processor.appHooks; h != nullptr && h->importLightShow) h->importLightShow(); }
        void keysChanged() override { session_.keysChanged(); }
        void tick() override
        {
            follow.tick();
            // a hold pad's key let go while another window had the keyboard (as the old Set page did, a few times a second)
            if (const double now = juce::Time::getMillisecondCounterHiRes(); now - keysAt > 250.0) { keysAt = now; session_.keysChanged(); }
        }
        AppSession* session() override { return &session_; }

    private:
        AppSession& session_;   // (the session's own methods aren't all const: it is asked through this one)
        double keysAt = 0.0;
        Follow follow { session_.processor };
    };

    //==============================================================================
    /** The plugin's new song: its name and the count-in (bars before the audio), then REAPER's region over it. */
    struct RegionSongSheet final : Sheet
    {
        Frontend& front;
        juce::String name;
        int countIn = 2;   // index in counts
        std::function<void (const juce::String&, int)> make;
        static constexpr int barsFor[] = { 0, 1, 2, 4 };

        RegionSongSheet (Frontend& f, const juce::String& n, std::function<void (const juce::String&, int)> m) : front (f), name (n), make (std::move (m))
        {
            title = "New song";
            width = 420; height = 12 + 3 + 24 + 6 + 21 + 21 + 6 + 18 + 6;
            const int saved = sl::ui::uiSettings().getIntValue ("countInBars", 2);
            for (int i = 0; i < 4; ++i) if (barsFor[i] == saved) countIn = i;
        }

        void draw (Ui& u, int x, int y, int w, int) override
        {
            const auto& c = u.c;
            int ry = y + 3;
            ry += u.wrap (x + 6, ry, w - 12, "A REAPER region over the song's audio (a song is a region), with a count-in before it, and the song in the setlist.", c.ink) + 6;
            const int fx = x + 6 + 66;
            u.tx (x + 6, ry + 3, "Name", c.dim);
            FieldOpts o; o.hint = "The song's name"; o.tip = "The song's name: the region gets it too";
            o.commit = [this] (const juce::String& t) { name = t; };
            u.field ("rs_name", fx, ry, w - 12 - 66, name, o);
            ry += 21;
            u.tx (x + 6, ry + 3, "Count-in", c.dim);
            u.choice ("rs_countin", fx, ry, 96, { "None", "1 bar", "2 bars", "4 bars" }, countIn, [this] (int i) { countIn = i; },
                      "Bars before the audio: the region starts that much earlier (on REAPER's grid)");
            ry += 21 + 6;
            int bx = x + w - 6 - Ui::btnW ("Make the song");
            action (u, "rs_make", bx, ry, "Make the song", "plus", [this] { commit(); }, "Makes the region in REAPER and picks the song (Return)");
            bx -= 6 + Ui::btnW ("Cancel");
            action (u, "rs_cancel", bx, ry, "Cancel", "close", [this] { front.closeSheet(); }, "No new song (Esc)");
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.isKeyCode (juce::KeyPress::returnKey)) { commit(); return true; }
            return false;
        }

        void commit()
        {
            const int bars = barsFor[juce::jlimit (0, 3, countIn)];
            sl::ui::uiSettings().setValue ("countInBars", bars);
            sl::ui::uiSettings().saveIfNeeded();
            const auto songName = name.trim().isNotEmpty() ? name.trim() : juce::String ("Song");
            auto act = make;   // (the sheet goes away with closeSheet)
            front.closeSheet();
            act (songName, bars);
        }
    };

    //==============================================================================
    /** The plugin: REAPER plays the set, its regions are the songs; the lights' processor has the rest. */
    class PluginHost final : public Host
    {
    public:
        explicit PluginHost (HedronProcessor& p) : processor (p) {}

        bool isApp() const override { return false; }
        bool isPlaying() const override { return processor.getReaper().transport().playing; }
        double position() const override
        {
            const auto t = processor.getReaper().transport();
            return t.playing ? t.playPosition : t.editCursor;
        }
        void play() override { processor.stage (HedronProcessor::StageCommand::Play); }
        void stop() override { processor.stage (HedronProcessor::StageCommand::Stop); }
        void togglePlay() override { processor.stage (HedronProcessor::StageCommand::PlayStop); }
        void togglePause() override { processor.stage (HedronProcessor::StageCommand::PlayStop); }
        void seek (double s) override { processor.getReaper().seek (s); }

        std::vector<SongInfo> songs() const override
        {
            // REAPER's regions, read again at most a few times a second (the pages ask every frame)
            const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
            if (now - readAt > 0.25)
            {
                readAt = now;
                std::vector<TimelineMarker> markers;
                regions.clear();
                if (processor.getReaper().readMarkers (markers))
                    for (const auto& m : markers)
                        if (m.region) regions.push_back (m);
                std::sort (regions.begin(), regions.end(), [] (const TimelineMarker& a, const TimelineMarker& b) { return a.time < b.time; });
            }
            std::vector<SongInfo> out;
            for (int i = 0; i < (int) regions.size(); ++i)
            {
                SongInfo s;
                s.marker = i;
                s.name = regions[(size_t) i].name;
                s.start = regions[(size_t) i].time;
                s.end = regions[(size_t) i].end;
                out.push_back (s);
            }
            return out;
        }
        int currentSong() const override { return songAt (songs(), position()); }
        void goToSong (int song, bool andPlay) override
        {
            const auto all = songs();
            if (! juce::isPositiveAndBelow (song, (int) all.size())) return;
            seek (all[(size_t) song].start);
            if (! isPlaying())
                if (const int inShow = showSong (song); inShow >= 0 && inShow != processor.getCurrentSong()) processor.goToSongStandingStill (inShow);
            if (andPlay && ! isPlaying()) play();
        }
        void stepSong (int delta) override
        {
            processor.stage (delta < 0 ? HedronProcessor::StageCommand::PrevSong : HedronProcessor::StageCommand::NextSong);
        }
        void stepPart (int delta) override { processor.stageStepPart (delta); }
        int showSong (int song) const override
        {
            const auto all = songs();
            if (! juce::isPositiveAndBelow (song, (int) all.size())) return -1;
            const auto& region = regions[(size_t) all[(size_t) song].marker];
            return processor.readShow ([&region, song] (const Show& s)
            {
                // the region's number, else its name, else (no song is tied to a region) its place
                for (size_t i = 0; i < s.songs.size(); ++i) if (s.songs[i].region >= 0 && s.songs[i].region == region.number) return (int) i;
                for (size_t i = 0; i < s.songs.size(); ++i) if (s.songs[i].name.trim().equalsIgnoreCase (region.name.trim())) return (int) i;
                return juce::isPositiveAndBelow (song, (int) s.songs.size()) && s.songs[(size_t) song].region < 0 ? song : -1;
            });
        }
        bool isLeftoverSong (int k) const override
        {
            const auto all = songs();
            for (int i = 0; i < (int) all.size(); ++i) if (showSong (i) == k) return false;
            return juce::isPositiveAndBelow (k, processor.readShow ([] (const Show& s) { return (int) s.songs.size(); }));
        }
        bool removeLeftoverSong (int k) override
        {
            if (! isLeftoverSong (k)) return false;
            processor.editShow ([k] (Show& s) { if (juce::isPositiveAndBelow (k, (int) s.songs.size())) s.songs.erase (s.songs.begin() + k); });
            return true;
        }
        bool setShowSongColours (int k, const SongPalette& p) override
        {
            if (! juce::isPositiveAndBelow (k, processor.readShow ([] (const Show& s) { return (int) s.songs.size(); }))) return false;
            processor.editShow ([k, &p] (Show& s) { if (juce::isPositiveAndBelow (k, (int) s.songs.size())) s.songs[(size_t) k].palette = p; });
            return true;
        }
        double bpmAt (double t) const override
        {
            // REAPER's tempo there: how far apart its beat lines are (in quarter notes a minute, as REAPER says it)
            const auto& grid = readGrid();
            auto it = std::upper_bound (grid.begin(), grid.end(), t, [] (double x, const GridLine& l) { return x < l.time; });
            if (it == grid.begin() || it == grid.end()) return 0.0;
            const auto& line = *(it - 1);
            const auto& next = *it;
            const double dt = next.time - line.time;
            // two bar lines in a row: the grid has no beat lines there, the tempo isn't known from it
            if (dt <= 0.0 || (line.beat == 0 && next.beat == 0 && next.bar != line.bar)) return 0.0;
            return 60.0 * line.beatQN / dt;
        }
        juce::String barAt (double from, double t) const override
        {
            // "12.3": the bar and beat in REAPER's grid, counted from the song's start (its region's first bar is 1)
            const auto& grid = readGrid();
            auto lineAt = [&grid] (double x) -> const GridLine*
            {
                auto it = std::upper_bound (grid.begin(), grid.end(), x + 1.0e-6, [] (double y, const GridLine& l) { return y < l.time; });
                return it == grid.begin() ? nullptr : &*(it - 1);
            };
            const auto* at = lineAt (t);
            const auto* start = lineAt (from);
            if (at == nullptr) return {};
            const int bar = at->bar - (start != nullptr ? start->bar : 1) + 1;
            return juce::String (bar) + "." + juce::String (at->beat + 1);
        }
        StageView stageView() override
        {
            // the song REAPER is in, the one after it, and how far it is through it (its parts are on REAPER's items)
            StageView v;
            const auto all = songs();
            const double pos = position();
            v.songs = (int) all.size();
            v.song = songAt (all, pos);
            if (! juce::isPositiveAndBelow (v.song, (int) all.size())) return v;
            const auto& sg = all[(size_t) v.song];
            v.songName = sg.name;
            v.songTime = pos - sg.start;
            v.songLength = juce::jmax (0.0, sg.end - sg.start);
            v.songLeft = juce::jmax (0.0, sg.end - pos);
            v.soundOver = pos >= sg.end;
            v.setLeft = all.empty() ? 0.0 : juce::jmax (0.0, all.back().end - pos);
            if (v.song + 1 < (int) all.size()) { v.next = v.song + 1; v.nextName = all[(size_t) v.next].name; v.nextIn = juce::jmax (0.0, all[(size_t) v.next].start - pos); }
            v.nextWaits = false;
            v.progress = v.songLength > 0.0 ? juce::jlimit (0.0, 1.0, (pos - sg.start) / v.songLength) : 0.0;
            v.barFrom = sg.start;
            v.barTo = sg.end;
            return v;
        }

        bool blackout() const override
        {
            auto* p = processor.params.getParameter (HedronProcessor::paramBlackout);
            return p != nullptr && p->getValue() >= 0.5f;
        }
        void setBlackout (bool on) override
        {
            if (auto* p = processor.params.getParameter (HedronProcessor::paramBlackout)) p->setValueNotifyingHost (on ? 1.0f : 0.0f);
        }
        bool workLight() const override { return processor.workLight.load(); }
        void setWorkLight (bool on) override { processor.workLight.store (on); }

        juce::String setName() const override { return "REAPER"; }
        bool looksDirty() const override { return false; }

        void renameSong (Frontend& front, int i) override
        {
            const auto all = songs();
            if (! juce::isPositiveAndBelow (i, (int) all.size())) return;
            const int region = regions[(size_t) all[(size_t) i].marker].number;
            front.prompt ("Rename the song", "The song's name, and its region's in REAPER.", all[(size_t) i].name, [this, i, region] (const juce::String& typed)
            {
                const auto t = typed.trim();
                if (t.isEmpty()) return;
                const int k = showSong (i);
                processor.editShow ([&] (Show& s)
                {
                    if (! juce::isPositiveAndBelow (k, (int) s.songs.size())) return;
                    s.songs[(size_t) k].name = t;
                    if (region >= 0) s.songs[(size_t) k].regionName = t;
                });
                auto& reaper = processor.getReaper();
                std::vector<TimelineMarker> markers;
                if (region >= 0 && reaper.readMarkers (markers))
                    for (const auto& m : markers)
                        if (m.region && m.number == region && m.name != t) reaper.renameRegion (region, m.time, m.end, t);
                readAt = -1.0;
            }, "Rename");
        }
        void deleteSong (Frontend& front, int i) override
        {
            const auto all = songs();
            if (! juce::isPositiveAndBelow (i, (int) all.size())) return;
            const auto name = all[(size_t) i].name;
            const int region = regions[(size_t) all[(size_t) i].marker].number;
            Answer del; del.label = "Delete"; del.icon = "trash"; del.danger = true;
            del.act = [this, i, region]
            {
                const int k = showSong (i);
                if (region >= 0) processor.getReaper().removeRegion (region);
                processor.editShow ([k] (Show& s) { if (juce::isPositiveAndBelow (k, (int) s.songs.size())) s.songs.erase (s.songs.begin() + k); });
                readAt = -1.0;
            };
            Answer keep; keep.label = "Keep"; keep.esc = true;
            front.ask ("Delete " + name + "?", "The song goes, with its parts in the light show, and its region in REAPER (REAPER's undo brings the region back; "
                       "the audio stays where it is).", { del, keep });
        }

        void saveLightShow (Frontend& front) override
        {
            pickFiles (chooser, "Save the light show", lightShowFolder(), "*.hedron",
                       juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                       [this, &front] (const juce::Array<juce::File>& picked)
            {
                auto f = picked.getFirst();
                if (f == juce::File()) return;
                if (! f.hasFileExtension ("hedron")) f = f.withFileExtension ("hedron");
                juce::String err;
                if (processor.saveShowFile (f, err)) keepFolder (f);
                else front.say ("Couldn't save the light show", err);
            });
        }
        void loadLightShow (Frontend& front) override
        {
            pickFiles (chooser, "Load a light show", lightShowFolder(), "*.hedron;*.slshow;*.json",
                       juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                       [this, &front] (const juce::Array<juce::File>& picked)
            {
                const auto f = picked.getFirst();
                if (! f.existsAsFile()) return;
                juce::String err;
                if (processor.loadShowFile (f, err)) keepFolder (f);
                else front.say ("Couldn't load the light show", err);
            });
        }

        void addSong (Frontend& front) override
        {
            // the song from its audio in REAPER (the selected audio item, or the one under the cursor) as a region
            // with a count-in (as the old interface's + Song did)
            auto& reaper = processor.getReaper();
            if (! reaper.isConnected())
            {
                Answer empty; empty.label = "Empty song"; empty.icon = "plus"; empty.act = [this] { addEmptySong(); };
                Answer cancel; cancel.label = "Cancel"; cancel.esc = true;
                front.ask ("REAPER isn't answering",
                           "Hedron makes a song's region through REAPER's OSC (its remote control port). Lights page, MIDI section: the REAPER OSC row says how to switch it on.\n\n"
                           "Or make a region in REAPER yourself (select the song's time, Shift+R): it shows up here as a song. "
                           "An empty song has no region: its parts follow REAPER's position only once it has one.",
                           { empty, cancel });
                return;
            }
            const auto audio = reaper.songAudio (reaper.transport().editCursor);
            if (! audio.found)
            {
                Answer empty; empty.label = "Empty song"; empty.icon = "plus"; empty.act = [this] { addEmptySong(); };
                Answer cancel; cancel.label = "Cancel"; cancel.esc = true;
                front.ask ("No audio found",
                           "Put the song's audio on a track in REAPER and select it (or put REAPER's cursor in it), then press Add again: "
                           "Hedron makes the song's region from it.\n\nOr make a region in REAPER yourself: it shows up here as a song.",
                           { empty, cancel });
                return;
            }

            auto name = songNameFromFile (audio.takeName.isNotEmpty() ? audio.takeName : audio.file);
            if (name.isEmpty()) name = "Song";
            std::vector<TimelineMarker> before;
            reaper.readMarkers (before);
            // a region that already runs over this audio (with or without a count-in): pick its song
            const auto there = std::find_if (before.begin(), before.end(), [&] (const TimelineMarker& m)
                                             { return m.region && std::abs (m.end - audio.end) < 0.05 && m.time <= audio.start + 0.05; });
            if (there != before.end())
            {
                pickRegionSong (before, [n = there->number] (const TimelineMarker& m) { return m.number == n; });
                front.say ("The song is there already", "That audio has its song (region) already: it's picked in the setlist.");
                return;
            }
            // its name and the count-in, then the region
            front.open (std::make_unique<RegionSongSheet> (front, name, [this, &front, audio] (const juce::String& songName, int bars)
            {
                auto& rb = processor.getReaper();
                TimelineData data;
                rb.read (data);
                int counted = 0;
                const double start = bars > 0 ? barsBefore (data.grid, audio.start, bars, &counted) : audio.start;
                rb.addRegion (start, audio.end, songName);
                std::vector<TimelineMarker> after;
                rb.readMarkers (after);
                pickRegionSong (after, [start] (const TimelineMarker& m) { return std::abs (m.time - start) < 0.05; });
                if (counted < bars)
                    front.say ("Not enough room for the count-in",
                               "The audio starts too close to the beginning of the project for " + juce::String (bars) + " bars before it"
                               + (counted > 0 ? " (the region starts " + juce::String (counted) + (counted == 1 ? " bar" : " bars") + " before it)." : ".")
                               + "\n\nFor the full count-in: move the audio later in REAPER (on a bar line) and drag the region's start back, "
                                 "or delete the song and press Add again.");
            }));
        }

    private:
        HedronProcessor& processor;
        Follow follow { processor };
        mutable std::vector<TimelineMarker> regions;
        mutable double readAt = -1.0;
        // REAPER's grid (bars, beats, tempo), read again when the project changed (at most twice a second)
        mutable std::vector<GridLine> grid_;
        mutable int gridChange = -1;
        mutable double gridAt = -1.0;
        const std::vector<GridLine>& readGrid() const
        {
            const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
            if (now - gridAt < 0.5) return grid_;
            gridAt = now;
            auto& reaper = processor.getReaper();
            if (! reaper.isConnected()) { grid_.clear(); gridChange = -1; return grid_; }
            if (const int change = reaper.changeCount(); change != gridChange || grid_.empty())
            {
                TimelineData data;
                if (reaper.read (data)) { grid_ = std::move (data.grid); gridChange = change; }
            }
            return grid_;
        }
        std::unique_ptr<juce::FileChooser> chooser;

        /** A song with no region (REAPER isn't answering, or there's no audio for it). */
        void addEmptySong()
        {
            int index = 0;
            processor.editShow ([&] (Show& s)
            {
                Song song;
                song.name = "Song " + juce::String ((int) s.songs.size() + 1);
                s.songs.push_back (song);
                index = (int) s.songs.size() - 1;
            });
            processor.goToSong (index);
        }

        /** The light show's songs follow REAPER's regions again, and the song of the region `which` picks is picked. */
        void pickRegionSong (const std::vector<TimelineMarker>& markers, std::function<bool (const TimelineMarker&)> which)
        {
            int index = -1;
            processor.editShow ([&] (Show& s)
            {
                followRegions (s.songs, markers);
                for (int i = 0; i < (int) s.songs.size(); ++i)
                    for (const auto& m : markers)
                        if (m.region && m.number == s.songs[(size_t) i].region && which (m)) index = i;
            });
            if (index >= 0) processor.goToSong (index);
            readAt = -1.0;   // the setlist reads REAPER's regions again now
        }
        static juce::File lightShowFolder()
        {
            const juce::File kept (sl::ui::uiSettings().getValue ("lightShowFolder"));
            return kept.isDirectory() ? kept : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        }
        static void keepFolder (const juce::File& f) { sl::ui::uiSettings().setValue ("lightShowFolder", f.getParentDirectory().getFullPathName()); sl::ui::uiSettings().saveIfNeeded(); }
    };
}

std::unique_ptr<Host> makeAppHost (AppSession& s) { return std::make_unique<AppSessionHost> (s); }
std::unique_ptr<Host> makePluginHost (HedronProcessor& p) { return std::make_unique<PluginHost> (p); }

}
