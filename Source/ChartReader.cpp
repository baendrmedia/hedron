#include "ChartReader.h"
#include "PatchPage.h"
#include "FilePick.h"

namespace sl::ui
{

//==============================================================================
/** The photo, fitted into the panel, with the channel numbers Hedron read framed (orange: a guess). A click zooms
    in there; drag to look around, click again to see it whole. */
class ChartReader::PictureView : public juce::Component
{
public:
    struct Mark { juce::Rectangle<float> box; bool sure; };

    void setPicture (const juce::Image& img, float scale) { image = img; pictureScale = scale; zoom = 1.0f; repaint(); }
    void setMarks (std::vector<Mark> m) { marks = std::move (m); repaint(); }
    void setHighlight (int i) { if (i != highlight) { highlight = i; repaint(); } }
    void setMessage (const juce::String& m) { message = m; repaint(); }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour (colours::bg.withAlpha (0.6f));
        g.fillRoundedRectangle (area, isGlass() ? 12.0f : 0.0f);
        if (! image.isValid())
        {
            g.setColour (colours::dim);
            g.setFont (fonts::mono (14.0f));
            g.drawFittedText (message, getLocalBounds().reduced (20), juce::Justification::centred, 4);
            return;
        }
        const auto t = transform();
        g.saveState();
        g.reduceClipRegion (getLocalBounds());
        g.setOpacity (1.0f);
        g.drawImageTransformed (image, t);
        for (int i = 0; i < (int) marks.size(); ++i)
        {
            if (marks[(size_t) i].box.isEmpty()) continue;
            const auto r = (marks[(size_t) i].box * pictureScale).transformedBy (t).expanded (3.0f);
            // (on the paper: Glass's accent is white, its ink dark)
            const auto c = marks[(size_t) i].sure ? (isGlass() ? colours::ink : colours::accent) : adviceColour();
            g.setColour (c.withAlpha (i == highlight ? 0.35f : 0.12f));
            g.fillRect (r);
            g.setColour (c);
            g.drawRect (r, i == highlight ? 2.5f : 1.5f);
        }
        g.restoreState();
        g.setColour (colours::dim);
        g.setFont (fonts::mono (12.0f));
        g.drawText (zoom > 1.0f ? "Drag to look around, click to see it whole" : "Click to zoom in",
                    getLocalBounds().removeFromBottom (18).reduced (6, 0), juce::Justification::centredRight);
    }

    void mouseDown (const juce::MouseEvent& e) override { dragged = false; downAt = e.position; downCentre = centre; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (zoom <= 1.0f || e.position.getDistanceFrom (downAt) < 4.0f) return;
        dragged = true;
        centre = downCentre - (e.position - downAt) / (fitScale() * zoom);
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! image.isValid() || dragged) return;
        if (zoom > 1.0f) zoom = 1.0f;
        else
        {
            centre = e.position.transformedBy (transform().inverted());
            zoom = 3.0f;
        }
        repaint();
    }

private:
    float fitScale() const
    {
        if (! image.isValid()) return 1.0f;
        return juce::jmin ((float) getWidth() / (float) image.getWidth(), (float) (getHeight() - 18) / (float) image.getHeight());
    }
    juce::AffineTransform transform() const
    {
        const float s = fitScale() * zoom;
        if (zoom <= 1.0f)
            return juce::AffineTransform::scale (s).translated (((float) getWidth() - (float) image.getWidth() * s) * 0.5f,
                                                                 ((float) getHeight() - 18.0f - (float) image.getHeight() * s) * 0.5f);
        return juce::AffineTransform::translation (-centre.x, -centre.y).scaled (s).translated ((float) getWidth() * 0.5f, (float) getHeight() * 0.5f);
    }

    juce::Image image;
    float pictureScale = 1.0f, zoom = 1.0f;
    juce::Point<float> centre, downAt, downCentre;
    bool dragged = false;
    std::vector<Mark> marks;
    int highlight = -1;
    juce::String message;
};

//==============================================================================
/** One channel: its number, the words Hedron read (and its values' ranges), what Hedron makes of it, a warning when
    that is a guess. */
class ChartReader::ChannelRow : public juce::Component
{
public:
    ChannelRow (int index, const chart::Channel& ch, ChannelKind kind, std::function<void (int, ChannelKind)> changed, std::function<void (int)> hover)
        : i (index), onHover (std::move (hover))
    {
        number.setText ("Ch " + juce::String (index + 1), juce::dontSendNotification);
        number.setFont (fonts::mono (15.0f));
        number.setColour (juce::Label::textColourId, colours::dim);
        words.setText (ch.words.isEmpty() ? juce::String ("(no words read)") : "\"" + ch.words + "\"", juce::dontSendNotification);
        words.setFont (fonts::mono (14.0f));
        words.setColour (juce::Label::textColourId, ch.words.isEmpty() ? colours::dim : colours::text);
        words.setMinimumHorizontalScale (0.7f);
        words.setTooltip ("What the chart says for channel " + juce::String (ch.number) + (ch.note.isNotEmpty() ? ". " + ch.note : juce::String()));
        juce::StringArray rs;
        for (const auto& r : ch.ranges)
            rs.add (juce::String (r.from) + "-" + juce::String (r.to) + (r.text.isNotEmpty() ? " " + r.text.toLowerCase() : juce::String()));
        if (! ch.wheel.empty()) rs.insert (0, "colour slots read: " + juce::String ((int) ch.wheel.size()));
        ranges.setText (rs.size() > 1 || ! ch.wheel.empty() ? rs.joinIntoString ("; ") : juce::String(), juce::dontSendNotification);
        ranges.setFont (fonts::mono (12.0f));
        ranges.setColour (juce::Label::textColourId, colours::dim);
        ranges.setMinimumHorizontalScale (0.6f);
        ranges.setTooltip (rs.joinIntoString ("\n"));
        for (int k = 0; k < (int) ChannelKind::NumKinds; ++k) kindBox.addItem (kindDescription ((ChannelKind) k), k + 1);
        kindBox.setSelectedId ((int) kind + 1, juce::dontSendNotification);
        kindBox.setTitle ("Channel " + juce::String (index + 1));
        kindBox.setTooltip ("What channel " + juce::String (index + 1) + " does in Hedron. Change it if Hedron got it wrong.");
        kindBox.onChange = [this, changed] { if (changed) changed (i, (ChannelKind) (kindBox.getSelectedId() - 1)); };
        unsure.setText ("Hedron wasn't sure", juce::dontSendNotification);
        unsure.setFont (fonts::mono (12.0f));
        unsure.setColour (juce::Label::textColourId, adviceColour());
        unsure.setJustificationType (juce::Justification::centredRight);
        unsure.setTooltip (ch.note.isNotEmpty() ? ch.note : juce::String ("Check this row against the chart."));
        sure = ch.sure;
        for (juce::Component* c : { (juce::Component*) &number, (juce::Component*) &words, (juce::Component*) &ranges, (juce::Component*) &kindBox })
            addAndMakeVisible (c);
        addChildComponent (unsure);
        unsure.setVisible (! sure);
        if (! sure) words.setColour (juce::Label::textColourId, adviceColour());
        addMouseListener (this, true);
    }

    void paint (juce::Graphics& g) override
    {
        if (i % 2 == 0)
        {
            g.setColour (colours::panelHi.withAlpha (0.5f));
            g.fillRect (getLocalBounds());
        }
        if (! sure)
        {
            g.setColour (adviceColour());
            g.fillRect (0, 2, 3, getHeight() - 4);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6, 3);
        number.setBounds (r.removeFromLeft (54));
        auto right = r.removeFromRight (juce::jmin (270, r.getWidth() / 2));
        kindBox.setBounds (right.removeFromTop (26));
        unsure.setBounds (right);
        r.removeFromRight (8);
        words.setBounds (r.removeFromTop (24));
        ranges.setBounds (r);
    }

    void mouseEnter (const juce::MouseEvent&) override { if (onHover) onHover (i); }
    void mouseExit (const juce::MouseEvent&) override { if (onHover) onHover (-1); }

    static constexpr int height = 48;

private:
    int i;
    bool sure;
    std::function<void (int)> onHover;
    juce::Label number, words, ranges, unsure;
    juce::ComboBox kindBox;
};

//==============================================================================
bool ChartReader::takes (const juce::File& f)
{
    for (const auto& w : juce::StringArray::fromTokens (chartFileWildcard(), ";", ""))
        if (f.hasFileExtension (w.fromFirstOccurrenceOf ("*.", false, false))) return true;
    return false;
}

ChartReader::ChartReader (const juce::File& f)
{
    picture = std::make_unique<PictureView>();
    styleHeading (pictureTitle, "The photo");
    styleHeading (title, "What Hedron read");
    fileLabel.setFont (fonts::mono (12.0f));
    fileLabel.setColour (juce::Label::textColourId, colours::dim);
    fileLabel.setMinimumHorizontalScale (0.6f);
    status.setFont (fonts::mono (13.0f));
    status.setJustificationType (juce::Justification::topLeft);
    styleSectionLabel (nameLbl, "Type name");
    styleSectionLabel (modeLbl, "Mode");
    styleSectionLabel (shapeLbl, "Looks like");
    styleSectionLabel (pageLbl, "Page");
    styleSectionLabel (columnsLbl, "Channel / what the chart says / what it is in Hedron");

    name.setTitle ("Type name");
    name.onTextChange = [this] { nameEdited = true; };
    modeBox.setTitle ("Mode");
    modeBox.setTooltip ("The chart has several channel modes: pick the one the light is set to (in its menu).");
    modeBox.onChange = [this] { showMode (modeBox.getSelectedItemIndex()); };
    shapeBox.addItemList (allShapeNames(), 1);
    shapeBox.setTitle ("Looks like");
    shapeBox.setTooltip ("How the light is drawn in the stage view.");
    shapeBox.onChange = [this] { shapeEdited = true; };
    pageBox.setTitle ("Page");
    pageBox.setTooltip ("The PDF's page with the DMX chart. Hedron picked the one with the most channels.");
    pageBox.onChange = [this] { showPage (pageBox.getSelectedItemIndex()); };
    rowsView.setViewedComponent (&rowsHolder, false);
    rowsView.setScrollBarsShown (true, false);

    addButton.setTooltip ("Adds the fixture type as you see it here. It's then in the type list, ready to patch.");
    addButton.onClick = [this] { addType(); };
    cancelButton.onClick = [this] { close(); };
    anotherButton.setTooltip ("Read another photo of the chart (straighter, closer, another page).");
    anotherButton.onClick = [this] { anotherPhoto(); };

    for (juce::Component* c : { (juce::Component*) &pictureTitle, (juce::Component*) picture.get(), (juce::Component*) &fileLabel,
                                (juce::Component*) &title, (juce::Component*) &status, (juce::Component*) &nameLbl, (juce::Component*) &name,
                                (juce::Component*) &modeLbl, (juce::Component*) &modeBox, (juce::Component*) &shapeLbl, (juce::Component*) &shapeBox,
                                (juce::Component*) &columnsLbl, (juce::Component*) &rowsView, (juce::Component*) &addButton,
                                (juce::Component*) &cancelButton, (juce::Component*) &anotherButton })
        addAndMakeVisible (c);
    addChildComponent (pageLbl);
    addChildComponent (pageBox);
    setWantsKeyboardFocus (true);
    setSize (1040, 680);
    read (f);
}

ChartReader::~ChartReader() { *alive = false; }

void ChartReader::setStatus (const juce::String& text, juce::Colour c)
{
    status.setText (text, juce::dontSendNotification);
    status.setColour (juce::Label::textColourId, c);
}

void ChartReader::read (const juce::File& f)
{
    file = f;
    reading = true;
    pages.clear();
    readings.clear();
    chosen.clear();
    rows.clear();
    page = 0;
    mode = -1;
    nameEdited = shapeEdited = false;
    fileLabel.setText (f.getFileName(), juce::dontSendNotification);
    picture->setPicture ({}, 1.0f);
    picture->setMarks ({});
    picture->setMessage ("Reading the chart...");
    setStatus ("Reading the chart... (the first time can take a few seconds)", colours::dim);
    modeBox.clear (juce::dontSendNotification);
    pageLbl.setVisible (false);
    pageBox.setVisible (false);
    for (juce::Component* c : { (juce::Component*) &name, (juce::Component*) &modeBox, (juce::Component*) &shapeBox, (juce::Component*) &addButton, (juce::Component*) &anotherButton })
        c->setEnabled (false);
    name.setText ({}, false);
    resized();

    juce::Component::SafePointer<ChartReader> me (this);
    auto stillHere = alive;
    // the reading away from the message thread; whatever goes wrong comes back as a message on the sheet
    const bool started = juce::Thread::launch ([self = std::move (me), stillHere, f]() mutable
    {
        juce::String error;
        std::vector<OcrPage> found;
        std::vector<chart::Reading> parsed;
        try
        {
            found = readChart (f, error, 30, [stillHere] { return ! *stillHere; });
            for (const auto& p : found) parsed.push_back (chart::read (p.lines));
        }
        catch (const std::exception& e) { found.clear(); parsed.clear(); error = "Hedron couldn't read the picture: " + juce::String (e.what()); }
        catch (...) { found.clear(); parsed.clear(); error = "Hedron couldn't read the picture."; }
        juce::MessageManager::callAsync ([safe = std::move (self), stillHere, gotPages = std::move (found), gotReadings = std::move (parsed), error]() mutable
        {
            if (! *stillHere || safe == nullptr) return;
            auto& r = *safe;
            r.reading = false;
            r.anotherButton.setEnabled (true);
            r.pages = std::move (gotPages);
            r.readings = std::move (gotReadings);
            if (error.isNotEmpty() || r.pages.empty())
            {
                r.picture->setMessage ("Couldn't read the picture.");
                r.setStatus (error.isNotEmpty() ? error : juce::String ("Couldn't read the picture."), colours::bad);
                return;
            }
            // a PDF: the page with the biggest chart
            int best = 0;
            auto size = [&r] (int i)
            {
                const auto& rd = r.readings[(size_t) i];
                return rd.bestMode < 0 ? 0 : (int) rd.modes[(size_t) rd.bestMode].channels.size() * 10 + (int) rd.modes.size();
            };
            for (int i = 1; i < (int) r.readings.size(); ++i) if (size (i) > size (best)) best = i;
            r.pageBox.clear (juce::dontSendNotification);
            for (int i = 0; i < (int) r.pages.size(); ++i)
                r.pageBox.addItem ("Page " + juce::String (i + 1) + (r.readings[(size_t) i].modes.empty() ? juce::String() : "  (a chart)"), i + 1);
            r.pageLbl.setVisible (r.pages.size() > 1);
            r.pageBox.setVisible (r.pages.size() > 1);
            r.pageBox.setSelectedItemIndex (best, juce::dontSendNotification);
            r.showPage (best);
            r.resized();
        });
    });
    if (! started)
    {
        reading = false;
        anotherButton.setEnabled (true);
        picture->setMessage ("Couldn't read the picture.");
        setStatus ("Hedron couldn't start reading the picture. Try again.", colours::bad);
    }
}

void ChartReader::showPage (int p)
{
    if (! juce::isPositiveAndBelow (p, (int) pages.size())) return;
    page = p;
    const auto& rd = readings[(size_t) p];
    picture->setPicture (pages[(size_t) p].picture, pages[(size_t) p].pictureScale);
    picture->setMessage ("Couldn't show the picture (Hedron still read it).");
    modeBox.clear (juce::dontSendNotification);
    for (const auto& m : rd.modes) modeBox.addItem (m.title(), modeBox.getNumItems() + 1);
    const bool any = ! rd.modes.empty();
    for (juce::Component* c : { (juce::Component*) &name, (juce::Component*) &modeBox, (juce::Component*) &shapeBox, (juce::Component*) &addButton })
        c->setEnabled (any);
    if (! any)
    {
        rows.clear();
        mode = -1;
        picture->setMarks ({});
        name.setText ({}, false);
        setStatus (rd.problem, adviceColour());
        return;
    }
    modeBox.setSelectedItemIndex (rd.bestMode, juce::dontSendNotification);
    showMode (rd.bestMode);
}

juce::String ChartReader::defaultName() const
{
    const auto& rd = readings[(size_t) page];
    const int n = juce::isPositiveAndBelow (mode, (int) rd.modes.size()) ? (int) rd.modes[(size_t) mode].channels.size() : 0;
    return (rd.name.isNotEmpty() ? rd.name : juce::String ("Light from a photo")) + " (" + juce::String (n) + "ch)";
}

void ChartReader::showMode (int m)
{
    const auto& rd = readings[(size_t) page];
    if (! juce::isPositiveAndBelow (m, (int) rd.modes.size())) return;
    mode = m;
    const auto& md = rd.modes[(size_t) m];
    auto& kinds = chosen[{ page, m }];
    if (kinds.size() != md.channels.size()) { kinds.clear(); for (const auto& c : md.channels) kinds.push_back (c.kind); }

    if (! nameEdited) { name.setText (defaultName(), false); nameEdited = false; }
    if (! shapeEdited) shapeBox.setSelectedItemIndex ((int) chart::shapeFor (kinds, rd.name), juce::dontSendNotification);

    rows.clear();
    std::vector<PictureView::Mark> marks;
    int unsure = 0;
    for (int i = 0; i < (int) md.channels.size(); ++i)
    {
        const auto& ch = md.channels[(size_t) i];
        auto* row = rows.add (new ChannelRow (i, ch, kinds[(size_t) i],
            [this] (int index, ChannelKind k)
            {
                auto& ks = chosen[{ page, mode }];
                if (juce::isPositiveAndBelow (index, (int) ks.size())) ks[(size_t) index] = k;
            },
            [this] (int index) { picture->setHighlight (index); }));
        rowsHolder.addAndMakeVisible (row);
        marks.push_back ({ ch.numberBox, ch.sure });
        if (! ch.sure) ++unsure;
    }
    picture->setMarks (marks);

    juce::String text;
    if (! rd.numbered) text << "No channel numbers were found: the rows are in the order they stand on the chart. ";
    if (md.note.isNotEmpty()) text << md.note << " ";
    text << "Check each row against the chart" << (rd.modes.size() > 1 ? " (in the mode your light is set to)" : "")
         << (unsure > 0 ? ": the orange rows are guesses." : ".")
         << " Fix what a channel is where Hedron got it wrong, then Add the type.";
    setStatus (text, unsure > 0 || md.note.isNotEmpty() || ! rd.numbered ? adviceColour() : colours::dim);
    resized();
}

FixtureType ChartReader::currentType() const
{
    const auto& rd = readings[(size_t) page];
    const auto it = chosen.find ({ page, mode });
    return chart::toFixtureType (rd, mode, name.getText().trim().isEmpty() ? defaultName() : name.getText().trim(),
                                 it != chosen.end() ? it->second : std::vector<ChannelKind>(),
                                 (FixtureShape) juce::jmax (0, shapeBox.getSelectedItemIndex()));
}

void ChartReader::addType()
{
    if (reading || ! juce::isPositiveAndBelow (page, (int) readings.size()) || mode < 0) return;
    const auto t = currentType();
    if (t.channels.empty()) return;
    auto done = onAdd;
    close();
    if (done) done (t);
}

void ChartReader::anotherPhoto()
{
    juce::Component::SafePointer<ChartReader> safe (this);
    pickFiles (chooser, "Pick a photo of the DMX chart", file.getParentDirectory(), chartFileWildcard(),
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               [safe] (const juce::Array<juce::File>& files)
               {
                   if (safe != nullptr && ! files.isEmpty()) safe->read (files.getFirst());
               });
}

void ChartReader::close()
{
    if (onClose) onClose();
}

bool ChartReader::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey) { close(); return true; }
    return false;
}

void ChartReader::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);
    auto r = getLocalBounds().reduced (10);
    paintPanel (g, r.removeFromLeft ((r.getWidth() * 9) / 20 - 5));
    r.removeFromLeft (10);
    paintPanel (g, r);
}

void ChartReader::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto left = r.removeFromLeft ((r.getWidth() * 9) / 20 - 5).reduced (12);
    r.removeFromLeft (10);
    auto right = r.reduced (12);

    pictureTitle.setBounds (left.removeFromTop (26));
    {
        auto bottom = left.removeFromBottom (30);
        anotherButton.setBounds (bottom.removeFromRight (140).reduced (0, 2));
        fileLabel.setBounds (bottom);
    }
    left.removeFromBottom (6);
    picture->setBounds (left);

    title.setBounds (right.removeFromTop (26));
    status.setBounds (right.removeFromTop (54));
    auto line = [&right] (juce::Label& l, juce::Component& c)
    {
        auto a = right.removeFromTop (30);
        l.setBounds (a.removeFromLeft (110));
        c.setBounds (a.reduced (0, 2));
    };
    if (pageBox.isVisible()) line (pageLbl, pageBox);
    line (nameLbl, name);
    line (modeLbl, modeBox);
    line (shapeLbl, shapeBox);
    right.removeFromTop (6);
    columnsLbl.setBounds (right.removeFromTop (20));
    auto buttons = right.removeFromBottom (36);
    addButton.setBounds (buttons.removeFromRight (150).reduced (2));
    buttons.removeFromRight (6);
    cancelButton.setBounds (buttons.removeFromRight (100).reduced (2));
    right.removeFromBottom (6);
    rowsView.setBounds (right);
    const int w = rowsView.getWidth() - rowsView.getScrollBarThickness() - 2;
    rowsHolder.setSize (w, rows.size() * ChannelRow::height);
    for (int i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, i * ChannelRow::height, w, ChannelRow::height);
}

} // namespace sl::ui
