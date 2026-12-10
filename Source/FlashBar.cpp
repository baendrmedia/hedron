#include "FlashBar.h"

namespace sl::ui
{

FlashPad::FlashPad (HedronProcessor& p, UiState& s, int i) : processor (p), state (s), index (i) {}

void FlashPad::paint (juce::Graphics& g)
{
    const bool on = processor.isFlashShown (index);
    auto r = getLocalBounds().toFloat().reduced (3.0f);

    struct Info { juce::String title, lights, tags; bool empty, latch; int note; };
    const auto info = processor.readShow ([this] (const Show& s)
    {
        Info in { {}, {}, {}, true, false, -1 };
        if (! juce::isPositiveAndBelow (index, (int) s.flashes.size())) return in;
        auto& fl = s.flashes[(size_t) index];
        in.empty = fl.isEmpty();
        in.latch = fl.latch;
        if (s.midiIn.flashFirstNote >= 0 && s.midiIn.flashFirstNote + index <= 127)
            in.note = s.midiIn.flashFirstNote + index;
        if (! in.empty)
        {
            auto& look = s.presets[(size_t) fl.preset];
            in.title = fl.name.isNotEmpty() ? fl.name : (look.name.isNotEmpty() ? look.name : "Look " + presetLabel (fl.preset));
            const int n = (int) fl.fixtures.size();
            in.lights = n == (int) s.fixtures.size() ? juce::String ("all") : juce::String (n) + (n == 1 ? " light" : " lights");
            juce::StringArray tags;
            if (fl.latch) tags.add ("L");
            if (fl.bump) tags.add ("B");
            if (fl.part == FlashPart::Position) tags.add ("P");
            if (fl.part == FlashPart::Look) tags.add ("C");
            if (fl.part == FlashPart::Beam) tags.add ("G");
            if (fl.releaseBeats > 0.0f || fl.attackBeats > 0.0f) tags.add ("F");
            if (fl.toDownbeat) tags.add ("D");
            in.tags = tags.joinIntoString (" ");
        }
        return in;
    });

    const auto bg = on ? colours::accent
                       : dropHover ? colours::accent.withAlpha (0.35f)
                       : info.empty ? colours::panel : colours::panelHi.brighter (0.12f);
    fillPad (g, r, bg);
    outlinePad (g, r, on ? colours::accent.brighter (0.4f) : info.latch ? colours::accent : colours::outline, info.latch ? 2.0f : 1.0f);

    auto inner = r.reduced (7.0f, 5.0f);
    const auto textCol = on ? colours::ink : (info.empty ? colours::dim : colours::bright);
    const auto dimCol = on ? colours::ink.withAlpha (0.7f) : colours::dim;

    // top line: pad number and the MIDI note that plays it
    g.setFont (fonts::mono (13.0f));
    g.setColour (dimCol);
    auto top = inner.removeFromTop (15.0f);
    g.drawText (juce::String (index + 1), top, juce::Justification::centredLeft);
    if (info.note >= 0)
        g.drawText (juce::MidiMessage::getMidiNoteName (info.note, true, true, 4), top, juce::Justification::centredRight);

    if (info.empty)
    {
        g.drawFittedText ("empty\ndrop a look here", inner.toNearestInt(), juce::Justification::centred, 2);
        return;
    }

    auto bottom = inner.removeFromBottom (14.0f);
    g.setFont (fonts::mono (12.0f));
    g.setColour (dimCol);
    // the tags on the right; the light count in what's left of the line ("6 lights" never runs into "B")
    const float tagsWidth = info.tags.isEmpty() ? 0.0f : juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), info.tags) + 5.0f;
    g.drawText (info.tags, bottom, juce::Justification::centredRight);
    auto lights = info.lights;
    if (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), lights) > bottom.getWidth() - tagsWidth)
        lights = lights.upToFirstOccurrenceOf (" ", false, false);   // ("6 lights" as "6" on a narrow pad)
    g.drawText (lights, bottom.withTrimmedRight (tagsWidth), juce::Justification::centredLeft, true);

    // as big as fits: one or two lines across the pad
    float size = juce::jlimit (14.0f, 26.0f, inner.getHeight() * 0.42f);
    juce::StringArray words; words.addTokens (info.title, " ", "");
    auto widest = [&words] (float sz) { float w = 0; for (auto& wd : words) w = juce::jmax (w, juce::GlyphArrangement::getStringWidth (fonts::display (sz), wd)); return w; };
    while (size > 12.0f && widest (size) > inner.getWidth()) size -= 1.0f;
    g.setFont (fonts::display (size));
    g.setColour (textCol);
    g.drawFittedText (info.title, inner.toNearestInt(), juce::Justification::centred, 2, 0.9f);
}

juce::String FlashPad::getTooltip()
{
    return processor.readShow ([this] (const Show& s) -> juce::String
    {
        auto& fl = s.flashes[(size_t) index];
        if (fl.isEmpty()) return "Flash pad " + juce::String (index + 1) + ": empty. Drag a look from the Library onto it.";
        juce::StringArray parts;
        parts.add ("Flash pad " + juce::String (index + 1));
        if (s.midiIn.flashFirstNote >= 0) parts.add ("MIDI note " + juce::MidiMessage::getMidiNoteName (s.midiIn.flashFirstNote + index, true, true, 4));
        parts.add (fl.latch ? "L = latch: press on, press off" : "hold to flash");
        if (fl.bump) parts.add ("B = bump: only the brightness, the colours of the look that's on stay");
        if (fl.part == FlashPart::Position) parts.add ("P = only where moving heads point (layers under colour and gobo pads)");
        if (fl.part == FlashPart::Look) parts.add ("C = colour, brightness and gobo, not where they point");
        if (fl.part == FlashPart::Beam) parts.add ("G = only gobo and prism");
        auto beats = [] (float b) { return juce::String (b) + (b == 1.0f ? " beat" : " beats"); };
        if (fl.attackBeats > 0.0f && fl.releaseBeats > 0.0f)
            parts.add ("F = fades in over " + beats (fl.attackBeats) + " and out over " + beats (fl.releaseBeats) + " after you let go");
        else if (fl.attackBeats > 0.0f)
            parts.add ("F = fades in over " + beats (fl.attackBeats));
        else if (fl.releaseBeats > 0.0f)
            parts.add ("F = fades out over " + beats (fl.releaseBeats) + " after you let go");
        if (fl.toDownbeat) parts.add ("D = on the Timeline a hit lasts until the next downbeat (the 1 of the next bar)");
        return parts.joinIntoString (". ") + ".";
    });
}

void FlashPad::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { showMenu(); return; }
    const bool empty = processor.readShow ([this] (const Show& s) { return s.flashes[(size_t) index].isEmpty(); });
    if (empty) return;
    held = true;
    processor.flashPressed (index);
    repaint();
}

void FlashPad::mouseUp (const juce::MouseEvent&)
{
    if (! held) return;
    held = false;
    processor.flashReleased (index);
    repaint();
}

bool FlashPad::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("preset:");
}

void FlashPad::itemDropped (const SourceDetails& d)
{
    dropHover = false;
    const int preset = juce::jlimit (0, kAllPresets - 1, d.description.toString().fromFirstOccurrenceOf (":", false, false).getIntValue());
    const auto sel = state.selection;
    processor.editShow ([&] (Show& s)
    {
        auto& fl = s.flashes[(size_t) index];
        fl.preset = preset;
        if (fl.fixtures.empty())
        {
            // a new flash takes the selected lights, or all of them
            fl.fixtures = sel;
            if (fl.fixtures.empty())
                for (int i = 0; i < (int) s.fixtures.size(); ++i) fl.fixtures.push_back (i);
        }
    });
    repaint();
}

void FlashPad::showMenu()
{
    const auto [empty, latch, bump, release, numSelected, part, downbeat, attack] = processor.readShow ([this] (const Show& s)
    {
        auto& fl = s.flashes[(size_t) index];
        return std::tuple (fl.isEmpty(), fl.latch, fl.bump, fl.releaseBeats, (int) state.selection.size(), fl.part, fl.toDownbeat, fl.attackBeats);
    });

    juce::PopupMenu m;
    m.addSectionHeader ("Flash F" + juce::String (index + 1));
    m.addItem (1, "Use the selected lights (" + juce::String (numSelected) + ")", ! empty && numSelected > 0);
    m.addItem (2, "Use all lights", ! empty);
    m.addItem (3, "Select its lights in the stage view", ! empty);
    m.addSeparator();
    m.addItem (4, "Latch (press on, press off)", ! empty, latch);
    m.addItem (7, "Bump: dimmers only, keep the colours of the look that's on", ! empty, bump);
    juce::PopupMenu fade;
    static const float fades[] = { 0.0f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f };
    for (int i = 0; i < 7; ++i)
        fade.addItem (100 + i, fades[i] <= 0.0f ? juce::String ("Off (cut)") : juce::String (fades[i]) + (fades[i] == 1.0f ? " beat" : " beats"),
                      true, std::abs (release - fades[i]) < 0.001f);
    juce::PopupMenu fadeIn;
    for (int i = 0; i < 7; ++i)
        fadeIn.addItem (120 + i, fades[i] <= 0.0f ? juce::String ("Off (cut in)") : juce::String (fades[i]) + (fades[i] == 1.0f ? " beat" : " beats"),
                        true, std::abs (attack - fades[i]) < 0.001f);
    m.addSubMenu ("Fade in when pressed", fadeIn, ! empty);
    m.addSubMenu ("Fade out after release", fade, ! empty);
    m.addItem (8, "Until the next downbeat (a hit on the Timeline lasts to the 1 of the next bar)", ! empty, downbeat);
    juce::PopupMenu takes;
    takes.addItem (200, "Everything", true, part == FlashPart::All);
    takes.addItem (201, "Only where moving heads point (pan/tilt)", true, part == FlashPart::Position);
    takes.addItem (202, "Colour, brightness and gobo, not where they point", true, part == FlashPart::Look);
    takes.addItem (203, "Only gobo and prism", true, part == FlashPart::Beam);
    m.addSubMenu ("Takes from its lights", takes, ! empty);
    m.addItem (5, "Rename...", ! empty);
    m.addSeparator();
    m.addItem (6, "Clear", ! empty);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int r)
    {
        const auto sel = state.selection;
        switch (r)
        {
            case 1: processor.editShow ([&] (Show& s) { s.flashes[(size_t) index].fixtures = sel; }); break;
            case 2: processor.editShow ([&] (Show& s)
                    {
                        auto& fx = s.flashes[(size_t) index].fixtures;
                        fx.clear();
                        for (int i = 0; i < (int) s.fixtures.size(); ++i) fx.push_back (i);
                    }); break;
            case 3: state.setSelection (processor.readShow ([this] (const Show& s) { return s.flashes[(size_t) index].fixtures; })); break;
            case 4: processor.getEngine().setFlash (index, false);
                    processor.editShow ([&] (Show& s) { auto& fl = s.flashes[(size_t) index]; fl.latch = ! fl.latch; }); break;
            case 100: case 101: case 102: case 103: case 104: case 105: case 106:
            {
                static const float fades[] = { 0.0f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f };
                const float f = fades[r - 100];
                processor.editShow ([&] (Show& s) { s.flashes[(size_t) index].releaseBeats = f; });
                break;
            }
            case 120: case 121: case 122: case 123: case 124: case 125: case 126:
            {
                static const float fades[] = { 0.0f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f };
                const float f = fades[r - 120];
                processor.editShow ([&] (Show& s) { s.flashes[(size_t) index].attackBeats = f; });
                break;
            }
            case 200: case 201: case 202: case 203:
            {
                static const FlashPart kinds[] = { FlashPart::All, FlashPart::Position, FlashPart::Look, FlashPart::Beam };
                const auto k = kinds[r - 200];
                processor.editShow ([&] (Show& s) { s.flashes[(size_t) index].part = k; });
                break;
            }
            case 7: processor.editShow ([&] (Show& s) { auto& fl = s.flashes[(size_t) index]; fl.bump = ! fl.bump; }); break;
            case 8: processor.editShow ([&] (Show& s) { auto& fl = s.flashes[(size_t) index]; fl.toDownbeat = ! fl.toDownbeat; }); break;
            case 5: rename(); break;
            case 6: processor.getEngine().setFlash (index, false);
                    processor.editShow ([&] (Show& s) { s.flashes[(size_t) index] = Flash {}; }); break;
            default: break;
        }
        repaint();
    });
}

void FlashPad::rename()
{
    auto current = processor.readShow ([this] (const Show& s) { return s.flashes[(size_t) index].name; });
    auto* w = new juce::AlertWindow ("Rename flash F" + juce::String (index + 1), "Leave empty to show the look's name.", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", current);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int result)
    {
        if (result == 1)
        {
            auto name = w->getTextEditorContents ("name").trim();
            processor.editShow ([&] (Show& s) { s.flashes[(size_t) index].name = name; });
            repaint();
        }
    }), true);
}

//==============================================================================
FlashBar::FlashBar (HedronProcessor& p, UiState& s) : processor (p)
{
    styleHeading (title, "Flash");
    addAndMakeVisible (title);
    hint.setText ("Hold a pad to flash. Drag a look from the Library onto a pad. Right-click: lights, latch, bump, fade, rename.",
                  juce::dontSendNotification);
    hint.setFont (fonts::mono (12.0f));
    hint.setColour (juce::Label::textColourId, colours::dim);
    addAndMakeVisible (hint);

    for (int i = 0; i < kNumFlashes; ++i)
        addChildComponent (pads.add (new FlashPad (p, s, i)));

    for (int pg = 0; pg < kPages; ++pg)
    {
        const int first = pg * kPerPage + 1, last = juce::jmin (kNumFlashes, first + kPerPage - 1);
        auto* b = pageButtons.add (new juce::TextButton (juce::String (first) + "-" + juce::String (last)));
        b->setTooltip ("Flash pads " + juce::String (first) + " to " + juce::String (last) + ". Lights up while one of them is on.");
        b->onClick = [this, pg] { showPage (pg); };
        addAndMakeVisible (b);
    }
    showPage (0);
}

void FlashBar::showPage (int pg)
{
    page = juce::jlimit (0, kPages - 1, pg);
    for (int i = 0; i < pads.size(); ++i)
        pads[i]->setVisible (i / kPerPage == page);
    for (int b = 0; b < pageButtons.size(); ++b)
        pageButtons[b]->setToggleState (b == page, juce::dontSendNotification);
    resized();
}

void FlashBar::paint (juce::Graphics& g)
{
    paintPanel (g, getLocalBounds());
    // pages with a pad that's on get a hot dot, so a flash from MIDI on another page is never invisible
    for (int b = 0; b < pageButtons.size(); ++b)
        if (pageLit[(size_t) b] && b != page)
        {
            auto r = pageButtons[b]->getBounds().toFloat();
            g.setColour (colours::hot);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ r.getRight() - 6.0f, r.getY() + 6.0f }));
        }
}

void FlashBar::resized()
{
    auto r = getLocalBounds().reduced (8, 6);
    auto top = r.removeFromTop (24);
    title.setBounds (top.removeFromLeft (90));
    for (int b = pageButtons.size(); --b >= 0;)
    {
        pageButtons[b]->setBounds (top.removeFromRight (56).reduced (2, 0));
    }
    top.removeFromRight (6);
    hint.setBounds (top);
    r.removeFromTop (4);

    const int w = r.getWidth() / kPerPage;
    for (int i = 0; i < pads.size(); ++i)
        if (i / kPerPage == page)
            pads[i]->setBounds (r.getX() + (i % kPerPage) * w, r.getY(), w, r.getHeight());
}

void FlashBar::refresh()
{
    bool changed = false;
    for (int b = 0; b < kPages; ++b)
    {
        bool lit = false;
        for (int i = b * kPerPage; i < juce::jmin (kNumFlashes, (b + 1) * kPerPage); ++i)
            lit = lit || processor.isFlashShown (i);
        changed = changed || lit != pageLit[(size_t) b];
        pageLit[(size_t) b] = lit;
    }
    if (changed) repaint();
    for (int i = page * kPerPage; i < juce::jmin (kNumFlashes, (page + 1) * kPerPage); ++i)
        pads[i]->repaint();
}

} // namespace sl::ui
