#include "TubeStageView.h"

namespace sl::tube
{

/** Takes the place of the component's painting: it only notes that there is something new to paint. */
struct LiveStage::Catcher : juce::CachedComponentImage
{
    explicit Catcher (LiveStage& s) : owner (s) {}
    void paint (juce::Graphics&) override {}
    bool invalidateAll() override { owner.dirty = true; return false; }
    bool invalidate (const juce::Rectangle<int>&) override { owner.dirty = true; return false; }
    void releaseResources() override {}
    LiveStage& owner;
};

LiveStage::LiveStage (HedronProcessor& p) : processor (p), view (p, state)
{
    addAndMakeVisible (view);
    setCachedComponentImage (new Catcher (*this));
    setInterceptsMouseClicks (false, false);   // (the tube passes it the mouse: TubeView)
    view.getProperties().set ("throughTube", true);   // (the scripts' mouse steps: AppScript)
    processor.addChangeListener (this);
    view.onMenu = [this] (std::vector<MenuItem> items, juce::Point<float> at)
    {
        if (openMenu) openMenu (std::move (items), getPosition().toFloat() + at);
    };
    view.onReplaceModel = [this] (const std::vector<int>& lights) { if (replaceModel) replaceModel (lights); };
}

LiveStage::~LiveStage() { processor.removeChangeListener (this); setCachedComponentImage (nullptr); }

void LiveStage::resized() { view.setBounds (getLocalBounds()); dirty = true; }

void LiveStage::away()
{
    if (isVisible()) setVisible (false);
    if (closeUpAsked) { closeUpAsked = false; view.closeUp (false); }
}

void LiveStage::place (const Ask& ask, float k)
{
    const auto r = (juce::Rectangle<float> ((float) ask.x, (float) ask.y, (float) ask.w, (float) ask.h) * k).toNearestInt();
    if (r != getBounds()) setBounds (r);
    if (! isVisible()) { setVisible (true); dirty = true; framedAt = 0.0; }
    if (! ask.picks) { if (closeUpAsked) { closeUpAsked = false; view.closeUp (false); } return; }
    // a pick on the page goes to the stage, one on the stage to the page
    auto sorted = ask.picked;
    std::sort (sorted.begin(), sorted.end());
    if (sorted != agreed) { state.setSelection (sorted); agreed = sorted; dirty = true; if (closeUpAsked && ask.closeUp) { view.closeUp (false); view.closeUp (true); } }
    else if (state.selection != agreed) { agreed = state.selection; if (ask.pick) ask.pick (agreed); }
    if (ask.closeUp != closeUpAsked) { closeUpAsked = ask.closeUp; view.closeUp (ask.closeUp); dirty = true; }
}

bool LiveStage::draw (Ui& u, const Ask& ask, float k, float sharp)
{
    if (! ask.on || ask.w < 8 || ask.h < 8) { away(); return false; }
    place (ask, k);
    const bool fresh = render (juce::jmax (1, juce::roundToInt ((float) ask.w * sharp)), juce::jmax (1, juce::roundToInt ((float) ask.h * sharp)));
    if (fresh || shown == nullptr) shown = std::make_shared<const juce::Image> (image);
    u.s.fill (ask.x, ask.y, ask.w, ask.h, rgb (0, 0, 0));
    u.s.image (ask.x, ask.y, ask.w, ask.h, shown);
    auto& r = u.region ("livestage", ask.x, ask.y, ask.w, ask.h);
    r.anyButton = true;
    view.drawOver (u, ask.x, ask.y, k);
    return fresh;
}

bool LiveStage::render (int w, int h)
{
    if (getWidth() < 8 || getHeight() < 8) return false;
    const double now = juce::Time::getMillisecondCounterHiRes();
    // the lights: every frame while they move (a fast strobe needs every one), thirty a second while the mouse is on
    // it or the 3D band waits by itself, a few times a second while a light flashes or turns by itself; while nothing
    // moves only when something changed (the view's own repaints and the show's changes make it dirty), and once a
    // second all the same
    DmxFrame f {};
    processor.getPreviewFrame (f);
    const bool changed = std::memcmp (&f, &frame, sizeof (f)) != 0;
    if (changed)
    {
        changedAt = now;
        changes.erase (std::remove_if (changes.begin(), changes.end(), [now] (double t) { return now - t > 1000.0; }), changes.end());
        changes.push_back (now);
    }
    const bool moving = changed || processor.isHostPlaying(), bySelf = ! moving && view.wantsFrames();
    // (Lighter drawing: the lights' and the band's pictures fifteen times a second, every other frame)
    bool due = now - framedAt >= (moving ? (lighter ? 48.0 : 0.0) : bySelf ? (lighter ? 66.0 : 32.0) : 150.0);
    if (due && ! moving && ! bySelf && now - framedAt < 1000.0 && ! view.changesByItself (f)) due = false;
    if (due)
    {
        framedAt = now;
        frame = f;
        view.setFrame (frame);   // (repaints: dirty)
        dirty = true;
    }
    if (image.getWidth() != w || image.getHeight() != h) dirty = true;
    if (! dirty) return false;
    dirty = false;
    // developer aid: HEDRON_SOFTWARE_STAGE=1 paints it with JUCE's own software painter, as Linux always does (to measure)
    static const bool software = juce::SystemStats::getEnvironmentVariable ("HEDRON_SOFTWARE_STAGE", {}).isNotEmpty();
    if (image.getWidth() != w || image.getHeight() != h)
        image = software ? juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType()) : juce::Image (juce::Image::ARGB, w, h, false);
    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::scale ((float) w / (float) getWidth(), (float) h / (float) getHeight()));
    paintEntireComponent (g, true);
    return true;
}

void LiveStage::mouse (MouseKind kind, const juce::MouseEvent& e)
{
    const auto m = e.getEventRelativeTo (&view);
    switch (kind)
    {
        case Down:   view.mouseDown (m); break;
        case Drag:   view.mouseDrag (m); break;
        case Up:     view.mouseUp (m); break;
        case Move:   view.mouseMove (m); break;
        case Enter:  view.mouseEnter (m); view.mouseMove (m); break;
        case Double: view.mouseDoubleClick (m); break;
    }
}

// (a wheel the view doesn't use goes up to its parents, the tube among them: never back in here)
void LiveStage::wheel (const juce::MouseEvent& e, const juce::MouseWheelDetails& d)
{
    if (passing || ! wantsWheel()) return;
    const juce::ScopedValueSetter<bool> busy (passing, true);
    view.mouseWheelMove (e.getEventRelativeTo (&view), d);
}
void LiveStage::magnify (const juce::MouseEvent& e, float scale)
{
    if (passing || ! wantsWheel()) return;
    const juce::ScopedValueSetter<bool> busy (passing, true);
    view.mouseMagnify (e.getEventRelativeTo (&view), scale);
}

int LiveStage::lightChangesPerSecond() const
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    return (int) std::count_if (changes.begin(), changes.end(), [now] (double t) { return now - t <= 1000.0; });
}

bool LiveStage::lively() const
{
    return isVisible() && (processor.isHostPlaying() || juce::Time::getMillisecondCounterHiRes() - changedAt < 500.0);
}

}
