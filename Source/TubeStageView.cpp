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
    dress = std::make_unique<StageDress>();
    setLookAndFeel (dress.get());
    addAndMakeVisible (view);
    setCachedComponentImage (new Catcher (*this));
    setMouseCursor (juce::MouseCursor::NormalCursor);
}

LiveStage::~LiveStage() { setCachedComponentImage (nullptr); setLookAndFeel (nullptr); }

void LiveStage::resized() { view.setBounds (getLocalBounds()); dirty = true; }

void LiveStage::themeChanged()
{
    dress->applyColours();
    sendLookAndFeelChange();
    dirty = true;
}

bool StageDress::setPalette (const Palette& p)
{
    if (palette.sel == p.sel && palette.bg == p.bg && palette.line == p.line && palette.ink == p.ink) return false;
    palette = p;
    return true;
}

void LiveStage::setColours (const Palette& p)
{
    if (dress->setPalette (p)) dirty = true;
}

void StageDress::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto& c = palette;
    const bool on = b.getToggleState();
    const juce::Colour fill (down ? c.hi : on ? (over ? c.selhi : c.sel) : over ? c.faint : c.bg), edge (over ? c.ink : c.line);
    const auto r = b.getLocalBounds().toFloat().reduced (1.0f, 1.0f);
    if (plainLook())
    {
        g.setColour (fill.withAlpha (on || over || down ? 1.0f : 0.75f)); g.fillRoundedRectangle (r, 5.0f);
        if (! on && ! down) { g.setColour (edge); g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f); }
        return;
    }
    // a box in steps of two points, as a tube pixel is
    auto box = [&] (juce::Rectangle<float> q) { g.fillRect (q.reduced (2.0f, 0.0f)); g.fillRect (q.reduced (0.0f, 2.0f)); };
    g.setColour (on || down ? fill : edge); box (r);
    if (! on && ! down) { g.setColour (fill); box (r.reduced (2.0f)); }
}

void StageDress::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool down)
{
    const auto& c = palette;
    const juce::Colour ink (down ? c.black : b.getToggleState() ? c.on : over ? c.hi : c.ink);
    g.setColour (ink);
    if (plainLook())
    {
        g.setFont (plainFont (12, 1.35f));
        g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred, false);
        return;
    }
    // the tube's own letters, a point a pixel (they're small buttons)
    const auto& f = smallFont();
    const auto t = b.getButtonText();
    int x = (b.getWidth() - t.length() * f.w) / 2;
    const int y = (b.getHeight() - f.h) / 2;
    for (auto p = t.getCharPointer(); ! p.isEmpty(); x += f.w)
        if (const auto* rows = f.glyph (p.getAndAdvance()))
            for (int r = 0; r < f.h; ++r)
                for (int q = 0; q < f.w; ++q)
                    if (rows[r] & (1 << (f.w - 1 - q))) g.fillRect (x + q, y + r, 1, 1);
}

void LiveStage::place (const Ask& ask, juce::Rectangle<float> box, bool reachable)
{
    if (! ask.on) { if (isVisible()) setVisible (false); return; }
    where = box;
    const auto r = box.toNearestInt();
    if (r != getBounds()) setBounds (r);
    if (! isVisible()) { setVisible (true); dirty = true; framedAt = 0.0; }
    setInterceptsMouseClicks (false, reachable);
    if (! ask.picks) return;
    // a pick on the page goes to the stage, one on the stage to the page
    auto sorted = ask.picked;
    std::sort (sorted.begin(), sorted.end());
    if (sorted != agreed) { state.setSelection (sorted); agreed = sorted; dirty = true; }
    else if (state.selection != agreed) { agreed = state.selection; if (ask.pick) ask.pick (agreed); }
}

bool LiveStage::render (float pixelsPerPoint)
{
    if (! isVisible() || getWidth() < 8 || getHeight() < 8) return false;
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (pixelsPerPoint != scale) { scale = pixelsPerPoint; dirty = true; }
    // the lights: every frame while they move (a fast strobe needs every one), thirty a second while the mouse is on
    // it or the 3D band waits by itself, a few times a second while nothing moves
    DmxFrame f {};
    processor.getPreviewFrame (f);
    const bool changed = std::memcmp (&f, &frame, sizeof (f)) != 0;
    if (changed)
    {
        changedAt = now;
        changes.erase (std::remove_if (changes.begin(), changes.end(), [now] (double t) { return now - t > 1000.0; }), changes.end());
        changes.push_back (now);
    }
    if (now - framedAt >= (changed || processor.isHostPlaying() ? 0.0 : isMouseOver (true) || view.wantsFrames() ? 32.0 : 150.0))
    {
        framedAt = now;
        frame = f;
        view.setFrame (frame);   // (repaints: dirty)
        dirty = true;
    }
    if (! dirty) return false;
    dirty = false;
    const int w = juce::jmax (1, juce::roundToInt ((float) getWidth() * scale)), h = juce::jmax (1, juce::roundToInt ((float) getHeight() * scale));
    // developer aid: HEDRON_SOFTWARE_STAGE=1 paints it with JUCE's own software painter, as Linux always does (to measure)
    static const bool software = juce::SystemStats::getEnvironmentVariable ("HEDRON_SOFTWARE_STAGE", {}).isNotEmpty();
    if (image.getWidth() != w || image.getHeight() != h)
        image = software ? juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType()) : juce::Image (juce::Image::ARGB, w, h, false);
    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::scale ((float) w / (float) getWidth(), (float) h / (float) getHeight()));
    paintEntireComponent (g, true);
    return true;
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

bool LiveStage::tube3D() const { return isVisible() && view.in3D(); }

juce::String LiveStage::tip() const
{
    for (auto* c = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse(); c != nullptr && c != this; c = c->getParentComponent())
        if (isParentOf (c))
            if (auto* t = dynamic_cast<juce::TooltipClient*> (c)) return t->getTooltip();
    return {};
}

}
