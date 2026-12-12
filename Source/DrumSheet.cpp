#include "AppSheets.h"
#include "FilePick.h"
#include "NumberField.h"
#include "DrumPlugin.h"

namespace sl::app
{

using namespace sl::ui;

namespace
{

/** The drums played live: a trigger module's notes play sounds, at any time. */
struct DrumSheet final : Sheet, private juce::Timer
{
    //==========================================================================
    /** One drum, on two lines: what plays it and what it sounds like; where it goes and how. */
    struct Row final : juce::Component
    {
        static constexpr int height = 82;

        Row (DrumSheet& s, int i) : sheet (s), index (i)
        {
            name.setFont (fonts::mono (15.0f));
            name.setSelectAllWhenFocused (true);
            name.onTextChange = [this] { change ("Name the drum", [this] (DrumTrigger& d) { d.name = name.getText().trim(); }); };

            note.setRange (-1.0, 127.0, 1.0);
            note.textFromValueFunction = [] (double v) { return v < 0.0 ? juce::String ("none") : juce::String (juce::roundToInt (v)); };
            note.valueFromTextFunction = [] (const juce::String& t) { return t.trim().startsWithIgnoreCase ("n") ? -1.0 : (double) t.getIntValue(); };
            note.setTooltip ("The MIDI note that plays this drum, 0 to 127. Click and type it, or press Learn and hit the drum.");
            number (note, "Drum note", [] (DrumTrigger& d, int v) { d.note = v; });
            learn.setTooltip ("Press it, then hit the drum: its note is this drum's from then on.");
            learn.onClick = [this] { auto& d = sheet.session.drums; d.learn (d.learning() == index ? -1 : index); sheet.load(); };

            channel.addItem ("Any channel", 1);
            for (int c = 1; c <= 16; ++c) channel.addItem ("Channel " + juce::String (c), c + 1);
            channel.setTooltip ("The MIDI channel the module plays it on. Any is right, unless two modules send the same note.");
            channel.onChange = [this] { change ("Drum channel", [this] (DrumTrigger& d) { d.channel = channel.getSelectedId() - 1; }); };

            sound.setTooltip ("What it sounds like: one of Hedron's, or your own sound file (WAV, AIFF, FLAC, MP3).");
            sound.onChange = [this] { soundPicked(); };
            test.setTooltip ("Plays it once.");
            test.onClick = [this] { sheet.session.drums.test (index); };
            mute.onClick = [this] { change ("Mute the drum", [this] (DrumTrigger& d) { d.muted = mute.getToggleState(); }); };
            styleDestructive (remove);
            remove.onClick = [this] { sheet.session.drums.remove (index); };

            goes.setTooltip ("The interface's output it goes to, at the place you're in.");
            goes.onChange = [this]
            {
                if (auto outs = pickedOutputs (goes, sheet.session.outputNames(), sheet.session.engine.numOutputs()))
                    sheet.session.drums.sendTo (index, *outs);
            };
            slider (volume, 0.0, 2.0, 0.01, "Drum volume", [] (DrumTrigger& d, double v) { d.gain = (float) v; });
            makeFader (volume, 1.0);
            volume.setDoubleClickReturnValue (true, 1.0);
            slider (dynamics, 0.0, 1.0, 0.01, "Drum dynamics", [] (DrumTrigger& d, double v) { d.dynamics = (float) v; });
            dynamics.setDoubleClickReturnValue (true, 1.0);
            dynamics.setTooltip ("All the way right: as loud as the drummer hits (the velocity). All the way left: every hit the same, the usual metal kick.");
            softest.setRange (1.0, 127.0, 1.0);
            softest.setTooltip ("Hits softer than this velocity don't play: for a drum that answers when another one is hit. 1: all of them play.");
            number (softest, "Softest hit", [] (DrumTrigger& d, int v) { d.softest = v; });
            apart.setRange (0.0, 200.0, 1.0);
            apart.setTooltip ("Two hits closer together than this (milliseconds) are one: for a drum that triggers twice. 0: off. Fast double kick needs it under 50.");
            number (apart, "Double hits", [] (DrumTrigger& d, int v) { d.apartMs = v; });
            pluginNote.setRange (-1.0, 127.0, 1.0);
            pluginNote.textFromValueFunction = [] (double v) { return v < 0.0 ? juce::String ("same") : juce::String (juce::roundToInt (v)); };
            pluginNote.valueFromTextFunction = [] (const juce::String& t) { return t.trim().startsWithIgnoreCase ("s") ? -1.0 : (double) t.getIntValue(); };
            pluginNote.setTooltip ("The note the plugin gets for this drum: most drum plugins have the kick on 36 and the snare on 38. Same: the one the module sent.");
            number (pluginNote, "Plugin note", [] (DrumTrigger& d, int v) { d.pluginNote = v; });

            auto caption = [this] (juce::Label& l, const char* text) { styleSectionLabel (l, text); l.setMinimumHorizontalScale (0.7f); addAndMakeVisible (l); };
            caption (noteLabel, "Note");
            caption (goesLabel, "Goes to");
            caption (volumeLabel, "Volume");
            caption (dynamicsLabel, "Dynamics");
            caption (softestLabel, "Softest");
            caption (apartLabel, "Double ms");
            caption (pluginLabel, "Plugin's note");
            for (juce::Component* c : std::initializer_list<juce::Component*> { &name, &note, &learn, &channel, &sound, &test, &mute, &remove, &goes, &volume, &dynamics, &softest, &apart, &pluginNote })
                addAndMakeVisible (*c);
        }

        const DrumTrigger* get() const { return sheet.session.drums.get (index); }
        void change (const juce::String& what, const std::function<void (DrumTrigger&)>& fn) { sheet.session.drums.change (index, what, fn); }

        /** A value dragged or typed: a drag is one step for Undo. */
        void set (juce::Slider& s, const juce::String& what, const std::function<void (DrumTrigger&)>& fn)
        {
            const bool held = s.isMouseButtonDown (true);
            sheet.session.drums.drag (! held || firstDrag, index, what, fn);
            firstDrag = ! held;
        }
        void number (NumberField& f, const juce::String& what, std::function<void (DrumTrigger&, int)> fn)
        {
            f.onDragStart = [this] { firstDrag = true; };
            f.onValueChange = [this, &f, what, fn] { set (f, what, [&] (DrumTrigger& d) { fn (d, juce::roundToInt (f.getValue())); }); };
        }
        void slider (juce::Slider& s, double low, double high, double step, const juce::String& what, std::function<void (DrumTrigger&, double)> fn)
        {
            s.setSliderStyle (juce::Slider::LinearBar);
            s.setRange (low, high, step);
            s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            s.onDragStart = [this] { firstDrag = true; };
            s.onValueChange = [this, &s, what, fn] { set (s, what, [&] (DrumTrigger& d) { fn (d, s.getValue()); }); };
        }

        void soundPicked()
        {
            const int id = sound.getSelectedId();
            if (id >= 1 && id <= kBuiltInDrums)
                sheet.session.drums.setBuiltIn (index, id - 1);
            else if (id == 10) sheet.session.drums.useFileAgain (index);
            else if (id == 30) sheet.session.drums.usePluginFor (index);
            else if (id == 20)
            {
                load();   // (the box says what it plays until a file is picked)
                auto& session = sheet.session;
                pickFiles (sheet.chooser, "The drum's sound", session.set().file != juce::File() ? session.set().file.getParentDirectory()
                                                                                               : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                           AppSession::audioWildcard(), juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                           [safe = juce::Component::SafePointer<Row> (this)] (const juce::Array<juce::File>& picked)
                {
                    const auto f = picked.getFirst();
                    if (safe == nullptr || ! f.existsAsFile()) return;
                    safe->sheet.session.drums.setFile (safe->index, f);
                });
            }
        }

        void load()
        {
            const auto* d = get();
            if (d == nullptr) return;
            auto& session = sheet.session;
            const auto called = session.drums.nameOf (index);
            if (! name.hasKeyboardFocus (true) && name.getText() != d->name) name.setText (d->name, false);
            name.setTitle ("Drum " + juce::String (index + 1) + " name");
            note.setTitle (called + " note");
            learn.setTitle (called + " learn");
            channel.setTitle (called + " channel");
            sound.setTitle (called + " sound");
            test.setTitle (called + " test");
            mute.setTitle (called + " mute");
            remove.setTitle (called + " remove");
            goes.setTitle (called + " goes to");
            volume.setTitle (called + " volume");
            dynamics.setTitle (called + " dynamics");
            softest.setTitle (called + " softest");
            apart.setTitle (called + " double hits");
            auto show = [] (juce::Slider& s, double v) { if (! s.isMouseButtonDown (true)) s.setValue (v, juce::dontSendNotification); };
            show (note, d->note);
            show (volume, d->gain);
            show (dynamics, d->dynamics);
            show (softest, d->softest);
            show (apart, d->apartMs);
            show (pluginNote, d->pluginNote);
            pluginNote.setTitle (called + " plugin note");
            const bool waits = session.drums.learning() == index;
            learn.setButtonText (waits ? "Hit it now..." : "Learn");
            learn.setToggleState (waits, juce::dontSendNotification);
            channel.setSelectedId (d->channel + 1, juce::dontSendNotification);
            mute.setToggleState (d->muted, juce::dontSendNotification);

            sound.clear (juce::dontSendNotification);
            for (int i = 0; i < kBuiltInDrums; ++i) sound.addItem (juce::String (builtInDrumName (i)) + " (Hedron's)", i + 1);
            sound.addSeparator();
            if (d->file.isNotEmpty())
            {
                const auto f = session.set().resolve (d->file);
                sound.addItem (f.getFileName() + (f.existsAsFile() ? "" : " (missing: Hedron's plays)"), 10);
            }
            sound.addItem ("Choose a file...", 20);
            // the plugin plays it: its volume and outputs are the plugin's, the note it gets is asked instead
            const bool plugged = session.drums.playedByPlugin (index);
            if (session.drums.hasPlugin()) { sound.addSeparator(); sound.addItem (session.drums.pluginName() + " (plugin)", 30); }
            sound.setSelectedId (plugged ? 30 : d->file.isNotEmpty() ? 10 : d->sound + 1, juce::dontSendNotification);
            for (juce::Component* c : std::initializer_list<juce::Component*> { &goesLabel, &goes, &volumeLabel, &volume }) c->setVisible (! plugged);
            for (juce::Component* c : std::initializer_list<juce::Component*> { &pluginLabel, &pluginNote }) c->setVisible (plugged);
            fillOutputPicker (goes, session.outputNames(), session.engine.numOutputs(), session.drums.goesTo (index));
        }

        void tick()
        {
            const auto& drums = sheet.session.drums;
            const int hits = drums.hits (index);
            const float before = glow;
            if (seen < 0) seen = hits;
            if (hits != seen) { seen = hits; glow = 1.0f; velocity = drums.lastVelocity (index); }
            else glow = glow < 0.04f ? 0.0f : glow * 0.85f;
            if (glow != before) repaint (0, 0, 44, height);
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (colours::divider);
            g.fillRect (0, height - 1, getWidth(), 1);
            // the dot lights up with every hit; under it how hard the last one was
            const auto dot = juce::Rectangle<float> (8.0f, 11.0f, 16.0f, 16.0f);
            g.setColour (colours::panelHi.interpolatedWith (colours::bright, glow));
            g.fillEllipse (dot);
            g.setColour (colours::outline);
            g.drawEllipse (dot, 1.0f);
            if (velocity > 0)
            {
                g.setFont (fonts::mono (14.0f));
                g.setColour (colours::text);
                g.drawText (juce::String (velocity), 0, 42, 34, 24, juce::Justification::centred);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().withTrimmedBottom (4);
            auto a = r.removeFromTop (38).reduced (0, 4);
            auto b = r.removeFromTop (38).reduced (0, 4);
            a.removeFromLeft (36);
            b.removeFromLeft (36);
            auto take = [] (juce::Rectangle<int>& from, int w) { auto c = from.removeFromLeft (w); from.removeFromLeft (6); return c; };
            name.setBounds (take (a, 116));
            noteLabel.setBounds (take (a, 40));
            note.setBounds (take (a, 76));
            learn.setBounds (take (a, 106));
            channel.setBounds (take (a, 118));
            remove.setBounds (a.removeFromRight (76));
            a.removeFromRight (6);
            mute.setBounds (a.removeFromRight (66));
            a.removeFromRight (6);
            test.setBounds (a.removeFromRight (54));
            a.removeFromRight (6);
            sound.setBounds (a);
            pluginLabel.setBounds (b.withWidth (110));
            pluginNote.setBounds (b.withTrimmedLeft (116).withWidth (90));
            goesLabel.setBounds (take (b, 62));
            goes.setBounds (take (b, 180));
            volumeLabel.setBounds (take (b, 60));
            apart.setBounds (b.removeFromRight (70));
            apartLabel.setBounds (b.removeFromRight (76));
            b.removeFromRight (6);
            softest.setBounds (b.removeFromRight (70));
            softestLabel.setBounds (b.removeFromRight (64));
            b.removeFromRight (6);
            const int w = (b.getWidth() - 88) / 2;
            volume.setBounds (take (b, w).reduced (0, 4));
            dynamicsLabel.setBounds (take (b, 70));
            dynamics.setBounds (b.reduced (0, 4));
        }

        DrumSheet& sheet;
        int index;
        bool firstDrag = true;
        float glow = 0.0f;
        int seen = -1, velocity = 0;
        juce::TextEditor name;
        NumberField note, softest, apart, pluginNote;
        juce::TextButton learn { "Learn" }, test { "Test" }, remove { "Remove" };
        juce::ComboBox channel, sound, goes;
        juce::ToggleButton mute { "Mute" };
        juce::Slider volume, dynamics;
        juce::Label noteLabel, goesLabel, volumeLabel, dynamicsLabel, softestLabel, apartLabel, pluginLabel;
    };

    //==========================================================================
    explicit DrumSheet (AppSession& s) : Sheet ("Drum triggers", 1040, 640), session (s)
    {
        styleBody (intro, "The drummer's trigger module plays these, at any time: STOP, BLACKOUT and the set's volume don't touch them.");
        addAndMakeVisible (intro);
        styleSectionLabel (moduleLabel, "Module");
        addAndMakeVisible (moduleLabel);
        module.setTitle ("Trigger module");
        module.setTooltip ("The MIDI input the module is plugged into, at the place you're in. Any: every input plays the drums, but a note that fires a sample pad "
                           "or belongs to the foot switch stays theirs.");
        module.onChange = [this]
        {
            const int id = module.getSelectedId();
            if (id == 1) session.drums.setModule ({});
            else if (id >= 10) session.drums.setModule (module.getText());
        };
        addAndMakeVisible (module);
        for (auto* l : { &delay, &heard })
        {
            l->setFont (fonts::mono (14.0f));
            l->setMinimumHorizontalScale (0.7f);
            addAndMakeVisible (*l);
        }
        delay.setTooltip ("From the module's note to the interface's output, about. The module's own delay comes on top. Live drums want it at 10 ms or less.");
        faster.setTooltip ("The audio interface's buffer at 128 samples: less delay. Listen for crackles after it; Setup, step 1, sets it back. Not while the set plays.");
        faster.onClick = [this]
        {
            const auto error = session.drums.goFaster();
            if (error.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "The interface didn't take it", error);
            load();
        };
        addChildComponent (faster);
        styleSectionLabel (pluginLabel, "Plugin");
        addAndMakeVisible (pluginLabel);
        pluginButton.setTitle ("Drum plugin");
        pluginButton.setTooltip ("A VST3 drum plugin or sampler that plays the drums instead of Hedron's own sounds. It runs apart from Hedron: if it crashes, the set plays on, "
                                 "Hedron's sounds take over and it's started again.");
        pluginButton.onClick = [this] { pluginMenu(); };
        addAndMakeVisible (pluginButton);
        pluginStatus.setFont (fonts::mono (14.0f));
        pluginStatus.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (pluginStatus);
        openPlugin.setTooltip ("The plugin's own window: pick its kit and sounds there. What you set is kept with the set.");
        openPlugin.onClick = [this] { session.drums.openPlugin(); };
        addChildComponent (openPlugin);
        retry.onClick = [this] { session.drums.retryPlugin(); };
        addChildComponent (retry);
        for (int pair = 0; pair < kPluginPairs; ++pair)
        {
            auto& box = pluginGoes[(size_t) pair];
            auto& label = pluginGoesLabel[(size_t) pair];
            styleSectionLabel (label, pair == 0 ? juce::String ("Goes to") : "Out " + juce::String (2 * pair + 1) + "/" + juce::String (2 * pair + 2));
            label.setMinimumHorizontalScale (0.7f);
            box.setTitle (pair == 0 ? juce::String ("Plugin goes to") : "Plugin out " + juce::String (2 * pair + 1) + "/" + juce::String (2 * pair + 2));
            box.setTooltip ("Where the plugin's outputs go at the place you're in. A plugin with more than one pair (kick on one, snare on the other) can go to several.");
            box.onChange = [this, pair]
            {
                if (auto outs = pickedOutputs (pluginGoes[(size_t) pair], session.outputNames(), session.engine.numOutputs()))
                    session.drums.sendPluginTo (pair, *outs);
            };
            addChildComponent (label);
            addChildComponent (box);
        }
        styleSectionLabel (pluginVolumeLabel, "Volume");
        addChildComponent (pluginVolumeLabel);
        pluginVolume.setTitle ("Plugin volume");
        pluginVolume.setSliderStyle (juce::Slider::LinearBar);
        pluginVolume.setRange (0.0, 2.0, 0.01);
        pluginVolume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        pluginVolume.setDoubleClickReturnValue (true, 1.0);
        makeFader (pluginVolume, 1.0);
        pluginVolume.onDragStart = [this] { firstDrag = true; };
        pluginVolume.onValueChange = [this]
        {
            const bool held = pluginVolume.isMouseButtonDown (true);
            session.drums.setPluginVolume (! held || firstDrag, (float) pluginVolume.getValue());
            firstDrag = ! held;
        };
        addChildComponent (pluginVolume);
        add.setTooltip ("Another drum: press it, then hit the drum.");
        add.onClick = [this] { session.drums.add(); };
        addAndMakeVisible (add);
        usual.setTooltip ("Kick on MIDI note 36, snare on 38.");
        usual.onClick = [this] { session.drums.setUp(); };
        addChildComponent (usual);
        view.setViewedComponent (&holder, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        session.drums.forgetNotes();
        load();
        startTimerHz (30);
    }

    /** The plugins on this computer, drum plugins and samplers first; or a file; or none. */
    void pluginMenu()
    {
        const auto found = findDrumPlugins();
        juce::PopupMenu menu, others;
        bool some = false;
        for (size_t i = 0; i < found.size(); ++i)
        {
            if (found[i].drums)
            {
                if (! some) menu.addSectionHeader ("Drum plugins and samplers");
                some = true;
                menu.addItem (100 + (int) i, found[i].name);
            }
            else others.addItem (100 + (int) i, found[i].name);
        }
        if (others.getNumItems() > 0) menu.addSubMenu (some ? "Other plugins" : "Your plugins", others);
        if (found.empty()) menu.addItem (3, "(no VST3 plugins on this computer)", false);
        menu.addSeparator();
        menu.addItem (2, "Pick a plugin file (.vst3)...");
        if (session.drums.hasPlugin()) menu.addItem (1, "No plugin: Hedron's own sounds");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (pluginButton), [safe = juce::Component::SafePointer<DrumSheet> (this), found] (int result)
        {
            if (safe == nullptr) return;
            if (result >= 100 && result - 100 < (int) found.size()) safe->session.drums.loadPlugin (found[(size_t) (result - 100)].file);
            else if (result == 1) safe->session.drums.noPlugin();
            else if (result == 2)
                pickFiles (safe->chooser, "A VST3 drum plugin", juce::File ("/Library/Audio/Plug-Ins/VST3"), "*.vst3",
                           juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                           [safe] (const juce::Array<juce::File>& picked) { if (safe != nullptr && picked.getFirst().exists() && ! picked.isEmpty()) safe->session.drums.loadPlugin (picked.getFirst()); });
        });
    }

    void loadPlugin()
    {
        auto& drums = session.drums;
        using T = LiveDrums::Tone;
        const bool set = drums.hasPlugin();
        const auto tone = drums.pluginTone();
        pluginButton.setButtonText (set ? drums.pluginName() + "..." : juce::String ("Load a drum plugin..."));
        pluginStatus.setText (drums.pluginText(), juce::dontSendNotification);
        pluginStatus.setColour (juce::Label::textColourId, tone == T::Quiet ? colours::dim : tone == T::Good ? colours::ok : tone == T::Bad ? colours::bad : colours::hot);
        openPlugin.setVisible (set);
        openPlugin.setEnabled (drums.canOpenPlugin());
        retry.setVisible (drums.canRetryPlugin());
        const int pairs = drums.pluginPairs();
        for (int pair = 0; pair < kPluginPairs; ++pair)
        {
            const bool there = set && pair < pairs;
            pluginGoes[(size_t) pair].setVisible (there);
            pluginGoesLabel[(size_t) pair].setVisible (there);
            if (there) fillOutputPicker (pluginGoes[(size_t) pair], session.outputNames(), session.engine.numOutputs(), drums.pluginGoesTo (pair));
        }
        pluginVolumeLabel.setVisible (set);
        pluginVolume.setVisible (set);
        if (! pluginVolume.isMouseButtonDown (true)) pluginVolume.setValue (drums.pluginVolume(), juce::dontSendNotification);
        if (set != pluginShown) { pluginShown = set; resized(); }
    }

    void sessionChanged() override { load(); }

    void load()
    {
        const auto& drums = session.set().drums;
        if (rows.size() != drums.size())
        {
            rows.clear();
            for (int i = 0; i < (int) drums.size(); ++i)
            {
                rows.push_back (std::make_unique<Row> (*this, i));
                holder.addAndMakeVisible (*rows.back());
            }
            resized();
            if (session.drums.learning() >= 0) view.setViewPosition (0, holder.getHeight());   // (a new one, at the end)
        }
        for (auto& r : rows) r->load();
        loadPlugin();
        add.setEnabled (session.drums.canAdd());
        usual.setVisible (drums.empty());

        // the module
        const auto inputs = session.engine.midiInputs();
        const auto chosen = session.drums.module();
        const int at = chosen.isEmpty() ? -1 : matchMidiDevice (inputs, chosen);
        module.clear (juce::dontSendNotification);
        module.addItem ("Any MIDI input", 1);
        for (int i = 0; i < inputs.size(); ++i) module.addItem (inputs[i], 10 + i);
        if (chosen.isNotEmpty() && at < 0) module.addItem (chosen + " (not connected)", 2);
        module.setSelectedId (chosen.isEmpty() ? 1 : at >= 0 ? 10 + at : 2, juce::dontSendNotification);

        // the delay
        delay.setText (session.drums.delayText(), juce::dontSendNotification);
        delay.setColour (juce::Label::textColourId, session.drums.delayIsHigh() ? colours::hot : colours::text);
        faster.setVisible (session.drums.canBeFaster());
        faster.setEnabled (session.drums.mayGoFasterNow());
        heard.setText (session.drums.cameIn(), juce::dontSendNotification);
    }

    void timerCallback() override
    {
        for (auto& r : rows) r->tick();
        faster.setEnabled (session.drums.mayGoFasterNow());
        if (session.drums.poll()) load();
    }

    void layout (juce::Rectangle<int> r) override
    {
        intro.setBounds (r.removeFromTop (24));
        r.removeFromTop (4);
        auto line = r.removeFromTop (30);
        moduleLabel.setBounds (line.removeFromLeft (70));
        module.setBounds (line.removeFromLeft (300).reduced (0, 1));
        line.removeFromLeft (16);
        faster.setBounds (line.removeFromRight (150).reduced (0, 1));
        line.removeFromRight (8);
        delay.setBounds (line);
        r.removeFromTop (6);
        line = r.removeFromTop (30);
        pluginLabel.setBounds (line.removeFromLeft (70));
        pluginButton.setBounds (line.removeFromLeft (300).reduced (0, 1));
        line.removeFromLeft (16);
        openPlugin.setBounds (line.removeFromRight (150).reduced (0, 1));
        line.removeFromRight (8);
        if (retry.isVisible()) { retry.setBounds (line.removeFromRight (100).reduced (0, 1)); line.removeFromRight (8); }
        pluginStatus.setBounds (line);
        if (pluginShown)
        {
            r.removeFromTop (6);
            line = r.removeFromTop (28);
            line.removeFromLeft (70);
            pluginVolume.setBounds (line.removeFromRight (110).reduced (0, 4));
            pluginVolumeLabel.setBounds (line.removeFromRight (62));
            line.removeFromRight (8);
            for (int pair = 0; pair < kPluginPairs; ++pair)
            {
                pluginGoesLabel[(size_t) pair].setBounds (line.removeFromLeft (60));
                pluginGoes[(size_t) pair].setBounds (line.removeFromLeft (pair == 0 ? 150 : 110).reduced (0, 1));
                line.removeFromLeft (8);
            }
        }
        r.removeFromTop (8);
        auto bottom = r.removeFromBottom (32);
        add.setBounds (bottom.removeFromLeft (110));
        bottom.removeFromLeft (8);
        usual.setBounds (bottom.removeFromRight (250));
        heard.setBounds (bottom);
        r.removeFromBottom (8);
        view.setBounds (r);
        holder.setSize (r.getWidth() - 12, juce::jmax (1, (int) rows.size() * Row::height));
        for (size_t i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, (int) i * Row::height, holder.getWidth(), Row::height);
    }

    AppSession& session;
    juce::Label intro, moduleLabel, delay, heard, pluginLabel, pluginStatus, pluginVolumeLabel;
    juce::TextButton pluginButton, openPlugin { "Open the plugin" }, retry { "Try again" };
    std::array<juce::ComboBox, kPluginPairs> pluginGoes;
    std::array<juce::Label, kPluginPairs> pluginGoesLabel;
    juce::Slider pluginVolume;
    bool pluginShown = false, firstDrag = true;
    juce::ComboBox module;
    juce::TextButton faster { "Use 128 samples" }, add { "+ Drum" }, usual { "Kick on 36, snare on 38" };
    juce::Component holder;
    juce::Viewport view;               // (after what it shows)
    std::vector<std::unique_ptr<Row>> rows;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace

std::unique_ptr<Sheet> makeDrumSheet (AppSession& s) { return std::make_unique<DrumSheet> (s); }

} // namespace sl::app
