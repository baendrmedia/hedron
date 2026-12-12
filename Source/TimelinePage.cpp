#include "TimelinePage.h"
#include "HostText.h"
#include "AppHost.h"
#include "DrumHits.h"
#include "PartFades.h"
#include "SongSections.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>

namespace sl::ui
{

/** A test run of the app (its own settings, HEDRON_APP_SETTINGS) starts in Lights mode and doesn't change the mode
    the app remembers (the window's settings are shared with the app in use). */
static bool keepsTimelineMode() { return juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SETTINGS", {}).isEmpty(); }

/** Grid and band lines: the outline colour at this strength, so the grid stays in the background. */
static juce::Colour gridColour (float strength)
{
    return colours::outline.withAlpha (strength);
}

//==============================================================================
TimelineView::TimelineView (HedronProcessor& p) : lights (p)
{
    padColours.fill (juce::Colours::white);
    setTitle ("Timeline");
}

void TimelineView::setData (TimelineData d, TimelineLanes l, std::vector<juce::Colour> pc)
{
    data = std::move (d);
    lanes = std::move (l);
    partColours = std::move (pc);
    clampScroll();
    repaint();
}

void TimelineView::setPadInfo (std::array<juce::String, kNumFlashes> names, std::array<juce::Colour, kNumFlashes> cols,
                               std::array<bool, kNumFlashes> defined, std::array<bool, kNumFlashes> bump)
{
    padNames = std::move (names);
    padColours = cols;
    padDefined = defined;
    padBump = bump;
    clampScroll();
    repaint();
}

void TimelineView::setTransport (double play, double cursor, bool isPlaying)
{
    const bool cursorMoved = std::abs (cursor - lastEditCursor) > 1.0e-6;
    const bool changed = std::abs (play - playhead) > 1.0e-4 || cursorMoved || isPlaying != playing;
    // a jump (a song jump, Home / End, a click on a song's play button): the view goes along even with Follow off,
    // or the Song buttons would seem to do nothing; playing along and small moves leave a view scrolled away alone
    const bool jumped = std::abs (play - playhead) > 1.0 && (! isPlaying || play < playhead || play - playhead > 2.0);
    playhead = play;
    editCursor = cursor;
    playing = isPlaying;
    if ((follow && (isPlaying || cursorMoved)) || jumped) keepInView (play);
    lastEditCursor = cursor;
    if (changed) repaint();
}

void TimelineView::setTimeSelection (double start, double end)
{
    if (std::abs (start - selStart) < 1.0e-6 && std::abs (end - selEnd) < 1.0e-6) return;
    selStart = start;
    selEnd = end;
    repaint();
}

void TimelineView::setInOut (bool in, bool free)
{
    // where you are: the playhead while playing, else REAPER's edit cursor, on the grid (Alt: exactly)
    const double p = snapNearest (playing ? playhead : editCursor, free);
    double s = selStart, e = selEnd;
    if (in)
    {
        markIn = p;
        s = p;
        e = selEnd > p ? selEnd : p;
    }
    else
    {
        e = p;
        if (markIn >= 0.0 && markIn < p) s = markIn;
        else if (! (selEnd > selStart && selStart < p)) s = p;
    }
    setTimeSelection (s, e);
    if (onSetTimeSelection) onSetTimeSelection (s, e);
    if (onMessage)
        onMessage (e > s ? "Time selection: bar " + barBeatText (data.grid, s) + " to " + barBeatText (data.grid, e)
                           + (in ? ". O sets where it ends." : ".")
                         : "In at bar " + barBeatText (data.grid, s) + ". Now O where it should end.");
}

void TimelineView::keepInView (double t)
{
    const double w = visibleSeconds();
    if (t < viewStart + w * 0.05 || t > viewStart + w * 0.8)
        viewStart = t - w * 0.25;
    viewStart = std::max (-w * 0.05, viewStart);
}

void TimelineView::zoom (double factor, float aroundX)
{
    if (aroundX < labelWidth) aroundX = timeToX (playhead) > labelWidth && timeToX (playhead) < getWidth() ? timeToX (playhead) : (float) (labelWidth + (getWidth() - labelWidth) / 2);
    const double anchor = xToTime (aroundX);
    pxPerSec = juce::jlimit (0.5, 2000.0, pxPerSec * factor);
    viewStart = anchor - (aroundX - labelWidth) / pxPerSec;
    repaint();
}

int TimelineView::currentItem() const
{
    int best = -1;
    for (int i = 0; i < (int) data.items.size(); ++i)
        if (data.items[(size_t) i].start <= playhead + 1.0e-6) best = i;
    if (best < 0 && ! data.items.empty()) best = 0;
    return best;
}

void TimelineView::fitSong()
{
    const int i = currentItem();
    if (i < 0) return;
    const auto& it = data.items[(size_t) i];
    const double len = std::max (1.0, it.end - it.start);
    pxPerSec = juce::jlimit (0.5, 2000.0, (getWidth() - labelWidth - 20) / (len * 1.02));
    viewStart = it.start - len * 0.01;
    repaint();
}

TimelineView::RowLayout TimelineView::layoutRows() const
{
    RowLayout layout;
    const bool usedOnly = padFilter == "*used";
    bool anyUsed = false;
    for (int i = 0; i < kNumFlashes; ++i) anyUsed |= lanes.hitsPerPad[(size_t) i] > 0;
    auto shown = [&] (int pad) { return usedOnly && anyUsed ? lanes.hitsPerPad[(size_t) pad] > 0 : true; };

    int y = 0;
    auto addGroup = [&] (const juce::String& name, const std::vector<int>& pads)
    {
        std::vector<int> keep;
        for (int p : pads) if (shown (p)) keep.push_back (p);
        if (keep.empty()) return;
        layout.headers.push_back ({ y, name });
        y += headerHeight;
        for (int p : keep) { layout.pads.push_back (p); layout.y.push_back (y); y += rowHeight; }
    };
    std::array<bool, kNumFlashes> listed {};
    for (const auto& g : groups)
    {
        for (int p : g.pads) if (juce::isPositiveAndBelow (p, kNumFlashes)) listed[(size_t) p] = true;
        if (padFilter.isEmpty() || usedOnly || padFilter == g.name) addGroup (g.name, g.pads);
    }
    // notes on pads that have no look (or no group yet)
    std::vector<int> rest;
    for (int i = 0; i < kNumFlashes; ++i)
        if (! listed[(size_t) i] && lanes.hitsPerPad[(size_t) i] > 0) rest.push_back (i);
    if (padFilter.isEmpty() || usedOnly) addGroup ("Pads without a look", rest);
    layout.total = y;
    return layout;
}

void TimelineView::clampScroll()
{
    const int total = layoutRows().total;
    const int room = std::max (0, midiTop() - rowsTop());
    rowScroll = juce::jlimit (0, std::max (0, total - room), rowScroll);
    showScroll = showMode ? juce::jlimit (0, std::max (0, midiBandHeight() - std::max (0, getHeight() - partsBottom())), showScroll) : 0;
}

const PartBlock* TimelineView::partAt (double t) const
{
    auto it = std::upper_bound (lanes.parts.begin(), lanes.parts.end(), t, [] (double v, const PartBlock& b) { return v < b.start; });
    if (it == lanes.parts.begin()) return nullptr;
    --it;
    return t < it->end ? &*it : nullptr;
}

juce::Colour TimelineView::partColourAt (double t) const
{
    if (auto* b = partAt (t))
    {
        const auto i = (size_t) (b - lanes.parts.data());
        if (i < partColours.size() && ! partColours[i].isTransparent()) return partColours[i];
    }
    return colours::dim;
}

void TimelineView::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    const int w = getWidth(), h = getHeight();
    g.setColour (colours::panel);
    g.fillRect (bounds);

    const double t0 = xToTime ((float) labelWidth), t1 = xToTime ((float) w);
    const auto layout = layoutRows();
    const auto& rows = layout.pads;
    const int top = rowsTop();

    // --- grid (under everything on the right)
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (labelWidth, 0, w - labelWidth, h);
        const double beatPx = pixelsPerQN();
        // label every n bars so the numbers don't collide
        int barEvery = 1;
        {
            double barPx = beatPx * 4;
            while (barPx * barEvery < 34 && barEvery < 512) barEvery *= 2;
        }
        auto first = std::lower_bound (data.grid.begin(), data.grid.end(), t0 - 1.0, [] (const GridLine& l, double t) { return l.time < t; });
        for (auto it = first; it != data.grid.end() && it->time <= t1; ++it)
        {
            const float x = timeToX (it->time);
            if (it->beat == 0)
            {
                const bool labelled = (it->bar - 1) % barEvery == 0;
                if (! labelled && beatPx * 4 < 16) continue;   // bars too close together: only the numbered ones
                g.setColour (gridColour (labelled ? 0.6f : 0.3f));
                g.drawVerticalLine ((int) x, (float) rulerHeight - 14, (float) h);
                if (labelled)
                {
                    g.setColour (colours::dim);
                    g.setFont (fonts::mono (12.0f));
                    g.drawText (juce::String (it->bar), (int) x + 3, rulerHeight - 15, 44, 13, juce::Justification::centredLeft);
                }
            }
        }

        // the grid inside the bars: beats a little stronger than the steps between them
        const double step = effectiveGrid();
        if (step > 0.0)
            for (double t : gridLinesBetween (data.grid, step, t0, t1))
            {
                auto at = std::lower_bound (data.grid.begin(), data.grid.end(), t - 1.0e-6, [] (const GridLine& l, double v) { return l.time < v; });
                const bool onLine = at != data.grid.end() && std::abs (at->time - t) < 1.0e-6;
                if (onLine && at->beat == 0) continue;   // a bar line, drawn above
                g.setColour (gridColour (onLine ? 0.26f : 0.13f));
                g.drawVerticalLine ((int) timeToX (t), (float) top, (float) h);
            }

        // regions (songs) and markers (parts) on the ruler
        g.setFont (fonts::mono (12.0f));
        std::vector<double> markerTimes;
        for (const auto& m : data.markers) if (! m.region) markerTimes.push_back (m.time);
        std::sort (markerTimes.begin(), markerTimes.end());
        for (const auto& m : data.markers)
        {
            if (m.region)
            {
                if (m.end < t0 || m.time > t1) continue;
                const float x0 = timeToX (m.time), x1 = timeToX (m.end);
                auto r = juce::Rectangle<float> (x0, 2.0f, x1 - x0, 12.0f);
                g.setColour (gridColour (0.35f));
                g.fillRect (r);
                g.setColour (colours::bright);
                g.drawText (m.name, r.reduced (4, 0).withLeft (std::max (r.getX() + 4, (float) labelWidth + 4)).toNearestInt(),
                            juce::Justification::centredLeft, true);
            }
            else
            {
                if (m.time < t0 - 30 || m.time > t1) continue;
                const float x = timeToX (m.time);
                g.setColour (colours::text.withAlpha (0.8f));
                g.drawVerticalLine ((int) x, 15.0f, (float) rulerHeight - 14);
                auto next = std::upper_bound (markerTimes.begin(), markerTimes.end(), m.time + 1.0e-6);
                const int room = next != markerTimes.end() ? (int) (timeToX (*next) - x) - 6 : 220;
                if (room >= 24)
                {
                    g.setColour (colours::text);
                    g.drawText (m.name, (int) x + 3, 14, std::min (room, 220), 13, juce::Justification::centredLeft, true);
                }
            }
        }
    }

    // --- parts lane
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (labelWidth, rulerHeight, w - labelWidth, partsHeight);
        const auto* current = partAt (playhead);
        for (size_t i = 0; i < lanes.parts.size(); ++i)
        {
            const auto& b = lanes.parts[i];
            if (b.end < t0 || b.start > t1) continue;
            const float x0 = timeToX (b.start), x1 = timeToX (b.end);
            auto r = juce::Rectangle<float> (x0, (float) rulerHeight + 3, x1 - x0, (float) partsHeight - 6).reduced (0.5f, 0);
            const auto c = i < partColours.size() && ! partColours[i].isTransparent() ? partColours[i] : juce::Colour (0xff303030);
            g.setColour (c.withAlpha (0.42f));
            g.fillRect (r);
            g.setColour (c.withAlpha (0.9f));
            g.fillRect (r.withWidth (3.0f));
            {
                // its musical fades, as a DAW draws a clip's: the fade in up from the left edge, the fade out down to
                // the next part, the ramp a line across (how bright the part is from its start to its end)
                const bool dragging = gesture == Gesture::PartFade && (int) i == partFadeBlock;
                const float fx = timeToX (dragging ? fadeInEnd (b, partFadeBeats, 0.0) : fadeInEnd (b, b.fadeBeats, b.fadeMs));
                const float top = r.getY() + 1.0f, bottom = r.getBottom() - 1.0f;
                if (fx > r.getX() + 1.0f)
                {
                    juce::Path p;
                    p.startNewSubPath (r.getX(), bottom);
                    p.lineTo (juce::jmin (fx, r.getRight()), top);
                    p.lineTo (r.getX(), top);
                    p.closeSubPath();
                    g.setColour (juce::Colours::black.withAlpha (0.35f));
                    g.fillPath (p);
                    g.setColour (colours::cream.withAlpha (b.ownFade || dragging ? 0.85f : 0.45f));
                    g.drawLine (r.getX(), bottom, juce::jmin (fx, r.getRight()), top, 1.2f);
                }
                if (b.fadeOutBeats > 0.0f)
                {
                    const float ox = juce::jmax (r.getX(), timeToX (fadeOutStart (b)));
                    juce::Path p;
                    p.startNewSubPath (ox, top);
                    p.lineTo (r.getRight(), bottom);
                    p.lineTo (r.getRight(), top);
                    p.closeSubPath();
                    g.setColour (juce::Colours::black.withAlpha (0.35f));
                    g.fillPath (p);
                    g.setColour (colours::cream.withAlpha (0.85f));
                    g.drawLine (ox, top, r.getRight(), bottom, 1.2f);
                }
                if (b.rampFrom < 0.999f || b.rampTo < 0.999f)
                {
                    const float h = bottom - top;
                    g.setColour (colours::cream.withAlpha (0.7f));
                    const float dashes[] = { 4.0f, 3.0f };
                    g.drawDashedLine ({ r.getX(), bottom - h * b.rampFrom, r.getRight(), bottom - h * b.rampTo }, dashes, 2, 1.2f);
                }
                if (! showMode && b.song >= 0 && b.part >= 0 && r.getWidth() > 24.0f)
                {
                    const auto hr = fadeHandle (b);
                    g.setColour (dragging || hr.contains (mousePos) ? colours::hot : colours::cream.withAlpha (0.8f));
                    g.fillRect (hr);
                }
            }
            const bool picked = isPartSelected (b);
            if (picked)
            {
                g.setColour (colours::accent.withAlpha (0.28f));
                g.fillRect (r);
            }
            if (&b == current)
            {
                g.setColour (colours::hot);
                g.drawRect (r, 1.5f);
            }
            if (picked)
            {
                g.setColour (colours::accent);
                g.drawRect (r.reduced (1.5f, 1.5f), 2.0f);
            }
            g.setColour (colours::cream);
            g.setFont (fonts::mono (13.0f));
            auto text = r.reduced (6, 2);
            text.setLeft (std::max (text.getX(), (float) labelWidth + 4));
            const auto number = juce::String (b.part + 1);
            const bool numbered = b.part < 0 || b.label.startsWith (number + " ") || b.label == number;
            if (text.getWidth() > 12)
                g.drawText ((numbered ? b.label : number + " " + b.label) + (b.keep ? " (kept)" : "") + (b.ownColours ? " (own colours)" : "")
                                + (speedLabel (speedForVelocity (b.velocity)).isEmpty() ? juce::String() : "  " + speedLabel (speedForVelocity (b.velocity))),
                            text.toNearestInt(), juce::Justification::centredLeft, true);
        }
        if (gesture == Gesture::PartSelect && dragged && ! marquee.isEmpty())
        {
            g.setColour (colours::accent.withAlpha (0.12f));
            g.fillRect (marquee);
            g.setColour (colours::accent);
            g.drawRect (marquee, 1.0f);
        }
    }

    // --- pad rows
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (0, top, w, std::max (0, midiTop() - top));
        std::array<int, kNumFlashes> rowOf;
        rowOf.fill (-1);
        for (size_t r = 0; r < rows.size(); ++r) rowOf[(size_t) rows[r]] = (int) r;

        for (size_t r = 0; r < rows.size(); ++r)
        {
            const int y = top + layout.y[r] - rowScroll;
            if (y + rowHeight < top || y > h) continue;
            if (r % 2 == 1)
            {
                g.setColour (colours::panelHi.withAlpha (0.35f));
                g.fillRect (labelWidth, y, w - labelWidth, rowHeight);
            }
        }
        // the group headers: a band across with the group's name
        for (const auto& [hy, name] : layout.headers)
        {
            const int y = top + hy - rowScroll;
            if (y + headerHeight < top || y > h) continue;
            g.setColour (gridColour (0.28f));
            g.fillRect (0, y, w, headerHeight);
            g.setColour (colours::outline);
            g.drawHorizontalLine (y, 0.0f, (float) w);
        }

        juce::Graphics::ScopedSaveState s2 (g);
        g.reduceClipRegion (labelWidth, top, w - labelWidth, std::max (0, midiTop() - top));
        auto hitRect = [&] (const PadHit& hit) -> std::optional<juce::Rectangle<float>>
        {
            const int row = rowOf[(size_t) hit.pad];
            if (row < 0) return {};
            const float y = (float) (top + layout.y[(size_t) row] - rowScroll);
            if (y + rowHeight < top || y > h) return {};
            const float x0 = timeToX (hit.start);
            const float x1 = std::max (x0 + 3.0f, timeToX (hit.end));
            return juce::Rectangle<float> (x0, y + 2.0f, x1 - x0, (float) rowHeight - 4.0f);
        };
        auto hitColour = [&] (const PadHit& hit)
        {
            auto c = padBump[(size_t) hit.pad] ? partColourAt (hit.start) : padColours[(size_t) hit.pad];
            return c.isTransparent() ? juce::Colour (0xff555555) : c;
        };

        // the row under the mouse, faintly
        if (hovering && gesture == Gesture::None)
            if (const int hr = rowAtY (mousePos.y); hr >= 0)
            {
                g.setColour (colours::text.withAlpha (0.06f));
                g.fillRect (labelWidth, top + layout.y[(size_t) hr] - rowScroll, w - labelWidth, rowHeight);
            }

        auto first = std::lower_bound (lanes.hits.begin(), lanes.hits.end(), t0 - 60.0, [] (const PadHit& a, double t) { return a.start < t; });
        for (auto it = first; it != lanes.hits.end() && it->start <= t1; ++it)
        {
            if (it->end < t0) continue;
            auto rect = hitRect (*it);
            if (! rect) continue;
            const auto c = hitColour (*it);
            const bool removing = std::find (ghostRemove.begin(), ghostRemove.end(), (int) (it - lanes.hits.begin())) != ghostRemove.end();
            if (removing)
            {
                g.setColour (c.withAlpha (0.35f));
                g.drawRect (*rect, 1.0f);
                continue;
            }
            if (it->muted)
            {
                g.setColour (c.withAlpha (0.6f));
                g.drawRect (*rect, 1.0f);
            }
            else
            {
                g.setColour (c.withAlpha (0.92f));
                g.fillRect (*rect);
            }
            if (! selection.empty() && isSelected (*it))
            {
                g.setColour (colours::hot);
                g.drawRect (rect->expanded (1.5f, 1.5f), 2.0f);
            }
            // its own effect speed, when it has one
            if (const auto sp = speedLabel (speedForVelocity (it->velocity)); sp.isNotEmpty())
            {
                g.setFont (fonts::mono (11.0f));
                const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), sp) + 3.0f;
                const auto box = juce::Rectangle<float> (rect->getX(), rect->getY(), std::max (rect->getWidth(), tw), rect->getHeight());
                g.setColour (colours::bg.withAlpha (0.75f));
                g.fillRect (box.withWidth (tw));
                g.setColour (colours::bright);
                g.drawText (sp, box.withWidth (tw).toNearestInt(), juce::Justification::centred, false);
            }
        }

        // what the gesture will add, see-through until you let go
        for (const auto& a : ghostAdd)
            if (auto rect = hitRect (a))
            {
                const auto c = hitColour (a);
                g.setColour (c.withAlpha (0.45f));
                g.fillRect (*rect);
                g.setColour (c);
                g.drawRect (*rect, 1.0f);
            }

        // the take being recorded
        for (const auto& a : takeGhost)
            if (auto rect = hitRect (a))
            {
                g.setColour (colours::bad.withAlpha (0.5f));
                g.fillRect (*rect);
                g.setColour (colours::bad);
                g.drawRect (*rect, 1.0f);
            }

        // where a click would put a hit
        if (hovering && gesture == Gesture::None && (tool == Tool::Draw || tool == Tool::Paint) && mousePos.x >= labelWidth)
            if (const int hr = rowAtY (mousePos.y); hr >= 0 && hitAt (mousePos) < 0)
            {
                const double s0 = gridLineAtOrBefore (data.grid, effectiveGrid(), xToTime (mousePos.x));
                const double s1 = nextGridLine (data.grid, effectiveGrid(), s0);
                PadHit ghost { s0, tool == Tool::Paint ? s0 + (s1 - s0) * 0.5 : s1, rows[(size_t) hr] };
                if (auto rect = hitRect (ghost))
                {
                    g.setColour (hitColour (ghost).withAlpha (0.5f));
                    g.drawRect (*rect, 1.0f);
                }
            }

        if (gesture == Gesture::Marquee && ! marquee.isEmpty())
        {
            g.setColour (colours::accent.withAlpha (0.12f));
            g.fillRect (marquee);
            g.setColour (colours::accent);
            g.drawRect (marquee, 1.0f);
        }
    }

    // --- labels column
    g.setColour (colours::bg);
    g.fillRect (0, 0, labelWidth, h);
    g.setColour (colours::outline);
    g.drawVerticalLine (labelWidth - 1, 0.0f, (float) h);
    g.drawHorizontalLine (rulerHeight, 0.0f, (float) w);
    if (! showMode) g.drawHorizontalLine (top, 0.0f, (float) w);

    g.setFont (fonts::mono (13.0f));
    g.setColour (colours::dim);
    // (the app says the bar in the bar along the bottom)
    if (! runningAsApp()) g.drawText ("BAR " + barBeatText (data.grid, playhead), 10, 3, 100, 17, juce::Justification::centredLeft);
    g.drawHorizontalLine (partsBottom(), 0.0f, (float) w);
    g.setColour (colours::text);
    g.drawText ("PARTS", 10, rulerHeight, labelWidth - 16, partsHeight, juce::Justification::centredLeft);
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (0, top, labelWidth, std::max (0, midiTop() - top));
        g.setFont (fonts::mono (12.5f));
        for (const auto& [hy, name] : layout.headers)
        {
            const int y = top + hy - rowScroll;
            if (y + headerHeight < top || y > h) continue;
            g.setColour (colours::bright);
            g.setFont (fonts::mono (12.0f));
            g.drawText (name.toUpperCase(), 8, y, labelWidth - 12, headerHeight, juce::Justification::centredLeft, true);
            g.setFont (fonts::mono (12.5f));
        }
        for (size_t r = 0; r < rows.size(); ++r)
        {
            const int pad = rows[r];
            const int y = top + layout.y[r] - rowScroll;
            if (y + rowHeight < top || y > h) continue;
            auto sw = padBump[(size_t) pad] ? colours::dim : padColours[(size_t) pad];
            if (sw.isTransparent()) sw = juce::Colour (0xff555555);
            g.setColour (sw);
            g.fillRect (8, y + 5, 7, rowHeight - 10);
            const bool used = lanes.hitsPerPad[(size_t) pad] > 0;
            g.setColour (used ? colours::bright : colours::dim);
            const auto name = padNames[(size_t) pad].isNotEmpty() ? padNames[(size_t) pad] : juce::String ("(empty)");
            g.drawText (juce::String (pad + 1) + " " + name, 20, y, labelWidth - 26, rowHeight, juce::Justification::centredLeft, true);
        }
    }

    // --- Show mode: the show's lanes instead of the pads
    if (showMode) paintMidiLanes (g, t0, t1);

    // --- playhead and edit cursor over everything on the right
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (labelWidth, 0, w - labelWidth, h);
        // REAPER's time selection: a band over everything, brighter in the ruler, with its edges
        if (selEnd > selStart + 1.0e-6)
        {
            const float x0 = timeToX (selStart), x1 = timeToX (selEnd);
            g.setColour (colours::accent.withAlpha (0.07f));
            g.fillRect (x0, (float) rulerHeight, x1 - x0, (float) (h - rulerHeight));
            g.setColour (colours::accent.withAlpha (0.28f));
            g.fillRect (x0, 0.0f, x1 - x0, (float) rulerHeight);
            g.setColour (colours::accent.withAlpha (0.8f));
            for (float x : { x0, x1 })
                g.drawVerticalLine ((int) x, 0.0f, (float) h);
        }
        else if (markIn >= 0.0)
        {
            // an in point waiting for its out
            g.setColour (colours::accent.withAlpha (0.8f));
            const float x = timeToX (markIn);
            g.drawVerticalLine ((int) x, 0.0f, (float) rulerHeight);
            g.fillRect (x, 0.0f, 6.0f, 2.0f);
            g.fillRect (x, (float) rulerHeight - 2.0f, 6.0f, 2.0f);
        }
        if (std::abs (editCursor - playhead) > 1.0e-3)
        {
            g.setColour (colours::dim.withAlpha (0.8f));
            g.drawVerticalLine ((int) timeToX (editCursor), 0.0f, (float) h);
        }
        if (gesture == Gesture::PartFade && juce::isPositiveAndBelow (partFadeBlock, (int) lanes.parts.size()))
        {
            const auto& b = lanes.parts[(size_t) partFadeBlock];
            const float fx = timeToX (fadeInEnd (b, partFadeBeats, 0.0));
            g.setColour (colours::hot);
            g.setFont (fonts::mono (12.0f));
            g.drawText ("Fade in: " + (partFadeBeats <= 0.0 ? juce::String ("cut") : fadeDescription (0.0f, (float) partFadeBeats)),
                        juce::Rectangle<float> (fx + 6.0f, (float) rulerHeight + 2.0f, 220.0f, 14.0f).toNearestInt(), juce::Justification::centredLeft, false);
        }
        if (gesture == Gesture::PartMove)
        {
            // where the part change goes
            const float mx = timeToX (partMoveTo);
            g.setColour (colours::accent);
            g.fillRect (mx - 1.0f, (float) rulerHeight, 2.0f, (float) (h - rulerHeight));
            g.setFont (fonts::mono (12.0f));
            g.drawText ("bar " + barBeatText (data.grid, partMoveTo), (int) mx + 4, rulerHeight + 2, 90, 14, juce::Justification::centredLeft);
        }
        const float px = timeToX (playhead);
        g.setColour (colours::running);   // the playhead: the playing colour, never a fault's or a selection's
        g.fillRect (px - 0.75f, 0.0f, 1.5f, (float) h);
        juce::Path tri;
        tri.addTriangle (px - 6, 0, px + 6, 0, px, 8);
        g.fillPath (tri);
    }

    if (! showMode && rows.empty() && lanes.parts.empty() && data.items.empty())
    {
        g.setColour (colours::dim);
        g.setFont (fonts::mono (15.0f));
        g.drawText (runningAsApp() ? "No light show for this song yet. Draw parts and flashes here, or press Mark and tap along." : "No MIDI items on Hedron's track yet.", bounds.withTrimmedLeft (labelWidth).withTrimmedTop (top).withTrimmedBottom (midiBandHeight()), juce::Justification::centred);
    }
}

//==============================================================================
// Editing

juce::String TimelineView::toolHint (Tool t)
{
    switch (t)
    {
        case Tool::Select: return "Click a hit, or drag a box around hits. Drag them to move (Cmd/Ctrl: copy).";
        case Tool::Draw:   return "Click adds a hit (one grid step), drag right for longer. Drag a hit to move it, its end to resize.";
        case Tool::Paint:  return "Drag along a row: a hit on every grid step.";
        case Tool::Erase:  return "Click or drag over hits to take them out.";
    }
    return {};
}

void TimelineView::setTool (Tool t)
{
    if (t == tool) return;
    tool = t;
    if (onToolChanged) onToolChanged();
    updateCursor (mousePos, juce::ModifierKeys::getCurrentModifiers());
    repaint();
}

void TimelineView::setNoteInfo (int flashFirstNote, int midiChannel, std::array<bool, kNumFlashes> latch)
{
    flash0 = flashFirstNote;
    channel = midiChannel;
    padLatch = latch;
}

int TimelineView::rowAtY (float y) const
{
    if (y < rowsTop() || y >= midiTop()) return -1;
    const auto layout = layoutRows();
    const int rel = (int) std::floor (y - rowsTop() + rowScroll);
    for (size_t r = 0; r < layout.pads.size(); ++r)
        if (rel >= layout.y[r] && rel < layout.y[r] + rowHeight) return (int) r;
    return -1;
}

int TimelineView::hitAt (juce::Point<float> p) const
{
    const int row = rowAtY (p.y);
    if (row < 0 || p.x < labelWidth) return -1;
    const int pad = visibleRows()[(size_t) row];
    const double t = xToTime (p.x), tol = 3.0 / pxPerSec;
    int best = -1;
    for (int i = 0; i < (int) lanes.hits.size(); ++i)
    {
        const auto& h = lanes.hits[(size_t) i];
        if (h.start > t + tol) break;
        if (h.pad == pad && t >= h.start - tol && t <= std::max (h.end, h.start + tol)) best = i;   // the latest one wins
    }
    return best;
}

bool TimelineView::isSelected (const PadHit& h) const
{
    const auto k = keyOf (h);
    return std::find (selection.begin(), selection.end(), k) != selection.end();
}

std::vector<PadHit> TimelineView::selectedHits() const
{
    std::vector<PadHit> out;
    if (selection.empty()) return out;
    for (const auto& h : lanes.hits) if (isSelected (h)) out.push_back (h);
    return out;
}

double TimelineView::snapNearest (double t, bool free) const
{
    return free ? t : snapToGrid (data.grid, effectiveGrid(), t);
}

double TimelineView::snapDown (double t, bool free) const
{
    return free ? t : gridLineAtOrBefore (data.grid, effectiveGrid(), t);
}

void TimelineView::commit (EditPlan plan, bool selectAdded)
{
    if (plan.isEmpty()) return;
    const auto original = plan.add;
    if (linkRepeats)
    {
        const auto extra = mirrorToRepeats (plan, lanes, data.grid, flash0);
        if (! extra.remove.empty() || ! extra.add.empty())
        {
            plan.remove.insert (plan.remove.end(), extra.remove.begin(), extra.remove.end());
            plan.add.insert (plan.add.end(), extra.add.begin(), extra.add.end());
            plan.name << " (all repeats)";
        }
    }
    // no second hit where the pad already has one (that isn't being taken away)
    {
        std::vector<NoteAdd> keep;
        for (const auto& a : plan.add)
        {
            const bool isPad = a.pitch >= flash0 && a.pitch < flash0 + kNumFlashes;
            const bool removed = std::any_of (plan.remove.begin(), plan.remove.end(), [&] (const NoteAdd& r) { return r.pitch == a.pitch && std::abs (r.start - a.start) < 1.0e-3; });
            const bool there = isPad && ! removed && std::any_of (lanes.hits.begin(), lanes.hits.end(), [&] (const PadHit& h) { return flash0 + h.pad == a.pitch && std::abs (h.start - a.start) < 1.0e-3; });
            const bool twice = std::any_of (keep.begin(), keep.end(), [&] (const NoteAdd& k) { return k.pitch == a.pitch && std::abs (k.start - a.start) < 1.0e-3; });
            if (! there && ! twice) keep.push_back (a);
        }
        plan.add = keep;
    }
    if (plan.isEmpty()) return;
    int skipped = 0;
    if (! lights.getReaper().applyEdit (plan, channel, &skipped))
    {
        if (onMessage) onMessage ("Couldn't change the notes: " + lights.getReaper().problem());
        return;
    }
    if (skipped > 0 && onMessage)
        onMessage (juce::String (skipped) + (skipped == 1 ? " hit was" : " hits were") + " outside every song's MIDI item, left out.");
    if (selectAdded)
    {
        selection.clear();
        for (const auto& a : original) selection.push_back ({ a.start, a.pitch });
    }
    if (onEdited) onEdited();
}

void TimelineView::undo()
{
    // the newest change in the project, Hedron's or REAPER's (in the same order as REAPER's Cmd+Z)
    const auto name = lights.getReaper().undoInOrder (false);
    selection.clear();
    if (onMessage) onMessage (name.isNotEmpty() ? "Undone: " + name.fromFirstOccurrenceOf ("Hedron: ", false, false) : juce::String ("Nothing to undo."));
    if (onEdited) onEdited();
}

void TimelineView::redo()
{
    const auto name = lights.getReaper().undoInOrder (true);
    selection.clear();
    if (onMessage) onMessage (name.isNotEmpty() ? "Redone: " + name.fromFirstOccurrenceOf ("Hedron: ", false, false) : juce::String ("Nothing to redo."));
    if (onEdited) onEdited();
}

void TimelineView::previewPad (int pad)
{
    if (playing || ! juce::isPositiveAndBelow (pad, kNumFlashes)) return;   // playing: the notes play anyway
    lights.flashPressed (pad);
    const bool latch = padLatch[(size_t) pad];
    juce::Component::SafePointer<TimelineView> safe (this);
    juce::Timer::callAfterDelay (180, [safe, pad, latch]
    {
        if (safe == nullptr) return;
        if (latch) safe->lights.flashPressed (pad);   // a latching pad: press again to turn it back off
        else safe->lights.flashReleased (pad);
    });
}

void TimelineView::updateCursor (juce::Point<float> p, juce::ModifierKeys mods)
{
    auto cursor = juce::MouseCursor::NormalCursor;
    if (gesture == Gesture::Pan) cursor = juce::MouseCursor::DraggingHandCursor;
    else if (gesture == Gesture::PartFade || (! showMode && fadeHandleAt (p) >= 0)) cursor = juce::MouseCursor::LeftRightResizeCursor;
    else if (gesture == Gesture::PartMove || (! showMode && partBoundaryAt (p) >= 0)) cursor = juce::MouseCursor::LeftRightResizeCursor;
    else if (gesture == Gesture::MidiMove) cursor = juce::MouseCursor::DraggingHandCursor;
    else if (gesture == Gesture::CountResize) cursor = juce::MouseCursor::LeftRightResizeCursor;
    else if (gesture == Gesture::AudioHeight || audioEdgeAt (p) >= 0) cursor = juce::MouseCursor::UpDownResizeCursor;
    else if (onShowLanes (p.y) && p.x >= labelWidth)
    {
        int lane = -1;
        const int mark = midiMarkUnder (p, lane);
        bool atEnd = false;
        const int count = countInAt (p, &atEnd);
        int audioLane = -1;
        if (clipAt (p, audioLane) >= 0) cursor = juce::MouseCursor::DraggingHandCursor;
        else if (audioLane >= 0) cursor = juce::MouseCursor::NormalCursor;
        else if (tool == Tool::Erase) cursor = juce::MouseCursor::CrosshairCursor;
        else if (count >= 0 && atEnd) cursor = juce::MouseCursor::LeftRightResizeCursor;
        else if (mark >= 0 || count >= 0) cursor = juce::MouseCursor::DraggingHandCursor;
        else if (tool == Tool::Draw || tool == Tool::Paint) cursor = juce::MouseCursor::CrosshairCursor;
    }
    else if (p.x >= labelWidth && rowAtY (p.y) >= 0)
    {
        const int hit = hitAt (p);
        if (tool == Tool::Erase) cursor = juce::MouseCursor::CrosshairCursor;
        else if (hit >= 0 && tool != Tool::Paint)
        {
            const auto& h = lanes.hits[(size_t) hit];
            const bool atEnd = tool == Tool::Draw && std::abs (p.x - timeToX (h.end)) < 5.0f && timeToX (h.end) - timeToX (h.start) > 8.0f;
            cursor = atEnd ? juce::MouseCursor::LeftRightResizeCursor
                           : (mods.isCommandDown() ? juce::MouseCursor::CopyingCursor : juce::MouseCursor::DraggingHandCursor);
        }
        else if (tool == Tool::Draw || tool == Tool::Paint) cursor = juce::MouseCursor::CrosshairCursor;
    }
    setMouseCursor (cursor);
}

void TimelineView::mouseMove (const juce::MouseEvent& e)
{
    mousePos = e.position;
    hovering = true;
    updateCursor (e.position, e.mods);
    if (tool == Tool::Draw || tool == Tool::Paint) repaint();   // the ghost hit follows the mouse
}

void TimelineView::mouseExit (const juce::MouseEvent&)
{
    hovering = false;
    repaint();
}

void TimelineView::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    mousePos = e.position;
    downPos = e.position;
    dragged = false;
    ghostAdd.clear();
    ghostRemove.clear();
    const auto rows = visibleRows();

    if (e.mods.isMiddleButtonDown())
    {
        // the hand: grab the timeline and move it around
        gesture = Gesture::Pan;
        panFrom = e.getPosition();
        panViewStart = viewStart;
        panRowScroll = showMode ? showScroll : rowScroll;
        updateCursor (e.position, e.mods);
        return;
    }

    ++midiPending;   // a click on a lane waiting to open the change editor: not any more
    if (onShowLanes (e.position.y))
    {
        midiMouseDown (e);
        return;
    }
    if (midiSelectionCount() > 0) { midiSelection.clear(); countSelection.clear(); saySelection.clear(); clipSelection.clear(); repaint(); }

    downRow = rowAtY (e.position.y);
    if (e.x < labelWidth)
    {
        if (downRow >= 0 && e.mods.isLeftButtonDown())
        {
            const int pad = rows[(size_t) downRow];
            if (recording && onPadPlayed)
            {
                // recording: the pad is on while you hold its name, and goes into the take
                labelPressPad = pad;
                lights.flashPressed (pad);
                onPadPlayed (pad, true);
            }
            else
            {
                // a pad's name: the pad is on for as long as you hold it
                labelPressPad = pad;
                labelPreview = true;
                lights.flashPressed (pad);
            }
        }
        gesture = Gesture::None;
        return;
    }

    const bool free = e.mods.isAltDown();
    downTime = xToTime (e.position.x);

    if (e.y < rulerHeight)
        if (const int mk = markerAt (e.position); mk >= 0)
        {
            if (e.mods.isRightButtonDown() || e.mods.isPopupMenu()) { gesture = Gesture::None; showMarkerMenu (mk); return; }
            if (e.getNumberOfClicks() == 2 && e.mods.isLeftButtonDown()) { gesture = Gesture::None; renameMarkerAt (mk); return; }
        }
    if (e.y < rulerHeight && (e.mods.isRightButtonDown() || e.mods.isPopupMenu()))
    {
        gesture = Gesture::None;
        showRulerMenu();
        return;
    }
    if (e.y >= partsBottom() && e.y < rowsTop()) { gesture = Gesture::None; return; }   // the strip above the pad rows
    if (showMode && e.y >= rulerHeight && e.y < partsBottom())
    {
        // Show mode: the parts are there to find your way; a click goes there
        if (! e.mods.isLeftButtonDown()) { gesture = Gesture::None; return; }
        gesture = Gesture::Seek;
        lights.getReaper().seek (snapNearest (downTime, free));
        return;
    }
    if (e.y >= rulerHeight && e.y < partsBottom())
    {
        const int block = partBlockAt (downTime);
        if ((e.mods.isRightButtonDown() || e.mods.isPopupMenu() || e.getNumberOfClicks() == 2) && block >= 0)
        {
            gesture = Gesture::None;
            showPartMenu (block, snapNearest (downTime, free));
            return;
        }
        if ((e.mods.isRightButtonDown() || e.mods.isPopupMenu() || e.getNumberOfClicks() == 2) && block < 0)
        {
            gesture = Gesture::None;
            showEmptyPartsMenu (snapNearest (downTime, free));
            return;
        }
        if (const int fb = fadeHandleAt (e.position); fb >= 0 && e.mods.isLeftButtonDown() && ! e.mods.isShiftDown())
        {
            // the fade handle: drag it to set the part's fade in
            gesture = Gesture::PartFade;
            partFadeBlock = fb;
            const auto& b = lanes.parts[(size_t) fb];
            partFadeBeats = std::max (0.0, timeToQN (data.grid, fadeInEnd (b, b.fadeBeats, b.fadeMs)) - timeToQN (data.grid, b.start));
            repaint();
            return;
        }
        if (const int edge = partBoundaryAt (e.position); edge >= 0 && e.mods.isLeftButtonDown() && ! e.mods.isShiftDown())
        {
            gesture = Gesture::PartMove;
            partMoveBlock = edge;
            partMoveTo = lanes.parts[(size_t) edge].start;
            return;
        }
        if (e.mods.isLeftButtonDown())
        {
            // a click picks the part (and goes there), Shift-click adds or takes away, a drag picks every part it touches
            gesture = Gesture::PartSelect;
            partDownBlock = block;
            partSelectionAtDown = e.mods.isShiftDown() ? partSelection : std::vector<NoteKey>();
            marquee = {};
            return;
        }
    }
    if (e.y >= rowsTop() && ! partSelection.empty()) { partSelection.clear(); repaint(); }
    if (e.y < rowsTop())
    {
        if (! e.mods.isLeftButtonDown()) return;
        gesture = e.y < rulerHeight ? Gesture::TimeSelect : Gesture::Seek;   // the ruler: a drag selects time
        const double t = snapNearest (downTime, free);
        lights.getReaper().seek (t);
        // stopped: the lights show that part, so a click previews it (playing, the part notes do it anyway)
        if (! playing)
            if (auto* b = partAt (t + 1.0e-6); b != nullptr && b->song >= 0 && b->part >= 0)
            {
                lights.goToPart (b->song, b->part);
                lights.getEngine().setLookSpeed (speedForVelocity (b->velocity));
            }
        return;
    }
    if (downRow < 0) { gesture = Gesture::None; return; }

    const int pad = rows[(size_t) downRow];
    downHit = hitAt (e.position);

    if ((e.mods.isRightButtonDown() || e.mods.isPopupMenu()) && tool != Tool::Erase && downHit >= 0)
    {
        // a hit on a pad whose look moves: its menu (speed) when you let go; a drag still erases
        int preset = -1;
        std::vector<int> fixtures;
        lights.readShow ([&] (const Show& s)
        {
            const int pad = lanes.hits[(size_t) downHit].pad;
            if (juce::isPositiveAndBelow (pad, (int) s.flashes.size())) { preset = s.flashes[(size_t) pad].preset; fixtures = s.flashes[(size_t) pad].fixtures; }
        });
        if (fastestEffect (preset, fixtures) > 0.0)
        {
            gesture = Gesture::HitMenu;
            return;
        }
    }
    if (e.mods.isRightButtonDown() || e.mods.isPopupMenu() || tool == Tool::Erase)
    {
        gesture = Gesture::Erase;
        if (downHit >= 0) ghostRemove.push_back (downHit);
        repaint();
        return;
    }

    if (tool == Tool::Paint)
    {
        gesture = Gesture::Paint;
        ghostAdd.clear();
        const auto& patterns = hitPatterns();
        const auto stroke = paintPattern > 0 && paintPattern < (int) patterns.size()
                              ? patternStroke (data.grid, patterns[(size_t) paintPattern], downTime, downTime, flash0 + pad, lanes.hits, pad)
                              : paintStroke (data.grid, free ? 0.0625 : effectiveGrid(), downTime, downTime, flash0 + pad, lanes.hits, pad);
        for (const auto& a : stroke) ghostAdd.push_back ({ a.start, a.end, pad });
        holdToDownbeats (ghostAdd, data.grid, padDownbeat);
        previewPad (pad);
        repaint();
        return;
    }

    if (downHit >= 0)
    {
        const auto& h = lanes.hits[(size_t) downHit];
        if (tool == Tool::Draw && std::abs (e.position.x - timeToX (h.end)) < 5.0f && timeToX (h.end) - timeToX (h.start) > 8.0f)
        {
            gesture = Gesture::Resize;
            selection = { keyOf (h) };
        }
        else
        {
            gesture = Gesture::Move;
            copyDrag = e.mods.isCommandDown();
            if (e.mods.isShiftDown() && tool == Tool::Select)
            {
                // shift-click adds or takes away one hit
                const auto k = keyOf (h);
                auto it = std::find (selection.begin(), selection.end(), k);
                if (it != selection.end()) selection.erase (it); else selection.push_back (k);
                gesture = Gesture::None;
            }
            else if (! isSelected (h))
                selection = { keyOf (h) };
        }
        previewPad (pad);
        repaint();
        return;
    }

    if (tool == Tool::Select)
    {
        gesture = Gesture::Marquee;
        selectionAtDown = e.mods.isShiftDown() ? selection : std::vector<NoteKey>();
        selection = selectionAtDown;
        marquee = {};
        repaint();
        return;
    }

    // Draw on empty space: a new hit in the grid cell under the mouse
    gesture = Gesture::DrawNew;
    const double start = snapDown (downTime, free);
    const double end = free ? start + 0.1 : nextGridLine (data.grid, effectiveGrid(), start);
    ghostAdd = { { start, end, pad } };
    holdToDownbeats (ghostAdd, data.grid, padDownbeat);   // a pad that holds to the next downbeat
    previewPad (pad);
    repaint();
}

void TimelineView::mouseDrag (const juce::MouseEvent& e)
{
    mousePos = e.position;
    if (e.position.getDistanceFrom (downPos) > 3.0f) dragged = true;
    const bool free = e.mods.isAltDown();
    const double t = xToTime (e.position.x);
    const auto rows = visibleRows();

    switch (gesture)
    {
        case Gesture::AudioHeight:
            // (the edge stays under the mouse: every lane above it grows as well)
            setAudioHeight (heightDragFrom + juce::roundToInt ((e.position.y - downPos.y) / (float) (heightDragLane + 1)));
            return;

        case Gesture::Pan:
            viewStart = panViewStart - (e.x - panFrom.x) / pxPerSec;
            (showMode ? showScroll : rowScroll) = panRowScroll - (e.y - panFrom.y);
            clampScroll();
            if (follow && playing) { follow = false; if (onFollowChanged) onFollowChanged(); }
            break;

        case Gesture::Seek:
            lights.getReaper().seek (snapNearest (t, free));
            break;

        case Gesture::TimeSelect:
            if (dragged)
            {
                const double a = snapNearest (std::min (downTime, t), free), b = snapNearest (std::max (downTime, t), free);
                markIn = a;
                setTimeSelection (a, b);
                if (onSetTimeSelection) onSetTimeSelection (a, b);
            }
            break;

        case Gesture::PartSelect:
            if (dragged)
            {
                marquee = juce::Rectangle<float> (juce::Point<float> (downPos.x, (float) rulerHeight + 1), juce::Point<float> (e.position.x, (float) partsBottom() - 1));
                const double a = std::min (downTime, t), b = std::max (downTime, t);
                partSelection = partSelectionAtDown;
                for (const auto& p : lanes.parts)
                    if (p.end > a && p.start < b && ! isPartSelected (p)) partSelection.push_back (partKey (p));
                if (! partSelection.empty()) selection.clear();
            }
            break;

        case Gesture::PartFade:
            if (juce::isPositiveAndBelow (partFadeBlock, (int) lanes.parts.size()))
            {
                // in beats from the part's start, on the grid (Alt: free, to a 1/16), at most 4 bars and the part
                const auto& b = lanes.parts[(size_t) partFadeBlock];
                const double q0 = timeToQN (data.grid, b.start);
                double beats = timeToQN (data.grid, free ? t : snapNearest (t, false)) - q0;
                beats = free ? std::round (beats * 4.0) / 4.0 : beats;
                partFadeBeats = juce::jlimit (0.0, std::min (16.0, timeToQN (data.grid, b.end) - q0), beats < 0.125 ? 0.0 : beats);
                repaint();
            }
            break;

        case Gesture::PartMove:
            if (juce::isPositiveAndBelow (partMoveBlock, (int) lanes.parts.size()))
            {
                // between the part change before and the one after, inside the song's item
                const auto& b = lanes.parts[(size_t) partMoveBlock];
                double lo = juce::isPositiveAndBelow (b.item, (int) data.items.size()) ? data.items[(size_t) b.item].start : 0.0;
                if (partMoveBlock > 0 && lanes.parts[(size_t) partMoveBlock - 1].item == b.item) lo = lanes.parts[(size_t) partMoveBlock - 1].start + 0.05;
                const double hi = b.end - 0.05;
                partMoveTo = juce::jlimit (lo, std::max (lo, hi), snapNearest (t, free));
            }
            break;

        case Gesture::Paint:
        {
            const int pad = rows[(size_t) downRow];
            ghostAdd.clear();
            const auto& patterns = hitPatterns();
            const auto stroke = paintPattern > 0 && paintPattern < (int) patterns.size()
                                  ? patternStroke (data.grid, patterns[(size_t) paintPattern], downTime, t, flash0 + pad, lanes.hits, pad)
                                  : paintStroke (data.grid, free ? 0.0625 : effectiveGrid(), downTime, t, flash0 + pad, lanes.hits, pad);
            for (const auto& a : stroke) ghostAdd.push_back ({ a.start, a.end, pad });
            holdToDownbeats (ghostAdd, data.grid, padDownbeat);
            break;
        }

        case Gesture::HitMenu:
            if (! dragged) break;
            gesture = Gesture::Erase;   // a right-drag: erasing after all
            if (downHit >= 0) ghostRemove.push_back (downHit);
            [[fallthrough]];
        case Gesture::Erase:
        {
            const int hit = hitAt (e.position);
            if (hit >= 0 && std::find (ghostRemove.begin(), ghostRemove.end(), hit) == ghostRemove.end()) ghostRemove.push_back (hit);
            break;
        }

        case Gesture::DrawNew:
            if (! ghostAdd.empty())
            {
                auto& a = ghostAdd.front();
                const double end = free ? t : nextGridLine (data.grid, effectiveGrid(), snapDown (t, false));
                a.end = std::max (end, free ? a.start + 0.02 : nextGridLine (data.grid, effectiveGrid(), a.start));
                holdToDownbeats (ghostAdd, data.grid, padDownbeat);
            }
            break;

        case Gesture::Resize:
            if (downHit >= 0)
            {
                auto h = lanes.hits[(size_t) downHit];
                h.end = std::max (h.start + 0.02, snapNearest (t, free));
                ghostRemove = { downHit };
                ghostAdd = { h };
            }
            break;

        case Gesture::Move:
            if (dragged && downHit >= 0)
            {
                const auto& anchor = lanes.hits[(size_t) downHit];
                const double dt = snapNearest (anchor.start + (t - downTime), free) - anchor.start;
                const int dRows = rowAtY (juce::jlimit ((float) rowsTop(), (float) midiTop() - 1.0f, e.position.y)) - downRow;
                ghostAdd.clear();
                ghostRemove.clear();
                for (int i = 0; i < (int) lanes.hits.size(); ++i)
                {
                    const auto& h = lanes.hits[(size_t) i];
                    if (! isSelected (h)) continue;
                    if (! copyDrag) ghostRemove.push_back (i);
                    auto moved = h;
                    moved.start = std::max (0.0, h.start + dt);
                    moved.end = std::max (moved.start + 0.005, h.end + dt);
                    auto at = std::find (rows.begin(), rows.end(), h.pad);
                    if (at != rows.end())
                        moved.pad = rows[(size_t) juce::jlimit (0, (int) rows.size() - 1, (int) (at - rows.begin()) + dRows)];
                    ghostAdd.push_back (moved);
                }
            }
            break;

        case Gesture::Marquee:
        {
            marquee = juce::Rectangle<float> (downPos, e.position);
            selection = selectionAtDown;
            const double a = xToTime (marquee.getX()), b = xToTime (marquee.getRight());
            const int r0 = rowAtY (std::max ((float) rowsTop(), marquee.getY())), r1 = rowAtY (std::min ((float) midiTop() - 1, marquee.getBottom()));
            for (const auto& h : lanes.hits)
            {
                if (h.start > b) break;
                auto at = std::find (rows.begin(), rows.end(), h.pad);
                if (at == rows.end()) continue;
                const int r = (int) (at - rows.begin());
                if (r < r0 || (r1 >= 0 && r > r1) || std::max (h.end, h.start + 0.01) < a) continue;
                if (! isSelected (h)) selection.push_back (keyOf (h));
            }
            break;
        }

        case Gesture::MidiMove:
        case Gesture::MidiErase:
        case Gesture::MidiMarquee:
        case Gesture::MidiAdd:
        case Gesture::CountResize:
            midiMouseDrag (e);
            break;

        case Gesture::None:
            break;
    }
    repaint();
}

void TimelineView::mouseUp (const juce::MouseEvent& e)
{
    if (labelPressPad >= 0)
    {
        if (! padLatch[(size_t) labelPressPad]) lights.flashReleased (labelPressPad);
        else if (labelPreview) lights.flashPressed (labelPressPad);   // a latching pad: press again to turn it back off
        if (onPadPlayed && ! labelPreview) onPadPlayed (labelPressPad, false);
        labelPressPad = -1;
        labelPreview = false;
    }
    const auto g = gesture;
    gesture = Gesture::None;
    const auto rows = visibleRows();

    auto plan = [&] (const juce::String& name)
    {
        EditPlan p;
        p.name = "Hedron: " + name;
        for (int i : ghostRemove) { const auto& h = lanes.hits[(size_t) i]; p.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity }); }
        for (const auto& a : ghostAdd) p.add.push_back ({ a.start, a.end, flash0 + a.pad, a.velocity });
        return p;
    };
    const juce::String padName = downRow >= 0 && downRow < (int) rows.size() ? padNames[(size_t) rows[(size_t) downRow]] : juce::String();

    switch (g)
    {
        case Gesture::Paint:   commit (plan ("paint " + padName), false); break;
        case Gesture::Erase:   if (! ghostRemove.empty()) { selection.clear(); commit (plan ("erase hits"), false); } break;
        case Gesture::AudioHeight: if (onAudioHeightChanged) onAudioHeightChanged(); break;
        case Gesture::HitMenu: if (downHit >= 0) showHitMenu (downHit); break;
        case Gesture::DrawNew: commit (plan ("draw " + padName), true); break;
        case Gesture::Resize:  commit (plan ("hit length"), true); break;
        case Gesture::Move:
            if (dragged && ! ghostAdd.empty()) commit (plan (copyDrag ? "copy hits" : "move hits"), true);
            else if (tool == Tool::Select && downHit >= 0 && ! e.mods.isShiftDown())
                selection = { keyOf (lanes.hits[(size_t) downHit]) };   // a click on one of several selected: only it
            break;
        case Gesture::PartSelect:
            if (! dragged)
            {
                if (juce::isPositiveAndBelow (partDownBlock, (int) lanes.parts.size()))
                {
                    const auto& b = lanes.parts[(size_t) partDownBlock];
                    if (e.mods.isShiftDown())
                    {
                        partSelection = partSelectionAtDown;
                        auto it = std::find (partSelection.begin(), partSelection.end(), partKey (b));
                        if (it != partSelection.end()) partSelection.erase (it); else partSelection.push_back (partKey (b));
                    }
                    else partSelection = { partKey (b) };
                    if (! partSelection.empty()) selection.clear();
                }
                else if (! e.mods.isShiftDown()) partSelection.clear();
                if (! e.mods.isShiftDown())
                {
                    // a plain click still goes there (and shows the part while stopped)
                    const double to = snapNearest (downTime, e.mods.isAltDown());
                    lights.getReaper().seek (to);
                    if (! playing)
                        if (auto* p = partAt (to + 1.0e-6); p != nullptr && p->song >= 0 && p->part >= 0)
                        {
                            lights.goToPart (p->song, p->part);
                            lights.getEngine().setLookSpeed (speedForVelocity (p->velocity));
                        }
                }
            }
            marquee = {};
            partDownBlock = -1;
            if (partSelection.size() > 1 && onMessage)
                onMessage (juce::String ((int) partSelection.size()) + " part changes picked: X removes them (Esc lets go).");
            break;

        case Gesture::PartFade:
            if (juce::isPositiveAndBelow (partFadeBlock, (int) lanes.parts.size()) && dragged)
            {
                const auto b = lanes.parts[(size_t) partFadeBlock];
                SongPart fades;
                lights.readShow ([&] (const Show& s)
                {
                    if (juce::isPositiveAndBelow (b.song, (int) s.songs.size()) && juce::isPositiveAndBelow (b.part, (int) s.songs[(size_t) b.song].parts.size()))
                        fades = s.songs[(size_t) b.song].parts[(size_t) b.part];
                });
                fades.ownFade = true;
                fades.fadeBeats = (float) (std::round (partFadeBeats * 16.0) / 16.0);
                fades.fadeMs = 0.0f;
                fades.fadeByHand = true;
                setPartFades (b.song, b.part, fades, "part fade in");
                if (onMessage) onMessage (b.label + ": fade in " + (fades.fadeBeats <= 0.0f ? juce::String ("cut") : fadeDescription (0.0f, fades.fadeBeats))
                                          + " (every time it comes in the song).");
            }
            partFadeBlock = -1;
            break;

        case Gesture::PartMove:
            if (juce::isPositiveAndBelow (partMoveBlock, (int) lanes.parts.size()))
            {
                const auto b = lanes.parts[(size_t) partMoveBlock];
                if (std::abs (partMoveTo - b.start) > 1.0e-4 && juce::isPositiveAndBelow (b.item, (int) data.items.size()))
                {
                    auto plan = movePartChange (data.items[(size_t) b.item], data.markers, b.start, partMoveTo, b.pitch);
                    // the start time Hedron keeps for the part (stage mode's PART buttons) moves with it
                    const int song = b.song, part = b.part;
                    const double from = b.start, to = partMoveTo;
                    auto setSeconds = [this, song, part] (double was, double now)
                    {
                        lights.editShow ([=] (Show& s)
                        {
                            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                                if (auto& p = s.songs[(size_t) song].parts[(size_t) part]; std::abs (p.seconds - was) < 0.1) p.seconds = now;
                        });
                    };
                    int skipped = 0;
                    if (lights.getReaper().applyEdit (plan, channel, &skipped,
                                                      [setSeconds, from, to] { setSeconds (to, from); },
                                                      [setSeconds, from, to] { setSeconds (from, to); }))
                    {
                        setSeconds (from, to);
                        if (onMessage) onMessage ("Part change moved to bar " + barBeatText (data.grid, to) + (plan.markers.empty() ? juce::String() : " (with its marker)."));
                        if (onEdited) onEdited();
                    }
                }
            }
            partMoveBlock = -1;
            break;

        case Gesture::Pan:
        case Gesture::TimeSelect:
            if (dragged && selEnd > selStart && onMessage)
                onMessage ("Time selection: bar " + barBeatText (data.grid, selStart) + " to " + barBeatText (data.grid, selEnd) + ".");
            break;
        case Gesture::MidiMove:
        case Gesture::MidiErase:
        case Gesture::MidiMarquee:
        case Gesture::MidiAdd:
        case Gesture::CountResize:
            midiMouseUp (e, g);
            break;
        case Gesture::Seek:
        case Gesture::Marquee:
        case Gesture::None:
            break;
    }
    ghostAdd.clear();
    ghostRemove.clear();
    marquee = {};
    updateCursor (e.position, e.mods);
    repaint();
}

void TimelineView::moveSelection (double dt, int dRows, const juce::String& name)
{
    const auto hits = selectedHits();
    if (hits.empty()) return;
    const auto rows = visibleRows();
    EditPlan p;
    p.name = "Hedron: " + name;
    for (const auto& h : hits)
    {
        p.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
        int pad = h.pad;
        auto at = std::find (rows.begin(), rows.end(), h.pad);
        if (at != rows.end()) pad = rows[(size_t) juce::jlimit (0, (int) rows.size() - 1, (int) (at - rows.begin()) + dRows)];
        p.add.push_back ({ std::max (0.0, h.start + dt), std::max (0.0, h.end + dt), flash0 + pad, h.velocity });
    }
    commit (p, true);
}

void TimelineView::alternateSelection()
{
    auto hits = selectedHits();
    if (hits.size() < 2) { if (onMessage) onMessage ("Pick two hits or more: every other one moves a row down."); return; }
    std::sort (hits.begin(), hits.end(), [] (const PadHit& a, const PadHit& b) { return a.start != b.start ? a.start < b.start : a.pad < b.pad; });
    const auto rows = visibleRows();
    EditPlan p;
    p.name = "Hedron: every other hit down";
    std::vector<NoteKey> keep;
    for (size_t i = 0; i < hits.size(); ++i)
    {
        const auto& h = hits[i];
        if (i % 2 == 0) { keep.push_back (keyOf (h)); continue; }
        auto at = std::find (rows.begin(), rows.end(), h.pad);
        if (at == rows.end() || at + 1 == rows.end()) { keep.push_back (keyOf (h)); continue; }   // the last row: stays
        const int pad = *(at + 1);
        p.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
        p.add.push_back ({ h.start, h.end, flash0 + pad, h.velocity });
    }
    if (p.add.empty()) return;
    commit (p, true);
    // the whole run stays picked (the moved ones and the ones that stayed)
    for (const auto& k : keep) if (std::find (selection.begin(), selection.end(), k) == selection.end()) selection.push_back (k);
    repaint();
    if (onMessage) onMessage (juce::String ((int) p.add.size()) + " hits moved a row down: the run alternates now. Z takes it back.");
}

void TimelineView::selectAllInSong()
{
    const int item = currentItem();
    if (item < 0) return;
    selection.clear();
    for (const auto& h : lanes.hits) if (h.item == item) selection.push_back (keyOf (h));
    repaint();
}

int TimelineView::partBlockAt (double t) const
{
    for (int i = (int) lanes.parts.size() - 1; i >= 0; --i)
        if (t >= lanes.parts[(size_t) i].start && t < lanes.parts[(size_t) i].end) return i;
    return -1;
}

int TimelineView::partBoundaryAt (juce::Point<float> p) const
{
    if (p.y < rulerHeight || p.y >= partsBottom() || p.x < labelWidth) return -1;
    for (int i = 0; i < (int) lanes.parts.size(); ++i)
        if (std::abs (timeToX (lanes.parts[(size_t) i].start) - p.x) <= 5.0f) return i;
    return -1;
}

double TimelineView::fadeInEnd (const PartBlock& b, double beats, double ms) const
{
    const double end = beats > 0.0 ? qnToTime (data.grid, timeToQN (data.grid, b.start) + beats) : b.start + ms / 1000.0;
    return juce::jlimit (b.start, b.end, end);
}

double TimelineView::fadeOutStart (const PartBlock& b) const
{
    return juce::jlimit (b.start, b.end, qnToTime (data.grid, timeToQN (data.grid, b.end) - (double) b.fadeOutBeats));
}

juce::Rectangle<float> TimelineView::fadeHandle (const PartBlock& b) const
{
    const float x0 = timeToX (b.start), x1 = timeToX (b.end);
    const float fx = juce::jlimit (x0 + 7.0f, juce::jmax (x0 + 7.0f, x1 - 4.0f), timeToX (fadeInEnd (b, b.fadeBeats, b.fadeMs)));
    return { fx - 4.0f, (float) rulerHeight + 3.0f, 8.0f, 8.0f };
}

int TimelineView::fadeHandleAt (juce::Point<float> p) const
{
    if (p.y < rulerHeight || p.y >= partsBottom() || p.x < labelWidth) return -1;
    for (int i = 0; i < (int) lanes.parts.size(); ++i)
    {
        const auto& b = lanes.parts[(size_t) i];
        if (b.song < 0 || b.part < 0 || timeToX (b.end) - timeToX (b.start) <= 24.0f) continue;
        if (fadeHandle (b).expanded (3.0f, 3.0f).contains (p)) return i;
    }
    return -1;
}

void TimelineView::setPartFades (int song, int part, SongPart fades, const juce::String& what)
{
    SongPart before;
    bool found = false;
    lights.readShow ([&] (const Show& s)
    {
        if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
        {
            before = s.songs[(size_t) song].parts[(size_t) part];
            found = true;
        }
    });
    if (! found) return;
    auto set = [this, song, part] (SongPart f)
    {
        lights.editShow ([=] (Show& s)
        {
            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                s.songs[(size_t) song].parts[(size_t) part].copyFades (f);
        });
    };
    set (fades);
    EditPlan none;
    none.name = "Hedron: " + what;
    lights.getReaper().applyEdit (none, channel, nullptr, [set, before] { set (before); }, [set, fades] { set (fades); });
    if (onEdited) onEdited();
}

void TimelineView::setPartLook (int song, int part, int preset)
{
    int old = -1;
    juce::String label;
    lights.readShow ([&] (const Show& s)
    {
        if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
        {
            old = s.songs[(size_t) song].parts[(size_t) part].preset;
            label = s.songs[(size_t) song].parts[(size_t) part].label;
        }
    });
    if (old < 0 || old == preset) return;
    auto set = [this, song, part] (int look)
    {
        lights.editShow ([=] (Show& s)
        {
            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                s.songs[(size_t) song].parts[(size_t) part].preset = look;
        });
        if (! playing && lights.getCurrentSong() == song && lights.getCurrentPart() == part)
            lights.goToPart (song, part);   // the lights show the new look right away
    };
    set (preset);
    EditPlan none;
    none.name = "Hedron: look for " + label;
    lights.getReaper().applyEdit (none, channel, nullptr, [set, old] { set (old); }, [set, preset] { set (preset); });
    if (onEdited) onEdited();
}

PartRequest TimelineView::requestForPart (const PartBlock& b, juce::StringArray& colours, int& energy) const
{
    // its marker: at the part's start (the first part starts with the song, its marker may come a little later)
    juce::String text;
    for (const auto& m : data.markers)
        if (! m.region && ! m.name.startsWith ("!") && std::abs (m.time - b.start) < 0.1) { text = m.name; break; }
    if (text.isEmpty())
        for (const auto& m : data.markers)
            if (! m.region && ! m.name.startsWith ("!") && m.time >= b.start && m.time < b.end) { text = m.name; break; }
    if (text.isEmpty()) text = b.label;
    auto req = parsePartMarker (text);

    // what the marker doesn't say comes from the look it has now (its colours: the song's palette, when it has one)
    colours = req.colours;
    energy = req.energy;
    lights.readShow ([&] (const Show& s)
    {
        if (! juce::isPositiveAndBelow (b.preset, (int) s.presets.size())) return;
        const auto tags = tagLook (s, s.presets[(size_t) b.preset]);
        if (energy <= 0) energy = tags.energy;
        if (colours.isEmpty() && juce::isPositiveAndBelow (b.song, (int) s.songs.size()) && s.songs[(size_t) b.song].palette.isSet())
            colours = paletteColours (s.songs[(size_t) b.song].palette, energy);
        if (colours.isEmpty()) for (int i = 0; i < tags.colours.size() && i < 2; ++i) colours.add (tags.colours[i]);
    });
    if (colours.isEmpty()) colours = songPalette ("");
    if (energy <= 0) energy = 3;
    return req;
}

void TimelineView::anotherLook (int blockIndex)
{
    if (! juce::isPositiveAndBelow (blockIndex, (int) lanes.parts.size())) return;
    const auto b = lanes.parts[(size_t) blockIndex];
    if (b.song < 0 || b.part < 0) return;
    juce::StringArray colours;
    int energy = 3;
    const auto req = requestForPart (b, colours, energy);

    std::vector<AutoPart> ranked;
    juce::String current;
    lights.readShow ([&] (const Show& s)
    {
        ranked = rankLooks (s, req, colours, energy);
        if (juce::isPositiveAndBelow (b.preset, (int) s.presets.size())) current = s.presets[(size_t) b.preset].name;
    });
    // down the list, past the look it has now
    std::vector<AutoPart> others;
    for (const auto& c : ranked)
    {
        if (c.preset >= 0 && c.preset == b.preset) continue;
        if (c.preset < 0 && c.spec.name == current) continue;
        others.push_back (c);
        if (others.size() >= 12) break;
    }
    if (others.empty()) return;
    auto& step = rerolls[{ b.song, b.part }];
    const auto pick = others[(size_t) (step++ % (int) others.size())];

    int look = pick.preset;
    std::map<int, Preset> before, after;
    if (look < 0)
    {
        // a made look: into My looks
        lights.editShow ([&] (Show& s)
        {
            auto inUse = looksInUse (s);
            inUse.insert (b.preset);
            look = slotForMadeLook (s, pick.spec.name, inUse);
            if (look < 0) return;
            before[look] = s.presets[(size_t) look];
            s.presets[(size_t) look] = s.renderSpec (pick.spec);
            s.presets[(size_t) look].autoMade = true;
            after[look] = s.presets[(size_t) look];
        });
        if (look < 0) { if (onMessage) onMessage ("My looks is full: free a few to make new looks."); return; }
    }
    // the part's look (and the made look's slot) in one undo step
    const int song = b.song, part = b.part, old = b.preset;
    auto set = [this, song, part] (int preset, std::map<int, Preset> presets)
    {
        lights.editShow ([=] (Show& s)
        {
            for (const auto& [k, p] : presets) s.presets[(size_t) k] = p;
            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                s.songs[(size_t) song].parts[(size_t) part].preset = preset;
        });
        if (! playing && lights.getCurrentSong() == song && lights.getCurrentPart() == part) lights.goToPart (song, part);
    };
    set (look, after);
    EditPlan none;
    none.name = "Hedron: another look for " + b.label;
    lights.getReaper().applyEdit (none, channel, nullptr, [set, old, before] { set (old, before); }, [set, look, after] { set (look, after); });
    juce::String name;
    lights.readShow ([&] (const Show& s) { name = s.presets[(size_t) look].name; });
    if (onMessage) onMessage (b.label + ": " + name + (pick.preset < 0 ? " (made to order)" : "") + ". Again for the next one.");
    if (onEdited) onEdited();
}

void TimelineView::setPartOwnColours (int song, int part, bool own)
{
    // every part of the song with the same name (the part comes back: its colours with it)
    auto set = [this, song, part] (bool o)
    {
        lights.editShow ([=] (Show& s)
        {
            if (! juce::isPositiveAndBelow (song, (int) s.songs.size())) return;
            auto& parts = s.songs[(size_t) song].parts;
            if (! juce::isPositiveAndBelow (part, (int) parts.size())) return;
            parts[(size_t) part].ownColours = o;
        });
        if (onEdited) onEdited();   // the block says it at once
    };
    set (own);
    EditPlan none;
    none.name = own ? "Hedron: part in its look's own colours" : "Hedron: part in the song's colours";
    lights.getReaper().applyEdit (none, channel, nullptr, [set, own] { set (! own); }, [set, own] { set (own); });
}

void TimelineView::setPartKeep (int song, int part, bool keep)
{
    auto set = [this, song, part] (bool k)
    {
        lights.editShow ([=] (Show& s)
        {
            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                s.songs[(size_t) song].parts[(size_t) part].keep = k;
        });
        if (onEdited) onEdited();
    };
    set (keep);
    EditPlan none;
    none.name = keep ? "Hedron: keep look" : "Hedron: don't keep look";
    lights.getReaper().applyEdit (none, channel, nullptr, [set, keep] { set (! keep); }, [set, keep] { set (keep); });
    if (onEdited) onEdited();
}

void TimelineView::renamePart (int song, int part)
{
    juce::String old;
    lights.readShow ([&] (const Show& s)
    {
        if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
            old = s.songs[(size_t) song].parts[(size_t) part].label;
    });
    auto* w = new juce::AlertWindow ("Rename part", "The part's name, for every time it comes in the song:", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", old);
    w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<TimelineView> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, song, part, old] (int result)
    {
        const auto name = w->getTextEditorContents ("name").trim();
        if (safe == nullptr || result != 1 || name.isEmpty() || name == old) return;
        auto set = [view = safe.getComponent(), song, part] (juce::String label)
        {
            view->lights.editShow ([=] (Show& s)
            {
                if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                    s.songs[(size_t) song].parts[(size_t) part].label = label;
            });
        };
        set (name);
        EditPlan none;
        none.name = "Hedron: rename part";
        // its markers start with the new name too, so building from markers again keeps it
        for (const auto& b : safe->lanes.parts)
        {
            if (b.song != song || b.part != part) continue;
            const int mk = safe->markerOfBlock (b);
            if (mk < 0) continue;
            const auto& m = safe->data.markers[(size_t) mk];
            if (! m.name.startsWithIgnoreCase (old)) continue;
            if (std::any_of (none.markers.begin(), none.markers.end(), [&] (const MarkerMove& o) { return o.number == m.number; })) continue;
            none.markers.push_back (renameMarker (m, name + m.name.substring (old.length())));
        }
        safe->lights.getReaper().applyEdit (none, safe->channel, nullptr, [set, old] { set (old); }, [set, name] { set (name); });
        if (safe->onEdited) safe->onEdited();
    }), true);
}

void TimelineView::removeSelectedParts()
{
    EditPlan plan;
    int count = 0, markers = 0;
    for (const auto& key : partSelection)
    {
        const auto it = std::find_if (lanes.parts.begin(), lanes.parts.end(), [&] (const PartBlock& b) { return partKey (b) == key; });
        if (it == lanes.parts.end() || ! juce::isPositiveAndBelow (it->item, (int) data.items.size())) continue;
        const auto& b = *it;
        const auto& item = data.items[(size_t) b.item];
        const auto one = removePartChange (item, b.start, b.pitch);
        plan.remove.insert (plan.remove.end(), one.remove.begin(), one.remove.end());
        plan.removeEvents.insert (plan.removeEvents.end(), one.removeEvents.begin(), one.removeEvents.end());
        ++count;
        // the marker it came from goes too, else building from markers would bring it back: the one at the part
        // change, or for a song's first part (which starts with the song) the first marker in it
        const bool firstOfItem = b.start <= item.start + 1.0e-3;
        for (const auto& m : data.markers)
        {
            if (m.region || m.name.startsWith ("!") || m.time < b.start - 1.0e-3 || m.time >= b.end - 1.0e-3) continue;
            if (std::abs (m.time - b.start) < 1.0e-3 || firstOfItem)
            {
                const bool twice = std::any_of (plan.removeMarkers.begin(), plan.removeMarkers.end(), [&] (const TimelineMarker& o) { return o.number == m.number; });
                if (! twice) { plan.removeMarkers.push_back (m); ++markers; }
            }
            break;   // only the first marker in the part
        }
    }
    partSelection.clear();
    if (count == 0) { repaint(); return; }
    plan.name = "Hedron: remove " + juce::String (count) + (count == 1 ? " part change" : " part changes");
    commit (plan, false);
    if (onMessage)
        onMessage ("Removed " + juce::String (count) + (count == 1 ? " part change" : " part changes")
                   + (markers > 0 ? " and " + juce::String (markers) + (markers == 1 ? " marker" : " markers") : juce::String())
                   + ". Z brings them back.");
}

void TimelineView::showPartMenu (int blockIndex, double t)
{
    if (! juce::isPositiveAndBelow (blockIndex, (int) lanes.parts.size())) return;
    const auto b = lanes.parts[(size_t) blockIndex];
    if (! juce::isPositiveAndBelow (b.item, (int) data.items.size())) return;
    const auto item = data.items[(size_t) b.item];

    // what the song and the library hold
    std::vector<std::pair<juce::String, int>> parts;      // label, look
    std::vector<std::pair<juce::String, int>> myLooks, factoryLooks;
    SongPart cur;
    Preset curLook;
    int firstNote = 0, flashFirst = 96, songCC = 23;
    juce::String songName;
    lights.readShow ([&] (const Show& s)
    {
        firstNote = s.midiIn.firstNote;
        flashFirst = s.midiIn.flashFirstNote;
        songCC = s.midiIn.songCC;
        if (juce::isPositiveAndBelow (b.song, (int) s.songs.size()))
        {
            songName = s.songs[(size_t) b.song].name;
            for (const auto& p : s.songs[(size_t) b.song].parts) parts.push_back ({ p.label, p.preset });
            if (juce::isPositiveAndBelow (b.part, (int) s.songs[(size_t) b.song].parts.size())) cur = s.songs[(size_t) b.song].parts[(size_t) b.part];
        }
        if (juce::isPositiveAndBelow (b.preset, (int) s.presets.size())) curLook = s.presets[(size_t) b.preset];
        for (int i = 0; i < (int) s.presets.size(); ++i)
            if (! s.presets[(size_t) i].isEmpty())
                (isUserPreset (i) ? myLooks : factoryLooks).push_back ({ s.presets[(size_t) i].name, i });
    });

    juce::PopupMenu m;
    const bool known = b.song >= 0 && b.part >= 0;
    m.addSectionHeader (known ? "Part " + juce::String (b.part + 1) + ": " + b.label : b.label);
    if (known)
    {
        // the look: for every time this part comes in the song
        juce::PopupMenu looks, factory;
        std::vector<int> used;
        for (const auto& p : parts) if (std::find (used.begin(), used.end(), p.second) == used.end()) used.push_back (p.second);
        for (int look : used)
            for (const auto& l : myLooks) if (l.second == look) looks.addItem (1000 + look, l.first, true, look == b.preset);
        for (int look : used)
            for (const auto& l : factoryLooks) if (l.second == look) looks.addItem (1000 + look, l.first, true, look == b.preset);
        looks.addSeparator();
        juce::PopupMenu mine;
        for (const auto& l : myLooks) mine.addItem (1000 + l.second, l.first, true, l.second == b.preset);
        for (const auto& l : factoryLooks) factory.addItem (1000 + l.second, l.first, true, l.second == b.preset);
        looks.addSubMenu ("My looks", mine);
        looks.addSubMenu ("Factory looks", factory);
        m.addSubMenu ("Look (every \"" + b.label + "\" in the song)", looks);
        m.addItem (6, "Another look (next best for its words)");
        m.addItem (7, "Keep this look when building from markers", true, b.keep);
        {
            const bool palette = lights.readShow ([sg = b.song] (const Show& s) { return juce::isPositiveAndBelow (sg, (int) s.songs.size()) && s.songs[(size_t) sg].palette.isSet(); });
            m.addItem (10, palette ? "Keep the look's own colours (not the song's)" : "Keep the look's own colours (the song has no palette)", true, b.ownColours);
        }

        // its musical fades (every time it comes in the song)
        juce::PopupMenu fadeIn, fadeOut, ramp;
        for (int i = 0; i < (int) partFadeInChoices().size(); ++i)
            fadeIn.addItem (6000 + i, partFadeInChoices()[(size_t) i].name, true, i == partFadeInChoice (cur));
        for (int i = 0; i < (int) partFadeOutChoices().size(); ++i)
            fadeOut.addItem (6100 + i, partFadeOutChoices()[(size_t) i].second, true, i == partFadeOutChoice (cur));
        for (int i = 0; i < (int) partRampChoices().size(); ++i)
            ramp.addItem (6200 + i, partRampChoices()[(size_t) i].name, true, i == partRampChoice (cur));
        m.addSubMenu ("Fade in: " + partFadeDescription (cur, juce::isPositiveAndBelow (b.preset, kAllPresets) ? &curLook : nullptr), fadeIn);
        m.addSubMenu ("Fade out before the next part: " + (cur.fadeOutBeats > 0.0f ? fadeDescription (0.0f, cur.fadeOutBeats) : juce::String ("none")), fadeOut);
        m.addSubMenu ("Ramp over the part: " + partRampDescription (cur), ramp);

        juce::PopupMenu other;
        for (int i = 0; i < (int) parts.size(); ++i)
            other.addItem (2000 + i, juce::String (i + 1) + " " + parts[(size_t) i].first, firstNote + i < flashFirst, i == b.part);
        m.addSubMenu ("Play another part here", other);
        m.addItem (3, "Rename this part...");
        // the look's effects faster or slower, for this part change only
        if (const double fx = fastestEffect (b.preset, {}); fx > 0.0)
            m.addSubMenu ("Speed (this time only)" + (speedLabel (speedForVelocity (b.velocity)).isEmpty() ? juce::String()
                                                       : "  " + speedLabel (speedForVelocity (b.velocity))),
                          speedMenu (5000, fx, speedForVelocity (b.velocity)));
    }
    const int marker = markerOfBlock (b);
    if (marker >= 0) m.addItem (9, "Marker words (\"" + data.markers[(size_t) marker].name + "\")...");
    m.addSeparator();
    {
        // a part change inside this part: a new part, or one the song has (a chorus again)
        juce::PopupMenu change;
        change.addItem (4, "New part...");
        change.addSeparator();
        for (int i = 0; i < (int) parts.size(); ++i)
            change.addItem (3000 + i, juce::String (i + 1) + " " + parts[(size_t) i].first, firstNote + i < flashFirst && i != b.part);
        m.addSubMenu ("Part change at bar " + barBeatText (data.grid, t), change, known && t > b.start + 0.05 && t < b.end - 0.05);
    }
    const bool inPicked = isPartSelected (b) && partSelection.size() > 1;
    if (inPicked) m.addItem (8, "Remove the " + juce::String ((int) partSelection.size()) + " picked part changes");
    else m.addItem (5, "Remove this part change (the part before carries on)");

    juce::Component::SafePointer<TimelineView> safe (this);
    const int song = b.song, part = b.part;
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                     [safe, b, item, t, song, part, parts, firstNote, blockIndex, cur] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& v = *safe;
        if (r >= 6000 && r < 6300)
        {
            auto f = cur;
            f.fadeByHand = true;
            juce::String what;
            if (r < 6100) { setPartFadeIn (f, partFadeInChoices()[(size_t) (r - 6000)]); what = "part fade in"; }
            else if (r < 6200) { f.fadeOutBeats = partFadeOutChoices()[(size_t) (r - 6100)].first; what = "part fade out"; }
            else { f.rampFrom = partRampChoices()[(size_t) (r - 6200)].from; f.rampTo = partRampChoices()[(size_t) (r - 6200)].to; what = "part ramp"; }
            v.setPartFades (song, part, f, what);
            if (v.onMessage) v.onMessage (b.label + ": fade in " + partFadeDescription (f) + ", fade out "
                                          + (f.fadeOutBeats > 0.0f ? fadeDescription (0.0f, f.fadeOutBeats) : juce::String ("none"))
                                          + ", ramp " + partRampDescription (f) + " (every time it comes in the song).");
            return;
        }
        if (r >= 1000 && r < 2000) { v.setPartLook (song, part, r - 1000); return; }
        if (r >= 5000 && r < 5100)
        {
            const float speed = noteSpeeds()[(size_t) juce::jlimit (0, (int) noteSpeeds().size() - 1, r - 5000)];
            auto plan = setNoteVelocity (item, b.start, b.pitch, velocityForSpeed (speed));
            plan.name = "Hedron: part speed";
            v.commit (plan, false);
            if (! v.playing && b.song >= 0 && b.part >= 0 && v.lights.getCurrentPart() == b.part) v.lights.getEngine().setLookSpeed (speed);
            if (v.onMessage) v.onMessage (b.label + (speed == 1.0f ? juce::String (": normal speed.") : ": " + speedLabel (speed) + " speed, this time only."));
            return;
        }
        if (r >= 3000) { v.addPartChangeTo (blockIndex, t, r - 3000); return; }
        if (r >= 2000)
        {
            auto plan = swapPartNote (item, b.start, b.pitch, firstNote + (r - 2000));
            // its marker says the other part's words now, so building from markers again keeps the change
            if (const int mk = v.markerOfBlock (b); mk >= 0)
            {
                const auto words = v.wordsForPart (song, r - 2000);
                if (words.isNotEmpty() && words != v.data.markers[(size_t) mk].name) plan.markers.push_back (renameMarker (v.data.markers[(size_t) mk], words));
            }
            v.commit (plan, false);
            return;
        }
        if (r == 9) { if (const int mk = v.markerOfBlock (b); mk >= 0) v.renameMarkerAt (mk); return; }
        if (r == 3) { v.renamePart (song, part); return; }
        if (r == 6) { v.anotherLook (blockIndex); return; }
        if (r == 7) { v.setPartKeep (song, part, ! b.keep); return; }
        if (r == 10) { v.setPartOwnColours (song, part, ! b.ownColours); return; }
        if (r == 5) { v.partSelection = { partKey (b) }; v.removeSelectedParts(); return; }
        if (r == 8) { v.removeSelectedParts(); return; }
        if (r == 4)
        {
            juce::Component::SafePointer<TimelineView> again (&v);
            v.askPartWords ("New part at bar " + barBeatText (v.data.grid, t), "Bridge 3",
                            [again, blockIndex, t] (juce::String words) { if (again != nullptr) again->addNewPart (blockIndex, t, words); });
        }
    });
}

//==============================================================================
// Adding parts and part changes by hand, and the markers they go with

int TimelineView::nextMarkerNumber() const
{
    int n = 0;
    for (const auto& m : data.markers) if (! m.region) n = std::max (n, m.number);
    return n + 1;
}

int TimelineView::markerOfBlock (const PartBlock& b) const
{
    // the marker at the part change; a song's first part starts with the song, its marker may come later
    const bool firstOfItem = juce::isPositiveAndBelow (b.item, (int) data.items.size()) && b.start <= data.items[(size_t) b.item].start + 1.0e-3;
    int first = -1;
    for (int i = 0; i < (int) data.markers.size(); ++i)
    {
        const auto& m = data.markers[(size_t) i];
        if (m.region || m.name.startsWith ("!") || m.time < b.start - 0.1 || m.time >= b.end - 1.0e-3) continue;
        if (std::abs (m.time - b.start) < 0.1) return i;
        if (firstOfItem && (first < 0 || m.time < data.markers[(size_t) first].time)) first = i;
    }
    return first;
}

juce::String TimelineView::wordsForPart (int song, int part) const
{
    for (const auto& b : lanes.parts)
        if (b.song == song && b.part == part)
            if (const int mk = markerOfBlock (b); mk >= 0 && data.markers[(size_t) mk].name.trim().isNotEmpty())
                return data.markers[(size_t) mk].name;
    juce::String label;
    lights.readShow ([&] (const Show& s)
    {
        if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
            label = s.songs[(size_t) song].parts[(size_t) part].label;
    });
    return label;
}

void TimelineView::markPartChange (EditPlan& plan, double t, const juce::String& words) const
{
    for (const auto& m : data.markers)
        if (! m.region && ! m.name.startsWith ("!") && std::abs (m.time - t) < 0.05)
        {
            if (m.name != words) plan.markers.push_back (renameMarker (m, words));
            return;
        }
    TimelineMarker mk;
    mk.time = t;
    mk.number = nextMarkerNumber();
    mk.name = words;
    plan.addMarkers.push_back (mk);
}

void TimelineView::askPartWords (const juce::String& title, const juce::String& start, std::function<void (juce::String)> done)
{
    auto* w = new juce::AlertWindow (title, "Name it like a marker: the part's name, 1-5 for how loud, and colour or movement words "
                                            "if you like (\"Bridge 3 purple sweep\", \"Chorus 4 blue chase\").",
                                     juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("words", start);
    if (auto* te = w->getTextEditor ("words")) te->setSelectAllWhenFocused (true);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<TimelineView> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, done] (int result)
    {
        const auto words = w->getTextEditorContents ("words").trim();
        if (safe == nullptr || result != 1 || words.isEmpty()) return;
        done (words);
    }), true);
}

void TimelineView::showEmptyPartsMenu (double t)
{
    juce::PopupMenu m;
    m.addSectionHeader ("No part here yet");
    m.addItem (1, "Add a part here (bar " + barBeatText (data.grid, t) + ")...", onAddPart != nullptr);
    juce::Component::SafePointer<TimelineView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe, t] (int r)
    {
        if (safe == nullptr || r != 1) return;
        safe->askPartWords ("Add a part at bar " + barBeatText (safe->data.grid, t), "Intro 2",
                            [safe, t] (juce::String words) { if (safe != nullptr && safe->onAddPart) safe->onAddPart (t, words); });
    });
}

void TimelineView::addPartChangeTo (int blockIndex, double t, int part)
{
    if (! juce::isPositiveAndBelow (blockIndex, (int) lanes.parts.size())) return;
    const auto b = lanes.parts[(size_t) blockIndex];
    if (b.song < 0) return;
    int firstNote = 0, flashFirst = 96, songCC = 23;
    juce::String label;
    lights.readShow ([&] (const Show& s)
    {
        firstNote = s.midiIn.firstNote;
        flashFirst = s.midiIn.flashFirstNote;
        songCC = s.midiIn.songCC;
        if (juce::isPositiveAndBelow (b.song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) b.song].parts.size()))
            label = s.songs[(size_t) b.song].parts[(size_t) part].label;
    });
    if (label.isEmpty() || firstNote + part >= flashFirst) return;
    auto plan = addPartChange (t, firstNote + part, b.song, songCC);
    markPartChange (plan, t, wordsForPart (b.song, part));   // so building from markers again keeps it
    plan.name = "Hedron: part change to " + label;
    commit (plan, false);
    if (onMessage) onMessage (label + " from bar " + barBeatText (data.grid, t) + ". Z takes it back.");
}

void TimelineView::addNewPart (int blockIndex, double t, const juce::String& words)
{
    if (! juce::isPositiveAndBelow (blockIndex, (int) lanes.parts.size())) return;
    const auto b = lanes.parts[(size_t) blockIndex];
    if (b.song < 0 || b.part < 0) return;
    const auto req = parsePartMarker (words);

    // the same words as a part the song has: that part again
    std::vector<SongPart> oldParts;
    int firstNote = 0, flashFirst = 96, songCC = 23;
    lights.readShow ([&] (const Show& s)
    {
        firstNote = s.midiIn.firstNote;
        flashFirst = s.midiIn.flashFirstNote;
        songCC = s.midiIn.songCC;
        if (juce::isPositiveAndBelow (b.song, (int) s.songs.size())) oldParts = s.songs[(size_t) b.song].parts;
    });
    for (int i = 0; i < (int) oldParts.size(); ++i)
        if (parsePartMarker (wordsForPart (b.song, i)).key() == req.key()) { addPartChangeTo (blockIndex, t, i); return; }

    const int newIndex = (int) oldParts.size();
    if (firstNote + newIndex >= flashFirst)
    {
        if (onMessage) onMessage ("No room for another part: part notes would run into the flash pads.");
        return;
    }
    // its name: the words that aren't light words, made unique in the song
    auto label = req.name.isNotEmpty() ? req.name : "Part " + juce::String (newIndex + 1);
    {
        const auto base = label;
        auto taken = [&] (const juce::String& l) { return std::any_of (oldParts.begin(), oldParts.end(), [&] (const SongPart& p) { return p.label.equalsIgnoreCase (l); }); };
        for (int n = 2; taken (label); ++n) label = base + " " + juce::String (n);
    }

    // its look: the best one for the words; what they don't say comes from the part it starts in
    juce::StringArray colours;
    int energy = 3;
    requestForPart (b, colours, energy);
    if (! req.colours.isEmpty()) colours = req.colours;
    if (req.energy > 0) energy = req.energy;
    std::vector<AutoPart> ranked;
    lights.readShow ([&] (const Show& s) { ranked = rankLooks (s, req, colours, energy); });
    int look = b.preset;
    std::map<int, Preset> before, after;
    if (! ranked.empty())
    {
        const auto pick = ranked.front();
        look = pick.preset;
        if (look < 0)
        {
            // a made look: into My looks
            lights.editShow ([&] (Show& s)
            {
                look = slotForMadeLook (s, pick.spec.name, looksInUse (s));
                if (look < 0) return;
                before[look] = s.presets[(size_t) look];
                s.presets[(size_t) look] = s.renderSpec (pick.spec);
                s.presets[(size_t) look].autoMade = true;
                after[look] = s.presets[(size_t) look];
            });
            if (look < 0) look = b.preset;   // My looks is full: the look it starts in
        }
    }

    // the song's new part, and its part change and marker here, as one undo step
    const int song = b.song;
    SongPart added;
    added.label = label;
    added.preset = look;
    added.seconds = t;
    auto newParts = oldParts;
    newParts.push_back (added);
    auto* proc = &lights;
    auto set = [proc, song] (std::vector<SongPart> parts, std::map<int, Preset> presets)
    {
        proc->editShow ([=] (Show& s)
        {
            for (const auto& [k, p] : presets) if (juce::isPositiveAndBelow (k, (int) s.presets.size())) s.presets[(size_t) k] = p;
            if (juce::isPositiveAndBelow (song, (int) s.songs.size())) s.songs[(size_t) song].parts = parts;
        });
    };
    set (newParts, after);
    auto plan = addPartChange (t, firstNote + newIndex, song, songCC);
    markPartChange (plan, t, words);
    plan.name = "Hedron: new part \"" + label + "\"";
    if (! lights.getReaper().applyEdit (plan, channel, nullptr,
                                        [set, oldParts, before] { set (oldParts, before); },
                                        [set, newParts, after] { set (newParts, after); }))
    {
        set (oldParts, before);
        if (onMessage) onMessage ("Couldn't add the part: " + lights.getReaper().problem());
        return;
    }
    juce::String lookName;
    lights.readShow ([&] (const Show& s) { if (juce::isPositiveAndBelow (look, (int) s.presets.size())) lookName = s.presets[(size_t) look].name; });
    if (! playing) lights.goToPart (song, newIndex);
    if (onMessage) onMessage ("New part \"" + label + "\" from bar " + barBeatText (data.grid, t) + " (look: " + lookName
                              + "). Double-click it for another look or name; Z takes it back.");
    if (onEdited) onEdited();
}

int TimelineView::markerAt (juce::Point<float> p) const
{
    if (p.y < 13.0f || p.y >= (float) rulerHeight - 12.0f || p.x < labelWidth) return -1;
    const auto font = fonts::mono (12.0f);
    int best = -1;
    float bestDist = 1.0e9f;
    for (int i = 0; i < (int) data.markers.size(); ++i)
    {
        const auto& m = data.markers[(size_t) i];
        if (m.region) continue;
        const float x = timeToX (m.time);
        const float right = x + 3.0f + std::min (220.0f, juce::GlyphArrangement::getStringWidth (font, m.name));
        if (p.x < x - 5.0f || p.x > std::max (right, x + 5.0f)) continue;
        const float d = std::abs (p.x - x);
        if (d < bestDist) { bestDist = d; best = i; }
    }
    return best;
}

void TimelineView::showMarkerMenu (int marker)
{
    if (! juce::isPositiveAndBelow (marker, (int) data.markers.size())) return;
    juce::PopupMenu m;
    m.addSectionHeader ("Marker \"" + data.markers[(size_t) marker].name + "\"");
    m.addItem (1, "Rename...");
    m.addItem (2, "Remove");
    juce::Component::SafePointer<TimelineView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe, marker] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1) safe->renameMarkerAt (marker);
        if (r == 2) safe->removeMarkerAt (marker);
    });
}

void TimelineView::renameMarkerAt (int marker)
{
    if (! juce::isPositiveAndBelow (marker, (int) data.markers.size())) return;
    const auto m = data.markers[(size_t) marker];
    auto* w = new juce::AlertWindow ("Marker at bar " + barBeatText (data.grid, m.time),
                                     "Its words, for Song > Parts from markers: the part's name, 1-5 for how loud, and colour or "
                                     "movement words if you like (\"Chorus 4 blue chase\"). The same words are the same part.",
                                     juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", m.name);
    w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Remove marker", 2);
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<TimelineView> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, m] (int result)
    {
        if (safe == nullptr || result == 0) return;
        auto& v = *safe;
        // the marker may have moved in the list meanwhile: find it again by its number
        int index = -1;
        for (int i = 0; i < (int) v.data.markers.size(); ++i)
            if (! v.data.markers[(size_t) i].region && v.data.markers[(size_t) i].number == m.number) index = i;
        if (index < 0) return;
        if (result == 2) { v.removeMarkerAt (index); return; }
        const auto name = w->getTextEditorContents ("name").trim();
        if (name.isEmpty() || name == m.name) return;
        EditPlan plan;
        plan.markers.push_back (renameMarker (v.data.markers[(size_t) index], name));
        plan.name = "Hedron: rename marker";
        v.commit (plan, false);
        if (v.onMessage) v.onMessage ("Marker renamed to \"" + name + "\". Song > Parts from markers makes the parts from the new words.");
    }), true);
}

void TimelineView::removeMarkerAt (int marker)
{
    if (! juce::isPositiveAndBelow (marker, (int) data.markers.size())) return;
    EditPlan plan;
    plan.removeMarkers.push_back (data.markers[(size_t) marker]);
    plan.name = "Hedron: remove marker";
    const auto name = data.markers[(size_t) marker].name;
    commit (plan, false);
    if (onMessage) onMessage ("Marker \"" + name + "\" removed. Z brings it back.");
}

double TimelineView::fastestEffect (int preset, const std::vector<int>& fixtures) const
{
    return lights.readShow ([&] (const Show& s)
    {
        if (! juce::isPositiveAndBelow (preset, (int) s.presets.size())) return -1.0;
        const auto& p = s.presets[(size_t) preset];
        double fastest = -1.0;
        auto look = [&] (int c) { if (p.fx[(size_t) c].shape != FxShape::None && (fastest < 0.0 || p.fx[(size_t) c].rate < fastest)) fastest = p.fx[(size_t) c].rate; };
        if (fixtures.empty())
            for (int c = 0; c < kChannels; ++c) look (c);
        else
            for (int fi : fixtures)
                if (juce::isPositiveAndBelow (fi, (int) s.fixtures.size()))
                    if (const auto* t = s.typeOf (s.fixtures[(size_t) fi]))
                        for (int ci = 0; ci < t->numChannels(); ++ci)
                            if (const int c = s.fixtures[(size_t) fi].firstChannel() + ci; juce::isPositiveAndBelow (c, kChannels)) look (c);
        return fastest;
    });
}

juce::PopupMenu TimelineView::speedMenu (int firstId, double beats, float current) const
{
    juce::PopupMenu m;
    const auto& speeds = noteSpeeds();
    for (int i = 0; i < (int) speeds.size(); ++i)
    {
        const float sp = speeds[(size_t) i];
        const auto name = sp == 1.0f ? juce::String ("Normal") : speedLabel (sp) + (sp > 1.0f ? " faster" : " slower");
        m.addItem (firstId + i, name + "   (" + noteValueName (beats / sp) + ")", true, std::abs (sp - current) < 1.0e-3f);
    }
    return m;
}

void TimelineView::showHitMenu (int hitIndex)
{
    if (! juce::isPositiveAndBelow (hitIndex, (int) lanes.hits.size())) return;
    const auto hit = lanes.hits[(size_t) hitIndex];
    // the picked hits with it, when it's one of them
    std::vector<PadHit> targets;
    if (isSelected (hit) && selection.size() > 1) targets = selectedHits();
    else targets = { hit };
    int preset = -1;
    std::vector<int> fixtures;
    juce::String name;
    lights.readShow ([&] (const Show& s)
    {
        if (juce::isPositiveAndBelow (hit.pad, (int) s.flashes.size()))
        {
            preset = s.flashes[(size_t) hit.pad].preset;
            fixtures = s.flashes[(size_t) hit.pad].fixtures;
            name = s.flashes[(size_t) hit.pad].name;
        }
    });
    const double fx = fastestEffect (preset, fixtures);
    juce::PopupMenu m;
    m.addSectionHeader ("Pad " + juce::String (hit.pad + 1) + " " + name + (targets.size() > 1 ? "  (" + juce::String ((int) targets.size()) + " hits)" : juce::String()));
    const float current = speedForVelocity (hit.velocity);
    if (fx > 0.0) m.addSubMenu ("Speed" + (speedLabel (current).isEmpty() ? juce::String() : "  " + speedLabel (current)), speedMenu (100, fx, current));
    m.addSeparator();
    m.addItem (1, targets.size() > 1 ? "Delete the " + juce::String ((int) targets.size()) + " hits" : juce::String ("Delete"));
    juce::Component::SafePointer<TimelineView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe, targets] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& v = *safe;
        EditPlan plan;
        if (r == 1)
        {
            for (const auto& h : targets) plan.remove.push_back ({ h.start, h.end, v.flash0 + h.pad, h.velocity });
            plan.name = "Hedron: delete hits";
            v.selection.clear();
            v.commit (plan, false);
            return;
        }
        const float speed = noteSpeeds()[(size_t) juce::jlimit (0, (int) noteSpeeds().size() - 1, r - 100)];
        for (const auto& h : targets)
        {
            plan.remove.push_back ({ h.start, h.end, v.flash0 + h.pad, h.velocity });
            plan.add.push_back ({ h.start, h.end, v.flash0 + h.pad, velocityForSpeed (speed) });
        }
        plan.name = "Hedron: hit speed";
        v.commit (plan, true);
        if (v.onMessage)
            v.onMessage (juce::String ((int) targets.size()) + (targets.size() == 1 ? " hit" : " hits") + " at "
                         + (speed == 1.0f ? juce::String ("normal speed.") : speedLabel (speed) + " speed."));
    });
}

void TimelineView::copySelectionToRepeats()
{
    EditPlan p;
    for (const auto& h : selectedHits()) p.add.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
    auto extra = mirrorToRepeats (p, lanes, data.grid, flash0);
    if (extra.add.empty())
    {
        if (onMessage) onMessage ("Those hits' part doesn't come again in the song (or they aren't in a part).");
        return;
    }
    extra.name = "Hedron: hits to all repeats";
    const bool link = linkRepeats;
    linkRepeats = false;   // they're the repeats already
    commit (extra, false);
    linkRepeats = link;
}

void TimelineView::commitTake (const std::vector<PadHit>& hits)
{
    EditPlan p;
    p.name = "Hedron: record " + juce::String (hits.size()) + (hits.size() == 1 ? " hit" : " hits");
    for (const auto& h : hits) p.add.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
    commit (p, true);
}

juce::Rectangle<int> TimelineView::selectionBounds() const
{
    juce::Rectangle<int> out;
    if (selection.empty()) return out;
    const auto layout = layoutRows();
    const int top = rowsTop();
    for (const auto& h : lanes.hits)
    {
        if (! isSelected (h)) continue;
        auto at = std::find (layout.pads.begin(), layout.pads.end(), h.pad);
        if (at == layout.pads.end()) continue;
        const int y = top + layout.y[(size_t) (at - layout.pads.begin())] - rowScroll;
        const int x0 = juce::roundToInt (timeToX (h.start)), x1 = std::max (x0 + 3, juce::roundToInt (timeToX (h.end)));
        juce::Rectangle<int> r (x0, y, x1 - x0, rowHeight);
        r = r.getIntersection ({ labelWidth, top, getWidth() - labelWidth, getHeight() - top });
        if (r.isEmpty()) continue;
        out = out.isEmpty() ? r : out.getUnion (r);
    }
    return out;
}

void TimelineView::showRulerMenu()
{
    juce::PopupMenu m;
    m.addItem (1, "Whole song (F)");
    m.addItem (2, "Zoom in (Cmd/Ctrl + scroll, pinch)");
    m.addItem (3, "Zoom out");
    m.addSeparator();
    // (Lights: the flash pads' rows; Show: the audio lanes)
    m.addItem (4, showMode ? "Taller audio tracks (Alt + scroll)" : "Taller rows (Alt + scroll)", ! showMode || (! audioLanes.empty() && audioHeight < maxAudioHeight));
    m.addItem (5, showMode ? "Shorter audio tracks" : "Shorter rows", ! showMode || (! audioLanes.empty() && audioHeight > minAudioHeight));
    if (showMode)
    {
        m.addSeparator();
        m.addItem (8, "The sound as a spectrogram", ! audioLanes.empty(), spectrogram);
    }
    m.addSeparator();
    m.addItem (6, "Follow the playhead", true, follow);
    m.addSeparator();
    m.addItem (7, "Clear the time selection", selEnd > selStart);
    juce::Component::SafePointer<TimelineView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe] (int r)
    {
        if (safe == nullptr) return;
        auto& v = *safe;
        switch (r)
        {
            case 1: v.fitSong(); break;
            case 2: v.zoom (1.5); break;
            case 3: v.zoom (1.0 / 1.5); break;
            case 4: case 5:
                if (v.showMode) { v.setAudioHeight (v.audioHeight + (r == 4 ? 12 : -12)); if (v.onAudioHeightChanged) v.onAudioHeightChanged(); }
                else { v.setRowHeight (v.rowHeight + (r == 4 ? 3 : -3)); if (v.onRowHeightChanged) v.onRowHeightChanged(); }
                break;
            case 8: v.setSpectrogram (! v.spectrogram); if (v.onSpectrogramChanged) v.onSpectrogramChanged(); break;
            case 6: v.follow = ! v.follow; if (v.onFollowChanged) v.onFollowChanged(); break;
            case 7: v.markIn = -1.0; v.setTimeSelection (0.0, 0.0); if (v.onSetTimeSelection) v.onSetTimeSelection (0.0, 0.0); break;
            default: break;
        }
    });
}

void TimelineView::deleteSelection()
{
    EditPlan p;
    p.name = "Hedron: delete hits";
    for (const auto& h : selectedHits()) p.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
    selection.clear();
    commit (p, false);
    repaint();
}

void TimelineView::copySelection()
{
    // nothing picked but a time selection (I / O): every hit starting inside it, picked too (so X cuts them)
    if (selection.empty() && selEnd > selStart)
    {
        std::vector<PadHit> inside;
        for (const auto& h : lanes.hits)
            if (h.start >= selStart - 1.0e-6 && h.start < selEnd - 1.0e-6) inside.push_back (h);
        if (inside.empty())
        {
            if (onMessage) onMessage ("No hits in the time selection to copy.");
            return;
        }
        clipboard = inside;
        clipboardFrom = selStart;
        for (const auto& h : inside) selection.push_back (keyOf (h));
        repaint();
        if (onMessage)
            onMessage (juce::String (clipboard.size()) + (clipboard.size() == 1 ? " hit" : " hits")
                       + " copied from the time selection: Paste puts them at REAPER's cursor, in the same place against it as against the In point.");
        return;
    }
    clipboard = selectedHits();
    clipboardFrom = -1.0;
    if (onMessage && ! clipboard.empty())
        onMessage (juce::String (clipboard.size()) + (clipboard.size() == 1 ? " hit" : " hits") + " copied: Paste puts them at REAPER's cursor.");
}

void TimelineView::pasteAtCursor()
{
    if (clipboard.empty()) return;
    double first = clipboard.front().start;
    for (const auto& h : clipboard) first = std::min (first, h.start);
    if (clipboardFrom >= 0.0) first = clipboardFrom;   // from a time selection: its start goes to the cursor
    const double at = snapNearest (editCursor, false);
    auto plan = copyHits (clipboard, at - first, flash0);
    plan.name = "Hedron: paste hits";
    commit (plan, true);
}

void TimelineView::repeatSelection()
{
    // the selection again right after itself, whole bars at a time
    const auto hits = selectedHits();
    if (hits.empty()) return;
    double a = hits.front().start, b = hits.front().end;
    for (const auto& h : hits) { a = std::min (a, h.start); b = std::max (b, h.end); }
    const double from = barAtOrBefore (data.grid, a), to = barAfter (data.grid, b - 1.0e-4);
    auto plan = copyHits (hits, std::max (to - from, 0.01), flash0);
    plan.name = "Hedron: repeat hits";
    commit (plan, true);
}

bool TimelineView::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    // the letter from the key code: with Cmd held the typed character can be empty
    const int code = k.getKeyCode();
    const auto c = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) ((code >= 'A' && code <= 'Z') || (code >= 'a' && code <= 'z') || (code >= '0' && code <= '9')
                                                                                 ? code : (int) k.getTextCharacter()));
    const bool cmd = mods.isCommandDown();

    if (markMode && ! cmd && ! mods.isAltDown() && c >= '1' && c <= '5')
    {
        if (onMark) onMark ((int) (c - '0'));
        return true;
    }
    if (markMode && ! cmd && ! mods.isAltDown() && c >= 'a' && c <= 'z' && onMarkAgain && onMarkAgain ((int) (c - 'a')))
        return true;
    // picked MIDI changes: Delete takes them out, the arrows move them a grid step
    if (midiSelectionCount() > 0)
    {
        if (k.isKeyCode (juce::KeyPress::deleteKey) || k.isKeyCode (juce::KeyPress::backspaceKey) || (c == 'x' && ! mods.isAltDown()))
        {
            deleteMidiSelection();
            return true;
        }
        if (k.isKeyCode (juce::KeyPress::leftKey) || k.isKeyCode (juce::KeyPress::rightKey))
        {
            nudgeMidiSelection (k.isKeyCode (juce::KeyPress::rightKey), mods.isAltDown());   // Alt: 10 ms
            return true;
        }
    }
    if (! cmd && ! mods.isAltDown())
    {
        if (c == 's' || c == '1') { setTool (Tool::Select); return true; }
        if (c == 'd' || c == '2') { setTool (Tool::Draw); return true; }
        if (c == 'b' || c == '3') { setTool (Tool::Paint); return true; }
        if (c == 'e' || c == '4') { setTool (Tool::Erase); return true; }
        // edit keys as plain letters: in REAPER only letters reach a plugin (it keeps Cmd shortcuts and Delete)
        if (c == 'f') { fitSong(); return true; }
        if (c == 'i' || c == 'o') { setInOut (c == 'i', false); return true; }
        if (c == 'h') { if (onDrumFlashesAgain) onDrumFlashesAgain(); return true; }
        if (c == 'c') { copySelection(); return true; }
        if (c == 'v') { pasteAtCursor(); return true; }
        if (c == 'x' && ! partSelection.empty()) { removeSelectedParts(); return true; }
        if (c == 'x') { copySelection(); deleteSelection(); return true; }
        if (c == 'r') { repeatSelection(); return true; }
        if (c == 'a' && ! selection.empty()) { alternateSelection(); return true; }
        if (c == 'z' && ! mods.isShiftDown()) { undo(); return true; }
        if (c == 'y' || (c == 'z' && mods.isShiftDown())) { redo(); return true; }
    }
    if (k.isKeyCode (juce::KeyPress::escapeKey))
    {
        // first what's picked; with nothing picked, the time selection
        if (selection.empty() && partSelection.empty() && (selEnd > selStart || markIn >= 0.0))
        {
            markIn = -1.0;
            setTimeSelection (0.0, 0.0);
            if (onSetTimeSelection) onSetTimeSelection (0.0, 0.0);
            if (onMessage) onMessage ("Time selection cleared.");
        }
        selection.clear();
        partSelection.clear();
        midiSelection.clear();
        countSelection.clear();
        saySelection.clear();
        clipSelection.clear();
        repaint();
        return true;
    }
    if ((k.isKeyCode (juce::KeyPress::deleteKey) || k.isKeyCode (juce::KeyPress::backspaceKey) || (cmd && c == 'x')) && ! partSelection.empty())
    {
        removeSelectedParts();
        return true;
    }
    if (k.isKeyCode (juce::KeyPress::deleteKey) || k.isKeyCode (juce::KeyPress::backspaceKey)) { deleteSelection(); return true; }
    if (cmd && c == 'z')
    {
        if (mods.isShiftDown()) redo(); else undo();
        return true;
    }
    if (cmd && c == 'a') { selectAllInSong(); return true; }
    if (cmd && c == 'c') { copySelection(); return true; }
    if (cmd && c == 'x') { copySelection(); deleteSelection(); return true; }
    if (cmd && c == 'v') { pasteAtCursor(); return true; }
    if (cmd && c == 'd') { repeatSelection(); return true; }
    const bool left = k.isKeyCode (juce::KeyPress::leftKey), right = k.isKeyCode (juce::KeyPress::rightKey);
    if ((left || right) && ! selection.empty())
    {
        const auto hits = selectedHits();
        if (hits.empty()) return true;
        double first = hits.front().start;
        for (const auto& h : hits) first = std::min (first, h.start);
        const double q = effectiveGrid();
        const double target = right ? nextGridLine (data.grid, q, first) : gridLineAtOrBefore (data.grid, q, first - 1.0e-4);
        moveSelection (target - first, 0, "nudge hits");
        return true;
    }
    if ((k.isKeyCode (juce::KeyPress::upKey) || k.isKeyCode (juce::KeyPress::downKey)) && ! selection.empty())
    {
        moveSelection (0.0, k.isKeyCode (juce::KeyPress::upKey) ? -1 : 1, "move hits to another pad");
        return true;
    }
    return false;
}

void TimelineView::setRowHeight (int h)
{
    h = juce::jlimit (minRowHeight, maxRowHeight, h);
    if (h == rowHeight) return;
    // keep the row at the top of the view where it is
    const double topRow = (double) rowScroll / rowHeight;
    rowHeight = h;
    rowScroll = (int) std::round (topRow * rowHeight);
    clampScroll();
    repaint();
}

double TimelineView::pixelsPerQN() const
{
    const double t0 = xToTime ((float) labelWidth);
    auto it = std::upper_bound (data.grid.begin(), data.grid.end(), t0, [] (double t, const GridLine& l) { return t < l.time; });
    if (it != data.grid.begin()) --it;
    for (; it != data.grid.end() && std::next (it) != data.grid.end(); ++it)
    {
        const auto next = std::next (it);
        if (next->time > it->time) return (next->time - it->time) * pxPerSec / (it->beatQN > 0 ? it->beatQN : 1.0);
    }
    return 0.5 * pxPerSec;   // no grid: 120 bpm
}

double TimelineView::effectiveGrid() const
{
    if (gridQN != 0.0) return gridQN;
    const double perQN = pixelsPerQN();
    for (double qn : { 0.125, 0.25, 0.5, 1.0, 2.0 })
        if (qn * perQN >= 18.0) return qn;   // room between the lines, so the grid doesn't turn into a fence
    return -1.0;   // only bars
}

void TimelineView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isAltDown())
    {
        const float d = wheel.deltaY != 0 ? wheel.deltaY : wheel.deltaX;
        const int by = d > 0 ? 1 : d < 0 ? -1 : 0;
        if (showMode)
        {
            setAudioHeight (audioHeight + by * 4);
            if (onAudioHeightChanged) onAudioHeightChanged();
            return;
        }
        setRowHeight (rowHeight + by * 2);
        if (onRowHeightChanged) onRowHeightChanged();
        return;
    }
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        zoom (std::pow (1.0025, (wheel.deltaY != 0 ? wheel.deltaY : wheel.deltaX) * 256.0), (float) e.x);
        return;
    }

    const bool sideways = e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY);
    if (! sideways && onShowLanes (e.position.y) && midiBandHeight() > getHeight() - partsBottom())
    {
        // Show mode: the lanes up and down, when they don't all fit
        showScroll -= (int) std::round (wheel.deltaY * 200.0);
        clampScroll();
        repaint();
        return;
    }
    const bool inRows = e.y > rowsTop() && e.y < midiTop();
    if (! sideways && inRows && e.x < labelWidth)
    {
        rowScroll -= (int) std::round (wheel.deltaY * 200.0);
        clampScroll();
        repaint();
        return;
    }
    if (! sideways && inRows && layoutRows().total > midiTop() - rowsTop())
    {
        rowScroll -= (int) std::round (wheel.deltaY * 200.0);
        clampScroll();
        repaint();
        return;
    }

    const double delta = sideways ? (std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY) : wheel.deltaY;
    viewStart -= delta * 300.0 / pxPerSec;
    if (follow && playing)
    {
        follow = false;   // you scrolled away while it plays: stop pulling the view back
        if (onFollowChanged) onFollowChanged();
    }
    repaint();
}

void TimelineView::mouseMagnify (const juce::MouseEvent& e, float scale)
{
    zoom (scale, (float) e.x);
}

juce::String TimelineView::getTooltip()
{
    const auto p = mousePos;
    if (onShowLanes (p.y)) return midiTooltip (p);
    if (p.x < labelWidth) return {};
    const double t = xToTime (p.x);
    if (p.y < rulerHeight)
    {
        if (const int mk = markerAt (p); mk >= 0)
            return "Marker \"" + data.markers[(size_t) mk].name + "\" at bar " + barBeatText (data.grid, data.markers[(size_t) mk].time)
                   + ". Double-click to rename it, right-click to rename or remove it. Song > Parts from markers reads its words.";
        return forHost ("Bar " + barBeatText (data.grid, t) + ". Click to move REAPER's cursor here, drag to select time (or I / O at the "
                        "cursor: in and out); right-click for the view.");
    }
    if (p.y >= partsBottom() && p.y < rowsTop()) return {};
    if (p.y < partsBottom())
    {
        if (auto* b = partAt (t))
        {
            juce::String look;
            lights.readShow ([&] (const Show& s) { if (juce::isPositiveAndBelow (b->preset, (int) s.presets.size())) look = s.presets[(size_t) b->preset].name; });
            return (b->part >= 0 ? "Part " + juce::String (b->part + 1) + ": " : juce::String()) + b->label
                   + (look.isNotEmpty() ? "  (look: " + look + ")" : juce::String())
                   + "\nBar " + barBeatText (data.grid, b->start) + " to " + barBeatText (data.grid, b->end)
                   + (showMode ? juce::String ("\nLights mode edits the parts.") : juce::String ("\nDouble-click: its look and name, or a part change here."));
        }
        return showMode ? juce::String() : juce::String ("No part here. Double-click to add one.");
    }
    const auto rows = visibleRows();
    const int r = rowAtY (p.y);
    if (! juce::isPositiveAndBelow (r, (int) rows.size())) return {};
    const int pad = rows[(size_t) r];
    const double tol = 3.0 / pxPerSec;
    for (const auto& hit : lanes.hits)
        if (hit.pad == pad && t >= hit.start - tol && t <= std::max (hit.end, hit.start + tol))
            return "Pad " + juce::String (pad + 1) + " " + padNames[(size_t) pad] + (hit.muted ? " (muted)" : juce::String())
                   + "\nBar " + barBeatText (data.grid, hit.start);
    return "Pad " + juce::String (pad + 1) + " " + padNames[(size_t) pad];
}

//==============================================================================
//==============================================================================
void IconButton::drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> box)
{
    const float w = box.getWidth();
    auto map = [&] (float x, float y) { return juce::Point<float> (box.getX() + x * w, box.getY() + y * w); };
    const auto fit = juce::AffineTransform::scale (w).translated (box.getX(), box.getY());
    const auto turn = [] (float degrees) { return juce::AffineTransform::rotation (juce::degreesToRadians (degrees), 0.5f, 0.5f); };
    const juce::PathStrokeType stroke (w * 0.085f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path p;
    switch (icon)
    {
        case Icon::Select:   // the arrow pointer
            p.startNewSubPath (0.27f, 0.08f); p.lineTo (0.27f, 0.84f); p.lineTo (0.44f, 0.67f); p.lineTo (0.57f, 0.93f);
            p.lineTo (0.68f, 0.88f); p.lineTo (0.55f, 0.62f); p.lineTo (0.79f, 0.62f); p.closeSubPath();
            g.fillPath (p, fit);
            break;
        case Icon::Draw:     // a pencil
            p.startNewSubPath (0.08f, 0.5f); p.lineTo (0.28f, 0.38f); p.lineTo (0.9f, 0.38f); p.lineTo (0.9f, 0.62f); p.lineTo (0.28f, 0.62f); p.closeSubPath();
            g.fillPath (p, turn (-45.0f).followedBy (fit));
            break;
        case Icon::Paint:    // a paint roller
        {
            p.addRoundedRectangle (0.12f, 0.1f, 0.62f, 0.24f, 0.05f);
            g.fillPath (p, fit);
            juce::Path arm;
            arm.startNewSubPath (0.74f, 0.22f); arm.lineTo (0.88f, 0.22f); arm.lineTo (0.88f, 0.46f); arm.lineTo (0.5f, 0.46f); arm.lineTo (0.5f, 0.6f);
            g.strokePath (arm, stroke, fit);
            juce::Path handle;
            handle.addRoundedRectangle (0.42f, 0.6f, 0.16f, 0.32f, 0.05f);
            g.fillPath (handle, fit);
            break;
        }
        case Icon::Erase:    // an eraser on a line
        {
            juce::Path body;
            body.addRoundedRectangle (0.12f, 0.36f, 0.72f, 0.3f, 0.06f);
            g.strokePath (body, stroke, turn (-35.0f).followedBy (fit));
            juce::Path tip;
            tip.addRoundedRectangle (0.12f, 0.36f, 0.3f, 0.3f, 0.06f);
            g.fillPath (tip, turn (-35.0f).followedBy (fit));
            g.drawLine ({ map (0.2f, 0.9f), map (0.86f, 0.9f) }, w * 0.07f);
            break;
        }
        case Icon::Undo:
        case Icon::Redo:     // a curved arrow back (forward for redo)
        {
            juce::Path arc;
            arc.startNewSubPath (0.78f, 0.86f);
            arc.lineTo (0.78f, 0.55f);
            arc.addCentredArc (0.53f, 0.55f, 0.25f, 0.25f, 0.0f, juce::MathConstants<float>::halfPi, -juce::MathConstants<float>::halfPi * 0.95f, false);
            juce::Path head;
            head.addTriangle (0.12f, 0.46f, 0.42f, 0.46f, 0.27f, 0.7f);
            const auto flip = icon == Icon::Redo ? juce::AffineTransform::scale (-1.0f, 1.0f, 0.5f, 0.5f) : juce::AffineTransform();
            g.strokePath (arc, stroke, flip.followedBy (fit));
            g.fillPath (head, flip.followedBy (fit));
            break;
        }
        case Icon::Link:     // two chain links
        {
            juce::Path a, b;
            a.addRoundedRectangle (0.06f, 0.36f, 0.5f, 0.28f, 0.14f);
            b.addRoundedRectangle (0.44f, 0.36f, 0.5f, 0.28f, 0.14f);
            g.strokePath (a, stroke, turn (-40.0f).followedBy (fit));
            g.strokePath (b, stroke, turn (-40.0f).followedBy (fit));
            break;
        }
        case Icon::Rec:      // the record dot
            g.fillEllipse (box.reduced (w * 0.2f));
            break;
        case Icon::Menu:     // a small triangle down
            p.addTriangle (0.22f, 0.36f, 0.78f, 0.36f, 0.5f, 0.68f);
            g.fillPath (p, fit);
            break;
    }
}

void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? buttonOnColourId : buttonColourId), highlighted, down);
    auto c = findColour (on ? textColourOnId : textColourOffId);
    if (icon == Icon::Rec) c = on ? juce::Colours::white : colours::bad;
    if (! isEnabled()) c = c.withMultipliedAlpha (0.35f);
    g.setColour (c);
    const float size = std::min ((float) getWidth(), (float) getHeight()) * (icon == Icon::Menu ? 0.5f : 0.62f);
    drawIcon (g, icon, getLocalBounds().toFloat().withSizeKeepingCentre (size, size));
}

void MenuButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? buttonOnColourId : buttonColourId), highlighted, down);
    const auto c = findColour (on ? textColourOnId : textColourOffId);
    auto r = getLocalBounds().reduced (10, 0);
    auto arrow = r.removeFromRight (10).toFloat();
    g.setColour (c);
    g.setFont (fonts::mono (14.0f));
    g.drawText (getButtonText(), r, juce::Justification::centred);
    IconButton::drawIcon (g, IconButton::Icon::Menu, arrow.withSizeKeepingCentre (10.0f, 10.0f));
}

SelectionBar::SelectionBar()
{
    count.setFont (fonts::mono (13.0f));
    count.setColour (juce::Label::textColourId, colours::bright);
    addAndMakeVisible (count);
    cut.setTooltip (forHost ("Cut the selected hits (X): they go to the clipboard. V pastes them at REAPER's cursor."));
    copy.setTooltip (forHost ("Copy the selected hits (C). V pastes them at REAPER's cursor."));
    repeat.setTooltip ("Repeat the selected hits right after themselves, whole bars at a time (R).");
    toRepeats.setTooltip ("Copy the selected hits into every other time their part comes in the song (same place in the bar).");
    alternate.setTooltip ("Moves every other selected hit (the 2nd, 4th, ... in time) one row down, so the run alternates "
                          "between two pads (A).");
    for (auto* b : { &cut, &copy, &repeat, &toRepeats, &alternate })
    {
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
}

void SelectionBar::setCount (int n)
{
    count.setText (juce::String (n) + (n == 1 ? " hit" : " hits"), juce::dontSendNotification);
}

void SelectionBar::resized()
{
    auto r = getLocalBounds().reduced (4, 3);
    count.setBounds (r.removeFromLeft (64));
    cut.setBounds (r.removeFromLeft (62).reduced (2, 0));
    copy.setBounds (r.removeFromLeft (70).reduced (2, 0));
    repeat.setBounds (r.removeFromLeft (82).reduced (2, 0));
    toRepeats.setBounds (r.removeFromLeft (92).reduced (2, 0));
    alternate.setBounds (r.removeFromLeft (150).reduced (2, 0));
}

void SelectionBar::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (colours::panelHi.withAlpha (0.96f));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

//==============================================================================
TimelinePage::TimelinePage (HedronProcessor& p, UiState& s) : lights (p), view (p), stage (p, s)
{
    styleHeading (title, "Timeline");
    addAndMakeVisible (title);
    addAndMakeVisible (view);
    // the app's + Song asks for a starter light show here
    appStarterShow() = [safe = juce::Component::SafePointer<TimelinePage> (this)] (double t) { if (safe != nullptr) safe->makeStarterShow (t, StarterFrom::NewSong); };

    // --- the app: Lights or Show
    lightsModeButton.setTooltip ("Lights: the light show (parts and flash pads).");
    showModeButton.setTooltip ("Show: what else happens in the songs: the MIDI devices' changes (a Helix's presets and snapshots) "
                               "extra count-ins (beeps or the voice) inside songs, words said at a moment (\"Break\"), and the songs' audio "
                               "(move clips, start them at their first sound).");
    lightsModeButton.setTitle ("Lights mode");
    showModeButton.setTitle ("Show mode");
    for (auto* b : { &lightsModeButton, &showModeButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (0x5e7);
        b->setMouseClickGrabsKeyboardFocus (false);
        b->setConnectedEdges (b == &lightsModeButton ? juce::Button::ConnectedOnRight : juce::Button::ConnectedOnLeft);
        if (runningAsApp()) addAndMakeVisible (b);
    }
    lightsModeButton.onClick = [this] { if (lightsModeButton.getToggleState()) setShowMode (false); };
    showModeButton.onClick = [this] { if (showModeButton.getToggleState()) setShowMode (true); };

    // --- tools
    for (auto* b : { &selectTool, &drawTool, &paintTool, &eraseTool }) addAndMakeVisible (*b);
    selectTool.onClick = [this] { view.setTool (TimelineView::Tool::Select); };
    drawTool.onClick = [this] { view.setTool (TimelineView::Tool::Draw); };
    paintTool.onClick = [this] { view.setTool (TimelineView::Tool::Paint); };
    eraseTool.onClick = [this] { view.setTool (TimelineView::Tool::Erase); };
    view.onToolChanged = [this] { updateTools(); resized(); };

    const auto& patterns = hitPatterns();
    for (int i = 0; i < (int) patterns.size(); ++i) patternBox.addItem (patterns[(size_t) i].name, i + 1);
    patternBox.setTooltip ("What Paint lays down: a hit on every grid step, or a rhythm, bar by bar.");
    view.paintPattern = juce::jlimit (0, (int) patterns.size() - 1, uiSettings().getIntValue ("timelinePattern", 0));
    patternBox.setSelectedItemIndex (view.paintPattern, juce::dontSendNotification);
    patternBox.onChange = [this]
    {
        view.paintPattern = std::max (0, patternBox.getSelectedItemIndex());
        uiSettings().setValue ("timelinePattern", view.paintPattern);
    };
    patternBox.setMouseClickGrabsKeyboardFocus (false);
    addChildComponent (patternBox);

    linkButton.setClickingTogglesState (true);
    view.linkRepeats = uiSettings().getBoolValue ("timelineLink", false);
    linkButton.setToggleState (view.linkRepeats, juce::dontSendNotification);
    linkButton.onClick = [this] { view.linkRepeats = linkButton.getToggleState(); uiSettings().setValue ("timelineLink", view.linkRepeats); };
    addAndMakeVisible (linkButton);

    // --- recording, marking, the song
    recButton.setClickingTogglesState (true);
    recButton.setColour (juce::TextButton::buttonOnColourId, colours::bad);
    recButton.onClick = [this] { if (recButton.getToggleState()) startRecording(); else stopRecording(); };
    recMenu.onClick = [this] { showRecMenu(); };
    loopRec = uiSettings().getBoolValue ("timelineLoopRec", false);
    quantizeRec = uiSettings().getBoolValue ("timelineQuantizeRec", true);
    view.onPadPlayed = [this] (int pad, bool on)
    {
        if (view.recording) take.push_back ({ lights.getReaper().transport().playPosition, pad, on });
    };

    markButton.setClickingTogglesState (true);
    markButton.setMouseClickGrabsKeyboardFocus (false);
    markButton.setTooltip ("Mark mode: while the song plays, press 1-5 (or the buttons) where a new part starts: a marker goes on the "
                           "nearest bar with that energy (\"Part A 3\"). A part that comes again: its letter (A, B...) or its button. "
                           "Then Song > Name the marks, or Parts from markers.");
    markButton.onClick = [this]
    {
        view.markMode = markButton.getToggleState();
        for (auto* b : energyButtons) b->setVisible (view.markMode);
        markNewLabel.setVisible (view.markMode);
        updateMarkRow();
        resized();
        if (view.markMode) showMessage ("Mark mode: play the song. A new part: press 1 (calm) to 5 (loudest) where it starts. "
                                        "A part that comes again (the chorus): press its letter, A, B... (the buttons under the tools).");
    };
    for (auto* l : { &markNewLabel, &markAgainLabel })
    {
        l->setFont (fonts::mono (12.5f));
        l->setColour (juce::Label::textColourId, colours::dim);
        l->setJustificationType (juce::Justification::centredRight);
        addChildComponent (l);
    }
    markNewLabel.setText ("New part, energy:", juce::dontSendNotification);
    markAgainLabel.setText ("Again:", juce::dontSendNotification);
    view.onMarkAgain = [this] (int index)
    {
        if (! juce::isPositiveAndBelow (index, (int) markWords.size())) return false;
        dropMarkerWords (markWords[(size_t) index]);
        return true;
    };
    for (int e = 1; e <= 5; ++e)
    {
        auto* b = energyButtons.add (new juce::TextButton (juce::String (e)));
        b->setTooltip ("A part marker with energy " + juce::String (e) + " on the nearest bar (key " + juce::String (e) + ").");
        b->onClick = [this, e] { dropMarker (e); };
        b->setMouseClickGrabsKeyboardFocus (false);
        addChildComponent (b);
    }
    view.onMark = [this] (int e) { dropMarker (e); };
    view.onSetTimeSelection = [this] (double a, double b) { lights.getReaper().setTimeSelection (a, b); };
    view.onDrumFlashesAgain = [this] { drumFlashesAgain(); };
    loadDrumSettings();
    view.onAddPart = [this] (double t, const juce::String& words)
    {
        TimelineMarker mark;
        mark.time = t;
        mark.name = words;
        buildPartsFromMarkers (t, { mark });
    };
    songButton.setTooltip (forHost ("Parts from markers: put a REAPER marker where each part starts and name it (\"Intro 1\", \"Verse 2 red\", "
                           "\"Chorus 4 blue white chase\", \"Bridge 3 purple heads sweep\"); the number is the energy (1-5)."));
    songButton.onClick = [this] { showSongMenu(); };
    for (auto* b : { (juce::Component*) &recButton, (juce::Component*) &recMenu, (juce::Component*) &markButton, (juce::Component*) &songButton })
        addAndMakeVisible (b);

    // --- undo
    undoButton.onClick = [this] { view.undo(); };
    redoButton.onClick = [this] { view.redo(); };
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);

    // --- the stage view: docked on the right (drag the bar to resize) or in its own window
    stageButton.setTooltip ("The stage view: next to the timeline, in a window of its own (e.g. on a second screen), or off.");
    // (the app: "Stage" is Stage mode, the screen the set is played from; this is the drawing of the rig)
    if (runningAsApp()) { stageButton.setButtonText ("View"); stageButton.setTitle ("Stage view"); }
    stageButton.onClick = [this] { showStageMenu(); };
    addAndMakeVisible (stageButton);
    divider.onDrag = [this] (int x, bool)
    {
        stageWidth = juce::jlimit (220, std::max (220, getWidth() - 500), getWidth() - 14 - x);
        uiSettings().setValue ("timelineStageWidth", stageWidth);
        resized();
    };
    stageWidth = uiSettings().getIntValue ("timelineStageWidth", 420);
    stageShown = uiSettings().getBoolValue ("timelineStage", true);
    addChildComponent (divider);
    addChildComponent (stage);
    if (uiSettings().getBoolValue ("timelinePopped", uiSettings().getBoolValue ("timelineStagePopped", false)))
    {
        juce::Component::SafePointer<TimelinePage> safe (this);
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->popOut (true); });   // once the editor is on screen
    }

    // --- the timeline's left column: follow, grid, which pads
    followButton.setClickingTogglesState (true);
    followButton.setToggleState (true, juce::dontSendNotification);
    followButton.setTooltip (forHost ("The view follows REAPER's playhead (scrolling away while it plays turns this off)."));
    followButton.onClick = [this] { view.follow = followButton.getToggleState(); };
    followButton.setMouseClickGrabsKeyboardFocus (false);
    view.onFollowChanged = [this] { followButton.setToggleState (view.follow, juce::dontSendNotification); };

    const auto& sizes = gridSizes();
    for (int i = 0; i < (int) sizes.size(); ++i) grid.addItem ("Grid " + juce::String (sizes[(size_t) i].name), i + 1);
    grid.setTooltip ("Grid size: the lines drawn and what clicks snap to (hold Alt for no snapping). Adaptive gets finer as you zoom in.");
    const auto savedGrid = uiSettings().getDoubleValue ("timelineGrid", 0.0);
    int gridIndex = 0;
    for (int i = 0; i < (int) sizes.size(); ++i) if (std::abs (sizes[(size_t) i].qn - savedGrid) < 1.0e-6) gridIndex = i;
    grid.setSelectedItemIndex (gridIndex, juce::dontSendNotification);
    view.setGrid (sizes[(size_t) gridIndex].qn);
    grid.onChange = [this]
    {
        const auto& gs = gridSizes();
        const int i = grid.getSelectedItemIndex();
        if (! juce::isPositiveAndBelow (i, (int) gs.size())) return;
        view.setGrid (gs[(size_t) i].qn);
        uiSettings().setValue ("timelineGrid", gs[(size_t) i].qn);
    };

    padFilterBox.setTooltip ("Which pads have rows: every pad, the ones the set uses, or one group of lights.");
    // the app starts on Used pads (with nothing on any pad yet, that shows them all); a choice made is remembered
    view.padFilter = uiSettings().getValue ("timelinePadFilter", runningAsApp() ? "*used" : "");
    toolHint.setFont (fonts::mono (13.0f));
    toolHint.setColour (juce::Label::textColourId, colours::dim);
    toolHint.setMinimumHorizontalScale (0.8f);
    toolHint.setInterceptsMouseClicks (false, false);
    toolHint.setTitle ("Tool in use");
    addChildComponent (toolHint);
    padFilterBox.onChange = [this]
    {
        const int id = padFilterBox.getSelectedId();
        view.padFilter = id == 1 ? juce::String() : id == 2 ? juce::String ("*used") : shownGroups[id - 3];
        uiSettings().setValue ("timelinePadFilter", view.padFilter);
        view.resized();
        view.repaint();
    };
    for (auto* c : { &grid, &padFilterBox }) c->setMouseClickGrabsKeyboardFocus (false);
    for (auto* c : { (juce::Component*) &followButton, (juce::Component*) &grid, (juce::Component*) &padFilterBox }) addAndMakeVisible (c);
    updatePadFilterBox();

    view.setRowHeight (uiSettings().getIntValue ("timelineRowHeight", 17));
    view.onRowHeightChanged = [this] { uiSettings().setValue ("timelineRowHeight", view.getRowHeight()); };
    view.setAudioHeight (uiSettings().getIntValue ("timelineAudioHeight", TimelineView::defaultAudioHeight));
    view.onAudioHeightChanged = [this] { uiSettings().setValue ("timelineAudioHeight", view.getAudioHeight()); };

    // --- Show mode: the sound as a waveform or a spectrogram (in the toolbar)
    soundBox.addItem ("Sound: waveform", 1);
    soundBox.addItem ("Sound: spectrogram", 2);
    soundBox.setTitle ("How the sound is drawn");
    soundBox.setTooltip ("How the audio tracks are drawn. Waveform: how loud. Spectrogram: which pitches when, low ones at the bottom, "
                         "brighter is louder (a kick is a streak at the bottom, a cymbal one at the top). Taller tracks show more: Alt + scroll.");
    soundBox.setMouseClickGrabsKeyboardFocus (false);
    soundBox.onChange = [this]
    {
        view.setSpectrogram (soundBox.getSelectedId() == 2);
        uiSettings().setValue ("timelineSpectrogram", view.isSpectrogram());
    };
    view.onSpectrogramChanged = [this] { soundBox.setSelectedId (view.isSpectrogram() ? 2 : 1, juce::dontSendNotification); uiSettings().setValue ("timelineSpectrogram", view.isSpectrogram()); };
    view.setSpectrogram (uiSettings().getBoolValue ("timelineSpectrogram", false));
    soundBox.setSelectedId (view.isSpectrogram() ? 2 : 1, juce::dontSendNotification);
    addChildComponent (soundBox);

    // --- what floats over the timeline: the selection bar and messages
    selectionBar.cut.onClick = [this] { view.copySelection(); view.deleteSelection(); };
    selectionBar.copy.onClick = [this] { view.copySelection(); };
    selectionBar.repeat.onClick = [this] { view.repeatSelection(); };
    selectionBar.toRepeats.onClick = [this] { view.copySelectionToRepeats(); };
    selectionBar.alternate.onClick = [this] { view.alternateSelection(); };
    addChildComponent (selectionBar);
    toast.setFont (fonts::mono (13.5f));
    toast.setColour (juce::Label::textColourId, colours::bright);
    toast.setColour (juce::Label::backgroundColourId, colours::panelHi.withAlpha (0.95f));
    toast.setColour (juce::Label::outlineColourId, colours::outline);
    toast.setInterceptsMouseClicks (true, false);
    toast.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    toast.setTooltip ("Click to close.");
    toast.setJustificationType (juce::Justification::centredLeft);
    toast.setMinimumHorizontalScale (1.0f);
    toast.onClick = [this] { toast.setVisible (false); messageStays = false; };
    addChildComponent (toast);

    view.onMessage = [this] (const juce::String& m) { showMessage (m); };
    view.onEdited = [this] { reload(); };
    view.setWantsKeyboardFocus (true);
    // REAPER passes Delete, the arrows and Cmd shortcuts to the timeline while it has the keyboard (Hedron's JUCE
    // patch); what the timeline doesn't use (Space) stays with REAPER
    getProperties().set ("hostKeys", true);
    // REAPER's Undo (Cmd+Z anywhere) took back one of the timeline's changes
    lights.getReaper().onHostUndo = [safe = juce::Component::SafePointer<TimelinePage> (this)] (const juce::String& name, bool redo)
    {
        if (safe == nullptr) return;
        safe->reload();
        safe->showMessage ((redo ? "Redone: " : "Undone: ") + name.fromFirstOccurrenceOf ("Hedron: ", false, false));
    };
    updateTools();
    setShowMode (runningAsApp() && keepsTimelineMode() && uiSettings().getValue ("timelineMode") == "show");
}

void TimelinePage::showRecMenu()
{
    juce::PopupMenu m;
    m.addItem (1, "Loop the part while recording", true, loopRec);
    m.addItem (2, "Quantize the take (Adaptive grid: 16ths)", true, quantizeRec);
    juce::Component::SafePointer<TimelinePage> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&recMenu), [safe] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1) { safe->loopRec = ! safe->loopRec; uiSettings().setValue ("timelineLoopRec", safe->loopRec); }
        if (r == 2) { safe->quantizeRec = ! safe->quantizeRec; uiSettings().setValue ("timelineQuantizeRec", safe->quantizeRec); }
    });
}

void TimelinePage::showSongMenu()
{
    juce::PopupMenu m;
    m.addItem (1, "Parts from markers");
    if (! runningAsApp()) m.addItem (2, "Mark mode (1-5 while playing)", true, view.markMode);   // (the app: the Mark button, next to this menu)
    m.addItem (3, "Name the marks...");
    m.addSeparator();
    m.addItem (4, "Flashes from the drums...");
    m.addItem (5, "Flashes from the drums again (H)", lastDrums.used);
    m.addSeparator();
    m.addItem (6, "Make a starter light show");
    juce::Component::SafePointer<TimelinePage> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&songButton), [safe] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1) safe->buildPartsFromMarkers();
        if (r == 2) safe->markButton.triggerClick();
        if (r == 3) safe->nameTheMarks();
        if (r == 4) safe->showDrumFlashes();
        if (r == 5) safe->drumFlashesAgain();
        if (r == 6) safe->makeStarterShow();
    });
}

namespace
{
    /** The drum a track's name says it is (a stem from the mixer, "Kick (drum stem)", "Snare", "OH L"), -1 when none. */
    int drumKindOfTrack (const juce::String& name)
    {
        const auto n = " " + name.toLowerCase().replaceCharacters ("_-.()", "     ") + " ";
        auto has = [&n] (std::initializer_list<const char*> words) { for (auto* w : words) if (n.contains (w)) return true; return false; };
        if (has ({ "kick", " bd ", "bass drum" })) return (int) DrumKind::Kick;
        if (has ({ "snare", " sn " })) return (int) DrumKind::Snare;
        if (has ({ " tom", "toms" })) return (int) DrumKind::Toms;
        if (has ({ "hat", " hh ", "ride" })) return (int) DrumKind::HiHat;
        if (has ({ "overhead", " oh ", "cymbal", "crash" })) return (int) DrumKind::Crash;
        return -1;
    }

    /** The settings for Flashes from the drums, in a callout under the Song button. */
    struct DrumFlashesPanel : juce::Component
    {
        using Settings = TimelinePage::DrumSettings;

        DrumFlashesPanel (const std::vector<ReaperBridge::AudioTrack>& t, const std::array<juce::String, kNumFlashes>& padNames,
                          const std::array<bool, kNumFlashes>& padUsed, const Settings& last)
            : tracks (t)
        {
            title.setText ("Flashes from the drums", juce::dontSendNotification);
            title.setFont (fonts::mono (15.0f));
            help.setText ("Finds the drum hits in a track and writes them as flash hits: an audio drum stem (the whole song "
                          "works roughly) or programmed MIDI drums. One step to undo.", juce::dontSendNotification);
            help.setFont (fonts::mono (12.0f));
            help.setColour (juce::Label::textColourId, colours::dim);
            help.setJustificationType (juce::Justification::topLeft);
            for (auto* l : { &title, &help }) addAndMakeVisible (l);

            // the track: the last one, else one called drums (MIDI drums first), else the first
            int pick = 0;
            for (int i = 0; i < (int) tracks.size(); ++i)
            {
                const auto& tr = tracks[(size_t) i];
                const juce::String what = tr.midiItems > 0 && tr.audioItems == 0 ? "MIDI" : tr.midiItems > 0 ? "audio + MIDI" : "audio";
                trackBox.addItem (juce::String (tr.index + 1) + "  " + (tr.name.isNotEmpty() ? tr.name : "(no name)") + "   (" + what + ")", i + 1);
                if (last.used && tr.index == last.track) pick = i + 1;
            }
            if (pick == 0)
                for (int i = 0; i < (int) tracks.size() && pick == 0; ++i)
                    if (tracks[(size_t) i].name.containsIgnoreCase ("drum") && ! tracks[(size_t) i].name.containsIgnoreCase ("drum stem")) pick = i + 1;
            trackBox.setSelectedId (pick > 0 ? pick : 1, juce::dontSendNotification);
            trackBox.onChange = [this] { updateSource(); };
            sourceBox.addItem ("its audio", 1);
            sourceBox.addItem ("its MIDI notes", 2);
            sourceBox.onChange = [this] { updateRows(); };

            const juce::StringArray wants[kDrumKinds] = { { "kick" }, { "snare" }, { "big hit", "crash", "blinder" }, { "tom" }, { "hat", "ride", "strobe" } };
            for (int p = 0; p < kNumFlashes; ++p)
                padNameList[(size_t) p] = padUsed[(size_t) p] ? juce::String (p + 1) + "  " + padNames[(size_t) p] : juce::String();
            for (int d = 0; d < kDrumKinds; ++d)
            {
                kindLabels[d].setText (drumKindName ((DrumKind) d), juce::dontSendNotification);
                int chosen = -1;
                for (int p = 0; p < kNumFlashes; ++p)
                {
                    if (! padUsed[(size_t) p]) continue;
                    if (d < 3)   // toms and hats are left out unless you pick them
                        for (const auto& w : wants[d])
                            if (chosen < 0 && padNames[(size_t) p].containsIgnoreCase (w)) chosen = p;
                }
                if (last.used)
                {
                    chosen = last.pads[(size_t) d];
                    if (chosen >= 0) for (int more : last.morePads[(size_t) d]) picked[d].push_back (more);
                }
                if (chosen >= 0) picked[d].insert (picked[d].begin(), chosen);
                padButtons[d].onClick = [this, d] { showPadMenu (d); };
                modeBoxes[d].addItemList ({ "Together", "Alternate", "Random" }, 1);
                modeBoxes[d].setSelectedItemIndex (last.used ? juce::jlimit (0, 2, last.modes[(size_t) d]) : 0, juce::dontSendNotification);
                modeBoxes[d].setTooltip ("With two or more pads: Together flashes them all on every hit, Alternate takes them in turn (A B A B), "
                                         "Random stays on one for a few hits, then switches to another. Alternate and Random start over at each part.");
                modeBoxes[d].onChange = [this] { updateRows(); };
                juce::String notes;
                for (int n : defaultDrumNotes ((DrumKind) d)) notes << n << " ";
                noteEdits[d].setText (last.used && last.notes[(size_t) d].isNotEmpty() ? last.notes[(size_t) d] : notes.trim(), false);
                noteEdits[d].setTooltip ("The MIDI notes that are " + juce::String (drumKindName ((DrumKind) d)).toLowerCase()
                                         + " (General MIDI; change them for drum plugins with another map).");
                for (auto* c : { (juce::Component*) &kindLabels[d], (juce::Component*) &padButtons[d], (juce::Component*) &modeBoxes[d],
                                 (juce::Component*) &noteEdits[d] }) addAndMakeVisible (c);
                // (audio) the drum's own track: a stem recorded from the mixer ("Kick (drum stem)"), else the track above
                fromBoxes[d].addItem ("the track above", 1);
                int own = 1;
                for (int i = 0; i < (int) tracks.size(); ++i)
                {
                    const auto& tr = tracks[(size_t) i];
                    if (tr.audioItems == 0) continue;
                    fromBoxes[d].addItem (tr.name.isNotEmpty() ? tr.name : "Track " + juce::String (tr.index + 1), i + 2);
                    if (last.used && last.kindTrackNames[(size_t) d].isNotEmpty() && tr.name == last.kindTrackNames[(size_t) d]) own = i + 2;
                    else if (own == 1 && last.kindTrackNames[(size_t) d].isEmpty() && drumKindOfTrack (tr.name) == d
                             && tr.index != (last.used ? last.track : -1))
                        own = i + 2;   // (a track named like the drum: its stem)
                }
                fromBoxes[d].setSelectedId (own, juce::dontSendNotification);
                fromBoxes[d].setTooltip ("Where Hedron listens for " + juce::String (drumKindName ((DrumKind) d)).toLowerCase()
                                         + ": the track above (the drums or the whole song), or the drum's own track (a stem recorded from the mixer: "
                                         "every hit on it is this drum).");
                fromBoxes[d].onChange = [this] { updateRows(); };
                addAndMakeVisible (fromBoxes[d]);
            }
            shuffleCount = last.used ? last.shuffle : 0;
            runsBox.addItemList ({ "Short: 1 to 3 hits", "Medium: 2 to 6 hits", "Long: 4 to 12 hits" }, 1);
            runsBox.setSelectedItemIndex (last.used ? juce::jlimit (0, 2, last.runPreset) : 1, juce::dontSendNotification);
            runsBox.setTooltip ("Random: how many hits in a row stay on one pad before it switches. Each run gets its own length in this range.");
            shuffleButton.setTooltip ("Random: another pattern (same settings), and write it.");
            shuffleButton.onClick = [this] { ++shuffleCount; run.onClick(); };
            addAndMakeVisible (shuffleButton);
            refreshPadButtons();
            padsLabel.setText ("Drum            Pads (tick several)", juce::dontSendNotification);
            columnLabel.setText ("MIDI notes / from", juce::dontSendNotification);
            columnLabel.setColour (juce::Label::textColourId, colours::dim);
            columnLabel.setFont (fonts::mono (11.5f));
            addAndMakeVisible (columnLabel);
            padsLabel.setColour (juce::Label::textColourId, colours::dim);
            padsLabel.setFont (fonts::mono (11.5f));

            whichBox.addItemList ({ "All of them", "The louder half", "The loudest quarter" }, 1);
            whichBox.setSelectedItemIndex (! last.used ? 0 : last.share > 0.9f ? 0 : last.share > 0.4f ? 1 : 2, juce::dontSendNotification);
            sensitivity.setRange (0.0, 1.0, 0.05);
            sensitivity.setValue (last.used ? last.sensitivity : 0.5, juce::dontSendNotification);
            sensitivity.setSliderStyle (juce::Slider::LinearHorizontal);
            sensitivity.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            sensitivity.setTooltip ("Right: softer hits count too (audio: quieter hits; MIDI: lower velocities).");

            const double gaps[] = { 0.0, 0.25, 0.5, 1.0, 4.0 };
            gapBox.addItemList ({ "Every hit", "16th note", "8th note", "Beat", "Bar" }, 1);
            gapBox.setSelectedItemIndex (indexOf (gaps, 5, last.used ? last.minGapQN : 0.25), juce::dontSendNotification);
            const double lengths[] = { 0.125, 0.25, 0.5, 1.0, -1.0 };
            lengthBox.addItemList ({ "1/32 (a blink)", "1/16", "1/8", "A beat", "Until the next hit" }, 1);
            lengthBox.setSelectedItemIndex (indexOf (lengths, 5, last.used ? last.lengthQN : 0.25), juce::dontSendNotification);
            const double snaps[] = { kSnapAutomatic, kSnapOff, 0.25, 0.5, 1.0 };
            snapBox.addItemList ({ "Automatic", "Off (as played)", "16ths", "8ths", "Beats" }, 1);
            snapBox.setSelectedItemIndex (indexOf (snaps, 5, last.used ? last.snapQN : kSnapAutomatic), juce::dontSendNotification);
            snapBox.setTooltip ("Automatic: fast runs (double kicks, fills) on 16ths, single hits on 8ths or the beat.");
            nudge.setRange (-100.0, 100.0, 5.0);
            nudge.setValue (last.used ? last.nudgeMs : 0.0, juce::dontSendNotification);
            nudge.setSliderStyle (juce::Slider::LinearHorizontal);
            nudge.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
            nudge.setTextValueSuffix (" ms");
            nudge.setTooltip ("Moves every hit earlier (left) or later: for lights that react a little late, try -20 to -40 ms.");
            whereBox.addItemList ({ "The whole song", "The part at REAPER's cursor", "REAPER's time selection" }, 1);
            whereBox.setSelectedItemIndex (last.used ? last.where : 0, juce::dontSendNotification);
            replace.setToggleState (last.used ? last.replace : true, juce::dontSendNotification);

            const char* names[] = { "Which hits", "Softer hits too", "At most one per", "Hit length", "Snap to", "Nudge", "Random runs", "Where" };
            juce::Component* controls[] = { &whichBox, &sensitivity, &gapBox, &lengthBox, &snapBox, &nudge, &runsBox, &whereBox };
            for (int i = 0; i < 8; ++i)
            {
                optionLabels[i].setText (names[i], juce::dontSendNotification);
                addAndMakeVisible (optionLabels[i]);
                addAndMakeVisible (controls[i]);
            }
            trackLabel.setText ("Track", juce::dontSendNotification);
            for (auto* c : { (juce::Component*) &trackLabel, (juce::Component*) &trackBox, (juce::Component*) &sourceBox, (juce::Component*) &padsLabel,
                             (juce::Component*) &replace, (juce::Component*) &run })
                addAndMakeVisible (c);

            run.onClick = [this, gaps, lengths, snaps]
            {
                Settings st;
                const int i = trackBox.getSelectedId() - 1;
                st.track = juce::isPositiveAndBelow (i, (int) tracks.size()) ? tracks[(size_t) i].index : -1;
                st.trackName = juce::isPositiveAndBelow (i, (int) tracks.size()) ? tracks[(size_t) i].name : juce::String();
                st.midi = sourceBox.getSelectedId() == 2;
                for (int d = 0; d < kDrumKinds; ++d)
                {
                    const bool on = padButtons[d].isEnabled() && ! picked[d].empty();
                    st.pads[(size_t) d] = on ? picked[d].front() : -1;
                    if (on) st.morePads[(size_t) d].assign (picked[d].begin() + 1, picked[d].end());
                    st.modes[(size_t) d] = modeBoxes[d].getSelectedItemIndex();
                    st.notes[(size_t) d] = noteEdits[d].getText().trim();
                    const int from = fromBoxes[d].getSelectedId() - 2;
                    st.kindTracks[(size_t) d] = ! st.midi && juce::isPositiveAndBelow (from, (int) tracks.size()) ? tracks[(size_t) from].index : -1;
                    st.kindTrackNames[(size_t) d] = st.kindTracks[(size_t) d] >= 0 ? tracks[(size_t) from].name : juce::String();
                }
                st.sensitivity = (float) sensitivity.getValue();
                st.share = whichBox.getSelectedItemIndex() == 0 ? 1.0f : whichBox.getSelectedItemIndex() == 1 ? 0.5f : 0.25f;
                st.minGapQN = gaps[std::max (0, gapBox.getSelectedItemIndex())];
                st.lengthQN = lengths[std::max (0, lengthBox.getSelectedItemIndex())];
                st.snapQN = snaps[std::max (0, snapBox.getSelectedItemIndex())];
                st.runPreset = std::max (0, runsBox.getSelectedItemIndex());
                st.shuffle = shuffleCount;
                st.nudgeMs = nudge.getValue();
                st.where = std::max (0, whereBox.getSelectedItemIndex());
                st.replace = replace.getToggleState();
                st.used = true;
                if (onRun) onRun (st);
                if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
            };
            updateSource (last.used ? (last.midi ? 2 : 1) : 0);
            setSize (620, 600);
        }

        /** There's a time selection: Where starts on it, saying which bars. */
        void useSelection (const juce::String& from, const juce::String& to)
        {
            whereBox.changeItemText (3, "REAPER's time selection (bar " + from + " to " + to + ")");
            whereBox.setSelectedItemIndex (2, juce::dontSendNotification);
        }

        static int indexOf (const double* values, int n, double v)
        {
            for (int i = 0; i < n; ++i) if (std::abs (values[i] - v) < 1.0e-6) return i;
            return 1;
        }

        /** A MIDI track reads its notes, an audio track its audio (a track with both: your pick). */
        void updateSource (int want = 0)
        {
            const int i = trackBox.getSelectedId() - 1;
            if (! juce::isPositiveAndBelow (i, (int) tracks.size())) return;
            const auto& tr = tracks[(size_t) i];
            const bool both = tr.audioItems > 0 && tr.midiItems > 0;
            sourceBox.setEnabled (both);
            const int id = both ? (want > 0 ? want : 2) : (tr.midiItems > 0 ? 2 : 1);
            sourceBox.setSelectedId (id, juce::dontSendNotification);
            updateRows();
        }

        void updateRows()
        {
            const bool midi = sourceBox.getSelectedId() == 2;
            bool anyRandom = false;
            for (int d = 0; d < kDrumKinds; ++d)
            {
                // audio finds kicks, snares and crashes in the track above; any drum from its own track
                const bool ownTrack = ! midi && fromBoxes[d].getSelectedId() > 1;
                const bool can = midi || d < 3 || ownTrack;
                padButtons[d].setEnabled (can);
                kindLabels[d].setEnabled (can);
                padButtons[d].setTooltip (can ? "Click to tick the flash pads this drum goes on: one, or several to flash together, alternate or switch at random."
                                              : "Only with MIDI drums, or from the drum's own track (on the right): in a mixed track Hedron finds kicks, snares and crashes.");
                noteEdits[d].setVisible (midi);
                fromBoxes[d].setVisible (! midi);
                modeBoxes[d].setVisible (can && picked[d].size() >= 2);
                if (can && picked[d].size() >= 2 && modeBoxes[d].getSelectedItemIndex() == 2) anyRandom = true;
            }
            runsBox.setEnabled (anyRandom);
            optionLabels[6].setEnabled (anyRandom);
            shuffleButton.setEnabled (anyRandom);
            sensitivity.setTooltip (midi ? "Right: lower velocities count too (0.5 = velocity 55 and up)." : "Right: quieter hits count too.");
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            title.setBounds (r.removeFromTop (22));
            help.setBounds (r.removeFromTop (34));
            {
                auto a = r.removeFromTop (30).reduced (0, 3);
                trackLabel.setBounds (a.removeFromLeft (120));
                sourceBox.setBounds (a.removeFromRight (130));
                a.removeFromRight (6);
                trackBox.setBounds (a);
            }
            r.removeFromTop (4);
            padsLabel.setBounds (r.removeFromTop (16));
            columnLabel.setBounds (padsLabel.getBounds().withLeft (padsLabel.getRight() - 170));
            for (int d = 0; d < kDrumKinds; ++d)
            {
                auto a = r.removeFromTop (28).reduced (0, 2);
                kindLabels[d].setBounds (a.removeFromLeft (120));
                noteEdits[d].setBounds (a.removeFromRight (170));
                fromBoxes[d].setBounds (noteEdits[d].getBounds());
                a.removeFromRight (6);
                modeBoxes[d].setBounds (a.removeFromRight (96));
                a.removeFromRight (6);
                padButtons[d].setBounds (a);
            }
            r.removeFromTop (8);
            juce::Component* controls[] = { &whichBox, &sensitivity, &gapBox, &lengthBox, &snapBox, &nudge, &runsBox, &whereBox };
            for (int i = 0; i < 8; ++i)
            {
                auto a = r.removeFromTop (30).reduced (0, 3);
                optionLabels[i].setBounds (a.removeFromLeft (120));
                controls[i]->setBounds (a);
            }
            r.removeFromTop (4);
            replace.setBounds (r.removeFromTop (26));
            r.removeFromTop (6);
            {
                auto a = r.removeFromTop (30);
                run.setBounds (a.removeFromRight (160));
                a.removeFromRight (8);
                shuffleButton.setBounds (a.removeFromRight (120));
            }
        }

        /** The pads of a drum: a menu with ticks (it stays open for the next tick; the first pad ticked comes first). */
        void showPadMenu (int d)
        {
            juce::PopupMenu m;
            m.addItem (1, "(leave out)", true, picked[d].empty());
            for (int p = 0; p < kNumFlashes; ++p)
                if (padNameList[(size_t) p].isNotEmpty())
                    m.addItem (p + 2, padNameList[(size_t) p], true, std::find (picked[d].begin(), picked[d].end(), p) != picked[d].end());
            juce::Component::SafePointer<DrumFlashesPanel> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&padButtons[d]), [safe, d] (int id)
            {
                if (safe == nullptr || id == 0) return;
                auto& v = safe->picked[d];
                if (id == 1) v.clear();
                else
                {
                    const auto at = std::find (v.begin(), v.end(), id - 2);
                    if (at != v.end()) v.erase (at); else v.push_back (id - 2);
                }
                safe->refreshPadButtons();
                safe->showPadMenu (d);
            });
        }

        void refreshPadButtons()
        {
            for (int d = 0; d < kDrumKinds; ++d)
            {
                juce::StringArray names;
                for (int p : picked[d]) names.add (padNameList[(size_t) p].isNotEmpty() ? padNameList[(size_t) p] : juce::String (p + 1));
                padButtons[d].setButtonText (names.isEmpty() ? "(leave out)" : names.joinIntoString (" + "));
            }
            updateRows();
        }

        std::vector<ReaperBridge::AudioTrack> tracks;
        juce::Label title, help, trackLabel, padsLabel, columnLabel, kindLabels[kDrumKinds], optionLabels[8];
        juce::ComboBox trackBox, sourceBox, modeBoxes[kDrumKinds], whichBox, gapBox, lengthBox, snapBox, runsBox, whereBox;
        juce::TextButton padButtons[kDrumKinds];
        std::vector<int> picked[kDrumKinds];             // the flash pads of each drum, the first one first
        std::array<juce::String, kNumFlashes> padNameList;
        int shuffleCount = 0;
        juce::TextButton shuffleButton { "Shuffle again" };
        juce::ComboBox fromBoxes[kDrumKinds];            // audio: each drum from its own track, or from the track above
        juce::TextEditor noteEdits[kDrumKinds];
        juce::Slider sensitivity, nudge;
        juce::ToggleButton replace { "Replace those pads' old hits there" };
        juce::TextButton run { "Find the hits" };
        std::function<void (const Settings&)> onRun;
    };
}

void TimelinePage::showDrumFlashes()
{
    auto& reaper = lights.getReaper();
    if (! reaper.isConnected()) { showMessage (reaper.problem()); return; }
    const auto tracks = reaper.audioTracks();
    if (tracks.empty()) { showMessage ("No drums in the project yet: put the drum track (audio or MIDI) or the song on a track first."); return; }
    std::array<juce::String, kNumFlashes> names;
    std::array<bool, kNumFlashes> used {};
    lights.readShow ([&] (const Show& s)
    {
        for (int i = 0; i < kNumFlashes && i < (int) s.flashes.size(); ++i)
        {
            names[(size_t) i] = s.flashes[(size_t) i].name;
            used[(size_t) i] = ! s.flashes[(size_t) i].isEmpty();
        }
    });
    double selA = 0.0, selB = 0.0;
    reaper.getTimeSelection (selA, selB);
    auto panel = std::make_unique<DrumFlashesPanel> (tracks, names, used, lastDrums);
    if (selB > selA + 0.05) panel->useSelection (barBeatText (view.getData().grid, selA), barBeatText (view.getData().grid, selB));
    juce::Component::SafePointer<TimelinePage> safe (this);
    panel->onRun = [safe] (const DrumSettings& st)
    {
        // after the callout has gone
        juce::MessageManager::callAsync ([safe, st] { if (safe != nullptr) { safe->lastDrums = st; safe->saveDrumSettings(); safe->flashesFromDrums (st); } });
    };
    juce::CallOutBox::launchAsynchronously (std::move (panel), songButton.getScreenBounds(), nullptr);
}

void TimelinePage::saveDrumSettings()
{
    // kept on this computer, so H works after a restart too
    auto o = std::make_unique<juce::DynamicObject>();
    o->setProperty ("track", lastDrums.track);
    o->setProperty ("trackName", lastDrums.trackName);
    o->setProperty ("midi", lastDrums.midi);
    juce::Array<juce::var> pads, notes;
    for (int d = 0; d < kDrumKinds; ++d) { pads.add (lastDrums.pads[(size_t) d]); notes.add (lastDrums.notes[(size_t) d]); }
    o->setProperty ("pads", pads);
    juce::Array<juce::var> more, modes;
    for (int d = 0; d < kDrumKinds; ++d)
    {
        juce::Array<juce::var> m;
        for (int p : lastDrums.morePads[(size_t) d]) m.add (p);
        more.add (juce::var (m));
        modes.add (lastDrums.modes[(size_t) d]);
    }
    o->setProperty ("morePads", more);
    o->setProperty ("modes", modes);
    o->setProperty ("runs", lastDrums.runPreset);
    o->setProperty ("shuffle", lastDrums.shuffle);
    o->setProperty ("notes", notes);
    juce::Array<juce::var> kindTracks, kindNames;
    for (int d = 0; d < kDrumKinds; ++d) { kindTracks.add (lastDrums.kindTracks[(size_t) d]); kindNames.add (lastDrums.kindTrackNames[(size_t) d]); }
    o->setProperty ("kindTracks", kindTracks);
    o->setProperty ("kindTrackNames", kindNames);
    o->setProperty ("sensitivity", lastDrums.sensitivity);
    o->setProperty ("share", lastDrums.share);
    o->setProperty ("snap", lastDrums.snapQN);
    o->setProperty ("gap", lastDrums.minGapQN);
    o->setProperty ("length", lastDrums.lengthQN);
    o->setProperty ("nudge", lastDrums.nudgeMs);
    o->setProperty ("where", lastDrums.where);
    o->setProperty ("replace", lastDrums.replace);
    uiSettings().setValue ("drumFlashes", juce::JSON::toString (juce::var (o.release()), true));
    uiSettings().saveIfNeeded();
}

void TimelinePage::loadDrumSettings()
{
    const auto v = juce::JSON::parse (uiSettings().getValue ("drumFlashes"));
    if (! v.isObject()) return;
    DrumSettings st;
    st.track = v.getProperty ("track", -1);
    st.trackName = v.getProperty ("trackName", {}).toString();
    st.midi = v.getProperty ("midi", false);
    if (auto* pads = v.getProperty ("pads", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < pads->size(); ++d) st.pads[(size_t) d] = (*pads)[d];
    if (auto* more = v.getProperty ("morePads", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < more->size(); ++d)
            if (auto* m = (*more)[d].getArray()) for (const auto& p : *m) st.morePads[(size_t) d].push_back ((int) p);
    if (auto* modes = v.getProperty ("modes", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < modes->size(); ++d) st.modes[(size_t) d] = juce::jlimit (0, 2, (int) (*modes)[d]);
    st.runPreset = juce::jlimit (0, 2, (int) v.getProperty ("runs", 1));
    st.shuffle = v.getProperty ("shuffle", 0);
    if (auto* notes = v.getProperty ("notes", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < notes->size(); ++d) st.notes[(size_t) d] = (*notes)[d].toString();
    if (auto* kt = v.getProperty ("kindTracks", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < kt->size(); ++d) st.kindTracks[(size_t) d] = (*kt)[d];
    if (auto* kn = v.getProperty ("kindTrackNames", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < kn->size(); ++d) st.kindTrackNames[(size_t) d] = (*kn)[d].toString();
    st.sensitivity = (float) (double) v.getProperty ("sensitivity", 0.5);
    st.share = (float) (double) v.getProperty ("share", 1.0);
    st.snapQN = v.getProperty ("snap", kSnapAutomatic);
    st.minGapQN = v.getProperty ("gap", 0.25);
    st.lengthQN = v.getProperty ("length", 0.25);
    st.nudgeMs = v.getProperty ("nudge", 0.0);
    st.where = v.getProperty ("where", 0);
    st.replace = v.getProperty ("replace", true);
    st.used = true;
    lastDrums = st;
}

void TimelinePage::drumFlashesAgain()
{
    if (! lastDrums.used) { showDrumFlashes(); return; }   // nothing set yet: the settings first
    auto st = lastDrums;
    // the drum track by its name (the project may have changed, or be another one); not there: the settings window
    const auto tracks = lights.getReaper().audioTracks();
    const auto byName = std::find_if (tracks.begin(), tracks.end(), [&] (const ReaperBridge::AudioTrack& t) { return t.name == st.trackName; });
    if (byName != tracks.end()) st.track = byName->index;
    else if (st.trackName.isNotEmpty() || std::none_of (tracks.begin(), tracks.end(), [&] (const ReaperBridge::AudioTrack& t) { return t.index == st.track; }))
    {
        showDrumFlashes();
        return;
    }
    // each drum's own track by its name too; one that isn't there any more: the settings window
    for (int d = 0; d < kDrumKinds; ++d)
    {
        if (st.kindTrackNames[(size_t) d].isEmpty()) continue;
        const auto own = std::find_if (tracks.begin(), tracks.end(), [&] (const ReaperBridge::AudioTrack& t) { return t.name == st.kindTrackNames[(size_t) d]; });
        if (own == tracks.end()) { showDrumFlashes(); return; }
        st.kindTracks[(size_t) d] = own->index;
    }
    double a = 0.0, b = 0.0;
    lights.getReaper().getTimeSelection (a, b);
    if (b > a + 0.05) st.where = 2;          // a time selection: that
    else if (st.where == 2) st.where = 0;    // none (any more): the song
    flashesFromDrums (st);
}

void TimelinePage::flashesFromDrums (const DrumSettings& st)
{
    auto& reaper = lights.getReaper();
    if (! reaper.isConnected()) return;
    reload();
    const auto t = reaper.transport();
    const double at = t.playing ? t.playPosition : t.editCursor;
    double songStart = 0.0, songEnd = 0.0;
    const bool inSong = songSpan (at, songStart, songEnd);
    auto padsOf = [&] (int d) { std::vector<int> v; if (st.pads[(size_t) d] >= 0) { v.push_back (st.pads[(size_t) d]); for (int p : st.morePads[(size_t) d]) v.push_back (p); } return v; };
    if (std::all_of (st.pads.begin(), st.pads.end(), [] (int p) { return p < 0; })) { showMessage ("No pads picked for the drums: nothing written."); return; }

    // where: the song, the part at the cursor, or REAPER's time selection
    double start = songStart, end = songEnd;
    if (st.where == 2)
    {
        reaper.getTimeSelection (start, end);
        if (end <= start + 0.05) { showMessage ("No time selection in REAPER: drag over the ruler there first (or pick another Where)."); return; }
    }
    else if (! inSong) { showMessage ("Put REAPER's cursor in a song (its region, or its item on the Hedron track) first."); return; }
    else if (st.where == 1)
    {
        const auto* b = view.partBlockAtTime (at);
        if (b == nullptr) { showMessage ("No part at REAPER's cursor: pick The whole song, or make the parts first."); return; }
        start = b->start;
        end = b->end;
    }

    // the hits: from the track's audio or its MIDI notes
    std::vector<DrumPick> picks;
    if (st.midi)
    {
        std::vector<DrumNote> notes;
        if (! reaper.readTrackMidi (st.track, start, end, notes)) { showMessage ("Couldn't read that track's MIDI."); return; }
        std::vector<std::vector<int>> perKind;
        for (int d = 0; d < kDrumKinds; ++d) perKind.push_back (parseNoteList (st.notes[(size_t) d].toRawUTF8()));
        for (auto& n : notes) n.time -= start;
        picks = drumsFromMidi (notes, perKind, st.sensitivity);
    }
    else
    {
        constexpr int sr = 22050;
        std::vector<float> audio;
        // the drums that come from the track above (classified there), and the ones from their own track (a stem)
        bool fromAbove = false;
        for (int d = 0; d < kDrumKinds; ++d) fromAbove = fromAbove || (st.pads[(size_t) d] >= 0 && st.kindTracks[(size_t) d] < 0);
        if (fromAbove)
        {
            if (! reaper.readTrackAudio (st.track, start, end, sr, audio)) { showMessage ("Couldn't read that track's audio."); return; }
            for (const auto& p : classifyDrumHits (findDrumHits (audio, sr), st.sensitivity))
                if (st.kindTracks[(size_t) p.kind] < 0) picks.push_back (p);
        }
        for (int d = 0; d < kDrumKinds; ++d)
        {
            if (st.pads[(size_t) d] < 0 || st.kindTracks[(size_t) d] < 0) continue;
            if (! reaper.readTrackAudio (st.kindTracks[(size_t) d], start, end, sr, audio))
            {
                showMessage ("Couldn't read the audio of \"" + st.kindTrackNames[(size_t) d] + "\".");
                return;
            }
            for (const auto& p : hitsOfOneDrum (findDrumHits (audio, sr), (DrumKind) d, st.sensitivity)) picks.push_back (p);
        }
        std::stable_sort (picks.begin(), picks.end(), [] (const DrumPick& a, const DrumPick& b) { return a.time < b.time; });
    }
    keepLoudest (picks, st.share);

    // the song's item on Hedron's track: make one if it has none
    {
        const auto& d0 = view.getData();
        const bool haveItem = std::any_of (d0.items.begin(), d0.items.end(), [&] (const TimelineItem& it) { return it.start < end - 0.05 && it.end > start + 0.05; });
        if (! haveItem && inSong)
        {
            juce::String name = "Song";
            for (const auto& m : d0.markers) if (m.region && std::abs (m.time - songStart) < 1.0e-3) name = m.name;
            if (! reaper.createMidiItem (songStart, songEnd, "Hedron parts - " + name)) { showMessage ("Couldn't make a MIDI item on Hedron's track."); return; }
            reload();
        }
    }
    const auto& data = view.getData();
    int flash0 = 96, channel = 0;
    lights.readShow ([&] (const Show& s) { flash0 = s.midiIn.flashFirstNote; channel = s.midiIn.channel > 0 ? s.midiIn.channel - 1 : 0; });

    DrumFlashSettings fs;
    fs.pads = st.pads;
    fs.morePads = st.morePads;
    for (int d = 0; d < kDrumKinds; ++d) fs.modes[(size_t) d] = (PadMode) st.modes[(size_t) d];
    {
        const int mins[] = { 1, 2, 4 }, maxs[] = { 3, 6, 12 };
        fs.runMin = mins[juce::jlimit (0, 2, st.runPreset)];
        fs.runMax = maxs[juce::jlimit (0, 2, st.runPreset)];
        fs.seed = (unsigned) st.shuffle;
        // Alternate and Random start over at each part of the song
        fs.segmentStarts.push_back (start);
        for (const auto& b : view.getLanes().parts)
            if (b.end > b.start && b.end > start && b.start < end) fs.segmentStarts.push_back (std::max (start, b.start));
        std::sort (fs.segmentStarts.begin(), fs.segmentStarts.end());
    }
    fs.snapQN = st.snapQN;
    fs.minGapQN = st.minGapQN;
    fs.lengthQN = st.lengthQN;
    fs.nudge = st.nudgeMs * 0.001;
    const auto notes = drumPicksToNotes (picks, data.grid, fs, flash0, start, end);

    EditPlan plan;
    plan.name = "Hedron: flashes from the drums";
    auto isOurs = [&] (int pad) { for (int d = 0; d < kDrumKinds; ++d) { const auto v = padsOf (d); if (std::find (v.begin(), v.end(), pad) != v.end()) return true; } return false; };
    if (st.replace)
        for (const auto& h : view.getLanes().hits)
            if (h.start >= start - 1.0e-3 && h.start < end && isOurs (h.pad)) plan.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
    std::array<int, kDrumKinds> counts {};
    for (const auto& n : notes)
    {
        // a hit that's there already (not being replaced) isn't written twice
        if (! st.replace && std::any_of (view.getLanes().hits.begin(), view.getLanes().hits.end(),
                                         [&] (const PadHit& h) { return flash0 + h.pad == n.pitch && std::abs (h.start - n.start) < 1.0e-3; }))
            continue;
        plan.add.push_back (n);
        for (int d = 0; d < kDrumKinds; ++d) { const auto v = padsOf (d); if (std::find (v.begin(), v.end(), n.pitch - flash0) != v.end()) { ++counts[(size_t) d]; break; } }
    }
    if (plan.add.empty() && plan.remove.empty()) { showMessage ("No drum hits found there: try another track, Softer hits too, or All of them."); return; }
    int skipped = 0;
    if (! reaper.applyEdit (plan, channel, &skipped)) { showMessage ("Couldn't write the hits: " + reaper.problem()); return; }
    reload();
    juce::StringArray parts;
    for (int d = 0; d < kDrumKinds; ++d)
        if (st.pads[(size_t) d] >= 0) parts.add (juce::String (counts[(size_t) d]) + " " + juce::String (drumKindName ((DrumKind) d)).toLowerCase());
    showMessage (parts.joinIntoString (", ") + " written as flashes"
                 + (plan.remove.empty() ? juce::String() : " (" + juce::String ((int) plan.remove.size()) + " old hits replaced)")
                 + (skipped > 0 ? ", " + juce::String (skipped) + " outside the song's item left out" : juce::String())
                 + ". Z takes them back.");
}

void TimelinePage::showStageMenu()
{
    juce::PopupMenu m;
    const bool docked = stageShown && stageWindow == nullptr;
    m.addItem (1, "Next to the timeline", true, docked);
    m.addItem (2, "In its own window", true, stageWindow != nullptr);
    m.addItem (3, "Off", true, ! stageShown && stageWindow == nullptr);
    juce::Component::SafePointer<TimelinePage> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&stageButton), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 1) { safe->popOut (false); safe->showStage (true); }
        if (r == 2) { safe->stageShown = true; safe->popOut (true); }
        if (r == 3) { safe->popOut (false); safe->showStage (false); }
    });
}

TimelinePage::~TimelinePage()
{
    alive->store (false);
    appStarterShow() = nullptr;
    lights.getReaper().onHostUndo = nullptr;
    if (view.recording)
    {
        lights.setRecordingPresses (false);
        if (loopChanged) lights.getReaper().setLoop (oldLoopStart, oldLoopEnd, oldRepeat);
    }
    if (stageWindow != nullptr) stageWindow->clearContentComponent();   // the view is ours, not the window's
    stageWindow = nullptr;
    uiSettings().saveIfNeeded();
}

TimelinePage::StageWindow::StageWindow (juce::Component& content, std::function<void()> closed)
    : juce::DocumentWindow ("Hedron stage", colours::bg, juce::DocumentWindow::closeButton | juce::DocumentWindow::maximiseButton),
      onClose (std::move (closed))
{
    setUsingNativeTitleBar (true);
    setContentNonOwned (&content, false);
    setResizable (true, false);
    setResizeLimits (320, 180, 4000, 3000);
    const auto saved = juce::Rectangle<int>::fromString (uiSettings().getValue ("timelineStageWindow"));
    if (! saved.isEmpty() && juce::Desktop::getInstance().getDisplays().getDisplayForRect (saved) != nullptr)
        setBounds (saved);
    else
        centreWithSize (800, 460);
}

void TimelinePage::showStage (bool shown)
{
    stageShown = shown;
    uiSettings().setValue ("timelineStage", shown);
    stageButton.setToggleState (shown || stageWindow != nullptr, juce::dontSendNotification);
    resized();
}

void TimelinePage::popOut (bool out)
{
    if (out && stageWindow == nullptr)
    {
        removeChildComponent (&stage);
        juce::Component::SafePointer<TimelinePage> safe (this);
        stageWindow = std::make_unique<StageWindow> (stage, [safe]
        {
            // closing the window docks the view back (after the click that closed it is done)
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->popOut (false); });
        });
        stage.setVisible (true);
        stageWindow->setVisible (true);
        stageWindow->toFront (true);
    }
    else if (! out && stageWindow != nullptr)
    {
        uiSettings().setValue ("timelineStageWindow", stageWindow->getBounds().toString());
        stageWindow->clearContentComponent();
        stageWindow = nullptr;
        addChildComponent (stage);
    }
    uiSettings().setValue ("timelinePopped", stageWindow != nullptr);
    uiSettings().saveIfNeeded();
    stageButton.setToggleState (stageShown || stageWindow != nullptr, juce::dontSendNotification);
    resized();
}

bool TimelinePage::songSpan (double at, double& start, double& end) const
{
    const auto& data = view.getData();
    start = end = -1.0;
    for (const auto& m : data.markers)
        if (m.region && at >= m.time && at < m.end) { start = m.time; end = m.end; }
    if (start >= 0.0) return true;
    for (const auto& it : data.items)
        if (at >= it.start && at < it.end) { start = it.start; end = it.end; }
    return start >= 0.0;
}

std::vector<juce::String> TimelinePage::songMarkWords (double start, double end) const
{
    std::vector<const TimelineMarker*> marks;
    for (const auto& m : view.getData().markers)
        if (! m.region && ! m.name.startsWith ("!") && m.name.trim().isNotEmpty() && m.time >= start - 1.0e-3 && m.time < end)
            marks.push_back (&m);
    std::sort (marks.begin(), marks.end(), [] (auto* a, auto* b) { return a->time < b->time; });
    std::vector<juce::String> words;
    std::vector<juce::String> keys;
    for (auto* m : marks)
    {
        const auto key = parsePartMarker (m->name).key();
        if (std::find (keys.begin(), keys.end(), key) != keys.end()) continue;
        keys.push_back (key);
        words.push_back (m->name);
    }
    return words;
}

void TimelinePage::updateMarkRow()
{
    std::vector<juce::String> words;
    if (view.markMode)
    {
        const auto t = lights.getReaper().transport();
        double start = 0.0, end = 0.0;
        if (songSpan (t.playing ? t.playPosition : t.editCursor, start, end)) words = songMarkWords (start, end);
    }
    markAgainLabel.setVisible (view.markMode && ! words.empty());
    if (words == markWords && againButtons.size() == (int) words.size()) return;
    markWords = words;
    againButtons.clear();
    for (int i = 0; i < (int) words.size() && i < 26; ++i)
    {
        const auto letter = juce::String::charToString ((juce::juce_wchar) ('A' + i));
        auto* b = againButtons.add (new juce::TextButton (letter + "  " + words[(size_t) i]));
        b->setTooltip ("This part again, on the nearest bar (key " + letter + "): a marker \"" + words[(size_t) i] + "\".");
        b->setMouseClickGrabsKeyboardFocus (false);
        b->onClick = [this, i] { if (juce::isPositiveAndBelow (i, (int) markWords.size())) dropMarkerWords (markWords[(size_t) i]); };
        addAndMakeVisible (b);
    }
    resized();
}

void TimelinePage::dropMarker (int energy)
{
    auto& reaper = lights.getReaper();
    if (! reaper.isConnected()) return;
    const auto t = reaper.transport();
    const double at = t.playing ? t.playPosition : t.editCursor;
    const auto& data = view.getData();

    // the nearest bar: part changes are on bars, and you press a little late (or early)
    double where = at;
    if (! data.grid.empty())
    {
        const double a = barAtOrBefore (data.grid, at), b = barAfter (data.grid, at);
        where = (b > at && b - at < at - a) ? b : a;
    }

    // the song it's in: a new part gets the next letter after the parts marked so far
    double songStart = 0.0, songEnd = 1.0e12;
    if (! songSpan (where, songStart, songEnd)) { songStart = 0.0; songEnd = 1.0e12; }
    int number = 0;
    EditPlan plan;
    for (const auto& m : data.markers)
    {
        if (m.region) continue;
        number = std::max (number, m.number);
        if (std::abs (m.time - where) < 0.05) plan.removeMarkers.push_back (m);   // pressed again on the same bar: the new energy
    }
    auto words = songMarkWords (songStart, songEnd);
    if (! plan.removeMarkers.empty())
        words.erase (std::remove (words.begin(), words.end(), plan.removeMarkers.front().name), words.end());
    auto letter = (juce::juce_wchar) ('A' + std::min (25, (int) words.size()));
    auto taken = [&] (juce::juce_wchar l)
    {
        const auto prefix = "Part " + juce::String::charToString (l) + " ";
        return std::any_of (words.begin(), words.end(), [&] (const juce::String& w) { return w.startsWith (prefix); });
    };
    while (letter < 'Z' && taken (letter)) ++letter;
    TimelineMarker mark;
    mark.time = where;
    mark.number = number + 1;
    mark.name = "Part " + juce::String::charToString (letter) + " " + juce::String (energy);
    if (! plan.removeMarkers.empty())
    {
        // same bar again: keep its name, change the energy
        auto old = parsePartMarker (plan.removeMarkers.front().name);
        mark.name = (old.name.isNotEmpty() ? old.name + " " : juce::String()) + juce::String (energy);
        mark.number = plan.removeMarkers.front().number;
    }
    plan.addMarkers.push_back (mark);
    plan.name = "Hedron: marker " + mark.name;
    int channel = 0;
    lights.readShow ([&] (const Show& s) { channel = s.midiIn.channel > 0 ? s.midiIn.channel - 1 : 0; });
    reaper.applyEdit (plan, channel);
    reload();
    updateMarkRow();
    showMessage ("Marker \"" + mark.name + "\" at bar " + barBeatText (data.grid, where) + ".");
}

void TimelinePage::dropMarkerWords (const juce::String& words)
{
    auto& reaper = lights.getReaper();
    if (! reaper.isConnected()) return;
    const auto t = reaper.transport();
    const double at = t.playing ? t.playPosition : t.editCursor;
    const auto& data = view.getData();
    double where = at;
    if (! data.grid.empty())
    {
        const double a = barAtOrBefore (data.grid, at), b = barAfter (data.grid, at);
        where = (b > at && b - at < at - a) ? b : a;
    }
    int number = 0;
    EditPlan plan;
    for (const auto& m : data.markers)
    {
        if (m.region) continue;
        number = std::max (number, m.number);
        if (std::abs (m.time - where) < 0.05 && ! m.name.startsWith ("!")) plan.markers.push_back (renameMarker (m, words));
    }
    if (plan.markers.empty())
    {
        TimelineMarker mark;
        mark.time = where;
        mark.number = number + 1;
        mark.name = words;
        plan.addMarkers.push_back (mark);
    }
    plan.name = "Hedron: marker " + words;
    int channel = 0;
    lights.readShow ([&] (const Show& s) { channel = s.midiIn.channel > 0 ? s.midiIn.channel - 1 : 0; });
    reaper.applyEdit (plan, channel);
    reload();
    showMessage ("Marker \"" + words + "\" (again) at bar " + barBeatText (data.grid, where) + ".");
}

/** Name the marks: a part's words per row (A, B, ...), in a list that scrolls, over the timeline. */
struct TimelinePage::NameMarksPanel : juce::Component
{
    NameMarksPanel (std::vector<juce::String> words, std::vector<int> counts)
    {
        title.setText ("Name the marks", juce::dontSendNotification);
        title.setFont (fonts::display (20.0f));
        title.setColour (juce::Label::textColourId, colours::bright);
        help.setText ("Give each part its words: a name, 1-5 for how loud, colours and movement if you like (\"Chorus 4 blue chase\"). "
                      "Every marker of that part gets the new words.", juce::dontSendNotification);
        help.setFont (fonts::mono (13.0f));
        help.setColour (juce::Label::textColourId, colours::dim);
        help.setJustificationType (juce::Justification::topLeft);
        help.setMinimumHorizontalScale (1.0f);
        for (auto* c : { (juce::Component*) &title, (juce::Component*) &help, (juce::Component*) &viewport }) addAndMakeVisible (c);
        viewport.setViewedComponent (&list, false);
        viewport.setScrollBarsShown (true, false);
        for (size_t i = 0; i < words.size(); ++i)
        {
            auto* l = labels.add (new juce::Label());
            const int c = i < counts.size() ? counts[i] : 1;
            styleSectionLabel (*l, juce::String::charToString ((juce::juce_wchar) ('A' + (int) i)) + "   " + juce::String (c) + (c == 1 ? " time" : " times"));
            auto* e = edits.add (new juce::TextEditor());
            e->setText (words[i], false);
            e->setFont (fonts::mono (14.0f));
            e->onReturnKey = [this, i]
            {
                if (i + 1 < (size_t) edits.size()) { edits[(int) i + 1]->grabKeyboardFocus(); edits[(int) i + 1]->selectAll(); }
                else finish (1);
            };
            e->onEscapeKey = [this] { finish (0); };
            list.addAndMakeVisible (l);
            list.addAndMakeVisible (e);
        }
        make.setButtonText ("Rename and make the parts");
        rename.setButtonText ("Just rename");
        cancel.setButtonText ("Cancel");
        make.onClick = [this] { finish (1); };
        rename.onClick = [this] { finish (2); };
        cancel.onClick = [this] { finish (0); };
        for (auto* b : { &make, &rename, &cancel }) addAndMakeVisible (b);
        setWantsKeyboardFocus (true);
    }

    void focusFirst()
    {
        if (! edits.isEmpty()) { edits[0]->grabKeyboardFocus(); edits[0]->selectAll(); }
    }

    void finish (int result)
    {
        if (done) return;
        done = true;
        std::vector<juce::String> out;
        for (auto* e : edits) out.push_back (e->getText());
        if (onDone) onDone (result, out);
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.isKeyCode (juce::KeyPress::escapeKey)) { finish (0); return true; }
        return true;   // nothing behind it gets the keys while it's open
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.55f));   // the timeline behind, dimmed
        paintPanel (g, box);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! box.contains (e.getPosition())) finish (0);   // a click outside: cancel
    }

    void resized() override
    {
        const int rowH = 58;
        const int want = 150 + (int) edits.size() * rowH;
        box = getLocalBounds().withSizeKeepingCentre (juce::jmin (760, getWidth() - 60), juce::jmin (want, getHeight() - 40));
        auto r = box.reduced (18, 14);
        title.setBounds (r.removeFromTop (28));
        help.setBounds (r.removeFromTop (44));
        r.removeFromTop (6);
        auto buttons = r.removeFromBottom (34);
        cancel.setBounds (buttons.removeFromRight (110).reduced (3, 0));
        rename.setBounds (buttons.removeFromRight (140).reduced (3, 0));
        make.setBounds (buttons.removeFromRight (230).reduced (3, 0));
        r.removeFromBottom (10);
        viewport.setBounds (r);
        const int w = r.getWidth() - viewport.getScrollBarThickness() - 6;
        list.setSize (w, (int) edits.size() * rowH);
        for (int i = 0; i < edits.size(); ++i)
        {
            labels[i]->setBounds (0, i * rowH, w, 20);
            edits[i]->setBounds (0, i * rowH + 22, w, 28);
        }
    }

    std::function<void (int result, std::vector<juce::String> words)> onDone;   // 1 rename and make, 2 rename, 0 cancel

private:
    juce::Label title, help;
    juce::Viewport viewport;
    juce::Component list;
    juce::OwnedArray<juce::Label> labels;
    juce::OwnedArray<juce::TextEditor> edits;
    juce::TextButton make, rename, cancel;
    juce::Rectangle<int> box;
    bool done = false;
};

void TimelinePage::nameTheMarks()
{
    auto& reaper = lights.getReaper();
    if (! reaper.isConnected()) { showMessage (reaper.problem()); return; }
    reload();
    const auto t = reaper.transport();
    const double at = t.playing ? t.playPosition : t.editCursor;
    double start = 0.0, end = 0.0;
    if (! songSpan (at, start, end)) { showMessage ("Put REAPER's cursor in a song (its region, or its item on the Hedron track) first."); return; }
    const auto words = songMarkWords (start, end);
    if (words.empty()) { showMessage ("No markers in this song yet: press Mark and play it, pressing 1-5 where parts start."); return; }

    int times[26] = {};
    for (const auto& m : view.getData().markers)
        if (! m.region && m.time >= start - 1.0e-3 && m.time < end)
            for (int i = 0; i < (int) words.size() && i < 26; ++i)
                if (parsePartMarker (m.name).key() == parsePartMarker (words[(size_t) i]).key()) ++times[i];

    const int n = std::min (26, (int) words.size());
    std::vector<int> counts (times, times + n);
    auto panel = std::make_unique<NameMarksPanel> (std::vector<juce::String> (words.begin(), words.begin() + n), counts);
    juce::Component::SafePointer<TimelinePage> safe (this);
    panel->onDone = [safe, words, n, start, end, at] (int result, std::vector<juce::String> named)
    {
        if (safe == nullptr) return;
        auto& page = *safe;
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->namePanel = nullptr; });
        if (result == 0) return;
        EditPlan plan;
        plan.name = "Hedron: name the marks";
        for (int i = 0; i < n && i < (int) named.size(); ++i)
        {
            const auto now = named[(size_t) i].trim();
            if (now.isEmpty() || now == words[(size_t) i]) continue;
            const auto key = parsePartMarker (words[(size_t) i]).key();
            for (const auto& m : page.view.getData().markers)
                if (! m.region && m.time >= start - 1.0e-3 && m.time < end && parsePartMarker (m.name).key() == key)
                    plan.markers.push_back (renameMarker (m, now));
        }
        int channel = 0;
        page.lights.readShow ([&] (const Show& sh) { channel = sh.midiIn.channel > 0 ? sh.midiIn.channel - 1 : 0; });
        if (! plan.isEmpty()) page.lights.getReaper().applyEdit (plan, channel);
        page.reload();
        page.updateMarkRow();
        if (result == 1) page.buildPartsFromMarkers (at);
        else page.showMessage (plan.isEmpty() ? juce::String ("Nothing renamed.")
                                              : juce::String ((int) plan.markers.size()) + " markers renamed. Song > Parts from markers makes the parts from them.");
    };
    namePanel = std::move (panel);
    addAndMakeVisible (*namePanel);
    namePanel->setBounds (getLocalBounds());
    namePanel->focusFirst();
}

void TimelinePage::buildPartsFromMarkers (double atTime, std::vector<TimelineMarker> extra, const StarterParts* starter)
{
    auto& reaper = lights.getReaper();
    if (! reaper.isConnected()) { showMessage (reaper.problem()); return; }
    reload();
    const auto transport = reaper.transport();
    const double at = atTime >= 0.0 ? atTime : (transport.playing ? transport.playPosition : transport.editCursor);

    // the song: the region REAPER's cursor is in, else the Hedron item there
    const auto data = view.getData();
    double start = -1.0, end = -1.0;
    juce::String regionName;
    for (const auto& m : data.markers)
        if (m.region && at >= m.time && at < m.end) { start = m.time; end = m.end; regionName = m.name; }
    // the song's item: with a region, the item that starts in it (a neighbour's item that runs a little into the
    // region is the other song's); without one, the item under the cursor
    int itemIndex = -1;
    if (start >= 0.0)
    {
        double best = 0.0;
        for (int i = 0; i < (int) data.items.size(); ++i)
        {
            const auto& it = data.items[(size_t) i];
            const double overlap = std::min (end, it.end) - std::max (start, it.start);
            const bool startsIn = it.start >= start - 1.0 && it.start < end - 1.0;
            if ((startsIn || overlap > 0.5 * (it.end - it.start)) && overlap > best) { best = overlap; itemIndex = i; }
        }
    }
    else
    {
        for (int i = 0; i < (int) data.items.size(); ++i)
            if (at >= data.items[(size_t) i].start && at < data.items[(size_t) i].end) itemIndex = i;
        if (itemIndex >= 0) { start = data.items[(size_t) itemIndex].start; end = data.items[(size_t) itemIndex].end; }
    }
    if (start < 0.0 && atTime >= 0.0)
    {
        // a part added where there's no region and no item: the song is the stretch between the songs around it
        start = 0.0;
        end = std::max (reaper.projectLength(), at + 60.0);
        for (const auto& it : data.items)
        {
            if (it.end <= at + 1.0e-6) start = std::max (start, it.end);
            else if (it.start > at) end = std::min (end, it.start);
        }
        for (const auto& m : data.markers)
            if (m.region)
            {
                if (m.end <= at + 1.0e-6) start = std::max (start, m.end);
                else if (m.time > at) end = std::min (end, m.time);
            }
        if (end - start < 1.0) end = start + 60.0;
    }
    if (start < 0.0) { showMessage ("Put REAPER's cursor in a song (its region, or its item on the Hedron track) first."); return; }

    // its markers (REAPER's action markers, "!...", aren't parts)
    struct Mark { double time; juce::String text; };
    std::vector<Mark> marks;
    // (a starter light show: they make way for its own)
    EditPlan markerEdits;
    for (const auto& m : data.markers)
        if (! m.region && m.time >= start - 1.0e-3 && m.time < end && ! m.name.startsWith ("!") && m.name.trim().isNotEmpty())
        {
            if (starter != nullptr) markerEdits.removeMarkers.push_back (m);
            else marks.push_back ({ m.time, m.name });
        }
    // markers to put in first (a part added by hand): one already at that time gets the new words
    {
        int number = 0;
        for (const auto& m : data.markers) if (! m.region) number = std::max (number, m.number);
        for (auto e : extra)
        {
            const auto there = starter != nullptr ? data.markers.end()
                                                  : std::find_if (data.markers.begin(), data.markers.end(), [&] (const TimelineMarker& m)
                                                                  { return ! m.region && ! m.name.startsWith ("!") && std::abs (m.time - e.time) < 0.05; });
            if (there != data.markers.end())
            {
                if (there->name != e.name) markerEdits.markers.push_back (renameMarker (*there, e.name));
                for (auto& mk : marks) if (std::abs (mk.time - there->time) < 1.0e-6) mk.text = e.name;
            }
            else
            {
                e.number = ++number;
                markerEdits.addMarkers.push_back (e);
                marks.push_back ({ e.time, e.name });
            }
        }
    }
    std::sort (marks.begin(), marks.end(), [] (const Mark& a, const Mark& b) { return a.time < b.time; });
    if (marks.empty())
    {
        showMessage ("No markers in this song: put one where each part starts and name it (\"Intro 1\", \"Chorus 4 blue chase\"), then press again.");
        return;
    }

    // the same words are the same part
    std::vector<PartRequest> distinct;
    std::vector<int> partOf;
    for (const auto& m : marks)
    {
        auto r = parsePartMarker (m.text);
        int idx = -1;
        for (int i = 0; i < (int) distinct.size(); ++i) if (distinct[(size_t) i].key() == r.key()) idx = i;
        if (idx < 0) { idx = (int) distinct.size(); distinct.push_back (r); }
        partOf.push_back (idx);
    }

    int song = -1, firstNote = 0, flash0 = 96, songCC = 23, channel = 0;
    juce::String songName = regionName;
    std::vector<AutoPart> plan;
    SongPalette palette;          // the song's colours: as set, or as the markers name them
    bool paletteFromWords = false;
    std::vector<Song> oldSongs;
    lights.readShow ([&] (const Show& s)
    {
        firstNote = s.midiIn.firstNote;
        flash0 = s.midiIn.flashFirstNote;
        songCC = s.midiIn.songCC;
        channel = s.midiIn.channel > 0 ? s.midiIn.channel - 1 : 0;
        // the song named like the region wins over what the item's notes say
        for (int i = 0; i < (int) s.songs.size(); ++i)
            if (regionName.isNotEmpty() && s.songs[(size_t) i].name.equalsIgnoreCase (regionName.trim())) song = i;
        if (song < 0 && itemIndex >= 0) song = songOfItem (data.items[(size_t) itemIndex], s);
        if (song >= 0) songName = s.songs[(size_t) song].name;
        if (songName.isEmpty()) songName = "New song";
        std::vector<int> times (distinct.size(), 0);   // how often each part comes (the strobe budget)
        for (int i : partOf) ++times[(size_t) i];
        // "palette <name>" in a marker sets it; a colour word on the first part does when the song has none yet
        if (song >= 0) palette = s.songs[(size_t) song].palette;
        const bool named = std::any_of (distinct.begin(), distinct.end(), [] (const PartRequest& r) { return r.palette.isNotEmpty(); });
        if (const auto* fromWords = paletteFromMarkers (distinct); fromWords != nullptr && (named || ! palette.isSet()))
        {
            paletteFromWords = ! palette.sameColours (*fromWords);
            palette = *fromWords;
        }
        plan = planParts (s, distinct, songName, times, palette.isSet() ? &palette : nullptr);
        oldSongs = s.songs;
    });
    if (flash0 >= 0 && firstNote + (int) distinct.size() > flash0)
    {
        showMessage ("Too many different parts (" + juce::String (distinct.size()) + "): their notes would run into the flash pads.");
        return;
    }

    // part names: what's left of the marker, made unique
    juce::StringArray labels;
    for (int i = 0; i < (int) plan.size(); ++i)
    {
        // the marker's name words; a marker of only light words ("Build 3") is called by them, without the energy
        auto label = plan[(size_t) i].request.name;
        if (label.isEmpty())
        {
            juce::StringArray words;
            for (const auto& w : juce::StringArray::fromTokens (plan[(size_t) i].request.text, " ,;/+", ""))
                if (w.isNotEmpty() && ! w.containsOnly ("0123456789")) words.add (w);
            label = words.joinIntoString (" ");
            if (label.isNotEmpty()) label = label.substring (0, 1).toUpperCase() + label.substring (1);
            if (label.length() > 24) label = {};
        }
        if (label.isEmpty()) label = "Part " + juce::String (i + 1);
        auto unique = label;
        for (int n = 2; labels.contains (unique); ++n) unique = label + " " + juce::String (n);
        labels.add (unique);
    }

    // the show: made looks into My looks (the same name reuses its slot), and the song's parts
    std::map<int, Preset> oldPresets;
    int madeCount = 0, songIndex = song;
    bool full = false;
    int recycled = 0, keptCount = 0;
    lights.editShow ([&] (Show& s)
    {
        if (songIndex < 0) { s.songs.push_back ({ songName, {}, -1 }); songIndex = (int) s.songs.size() - 1; }

        // looks in use (by the other songs, the pads, and the parts made here): the rest of the automatic ones can go
        auto inUse = looksInUse (s, songIndex);
        for (const auto& p : plan) if (p.preset >= 0) inUse.insert (p.preset);
        // parts kept from before (by name) keep their look
        std::map<juce::String, int> kept;
        std::map<juce::String, SongPart> fadesByHand;   // parts whose fades were set by hand keep them
        for (const auto& old : s.songs[(size_t) songIndex].parts)
        {
            if (old.keep) { kept[old.label.toLowerCase()] = old.preset; inUse.insert (old.preset); }
            if (old.fadeByHand) fadesByHand[old.label.toLowerCase()] = old;
        }

        std::vector<SongPart> parts;
        for (int i = 0; i < (int) plan.size(); ++i)
        {
            auto& p = plan[(size_t) i];
            int look = p.preset;
            const auto keptIt = kept.find (labels[i].toLowerCase());
            if (keptIt != kept.end()) { look = keptIt->second; ++keptCount; }
            else if (look < 0)
            {
                // the same made look again, an empty slot, or one of the automatic looks nothing uses any more
                look = slotForMadeLook (s, p.spec.name, inUse);
                if (look >= 0 && ! s.presets[(size_t) look].isEmpty() && ! (s.presets[(size_t) look].autoMade && s.presets[(size_t) look].name == p.spec.name))
                    ++recycled;
                if (look < 0) { full = true; look = 0; }
                else
                {
                    if (! oldPresets.count (look)) oldPresets[look] = s.presets[(size_t) look];
                    s.presets[(size_t) look] = s.renderSpec (p.spec);
                    s.presets[(size_t) look].autoMade = true;
                    inUse.insert (look);
                    ++madeCount;
                }
            }
            SongPart part;
            part.label = labels[i];
            part.preset = look;
            part.keep = keptIt != kept.end();
            // its fade in, fade out and ramp: as set by hand before, else from its words and energy
            if (const auto byHand = fadesByHand.find (labels[i].toLowerCase()); byHand != fadesByHand.end())
                part.copyFades (byHand->second);
            else
                defaultPartFades (p.request, p.energy, part);
            for (size_t m = 0; m < marks.size(); ++m) if (partOf[m] == i) { part.seconds = marks[m].time; break; }
            parts.push_back (part);
        }
        s.songs[(size_t) songIndex].parts = parts;
        if (palette.isSet()) s.songs[(size_t) songIndex].palette = palette;
    });
    std::vector<Song> newSongs;
    std::map<int, Preset> newPresets;
    lights.readShow ([&] (const Show& s)
    {
        newSongs = s.songs;
        for (const auto& [k, old] : oldPresets) newPresets[k] = s.presets[(size_t) k];
    });

    // the song's item: make one if it has none
    if (itemIndex < 0)
    {
        if (! reaper.createMidiItem (start, end, "Hedron parts - " + songName)) { showMessage ("Couldn't make a MIDI item on Hedron's track."); return; }
        reload();
        const auto& d = view.getData();
        for (int i = 0; i < (int) d.items.size(); ++i)
            if (std::abs (d.items[(size_t) i].start - start) < 1.0e-3) itemIndex = i;
        if (itemIndex < 0) { showMessage ("Couldn't find the new MIDI item."); return; }
    }
    const auto item = view.getData().items[(size_t) itemIndex];

    // the part notes: the old ones (with their song and program changes) out, one per marker in
    EditPlan edit = markerEdits;
    edit.name = "Hedron: parts from markers (" + songName + ")";
    for (const auto& n : item.notes)
        if (n.pitch >= firstNote && (flash0 < 0 || n.pitch < flash0))
        {
            edit.remove.push_back ({ n.start, n.end, n.pitch });
            for (const auto& e : item.ccs)
                if (std::abs (e.time - n.start) < 2.0e-3 && (e.status == 0xC0 || (e.status == 0xB0 && e.number == songCC)))
                    edit.removeEvents.push_back ({ e.time, e.status, e.number, e.value });
        }
    for (size_t m = 0; m < marks.size(); ++m)
    {
        const double t = m == 0 ? item.start : marks[m].time;   // the first part starts with the song
        auto add = addPartChange (t, firstNote + partOf[m], songIndex, songCC);
        edit.add.insert (edit.add.end(), add.add.begin(), add.add.end());
        edit.addEvents.insert (edit.addEvents.end(), add.addEvents.begin(), add.addEvents.end());
    }

    if (starter != nullptr)
    {
        edit.name = "Hedron: starter light show (" + songName + ")";
        edit.add.insert (edit.add.end(), starter->flashes.add.begin(), starter->flashes.add.end());
        edit.remove.insert (edit.remove.end(), starter->flashes.remove.begin(), starter->flashes.remove.end());
    }

    auto setShow = [this] (std::vector<Song> songs, std::map<int, Preset> presets)
    {
        lights.editShow ([songs, presets] (Show& s)
        {
            s.songs = songs;
            for (const auto& [k, p] : presets) if (juce::isPositiveAndBelow (k, (int) s.presets.size())) s.presets[(size_t) k] = p;
        });
    };
    reaper.applyEdit (edit, channel, nullptr,
                      [setShow, oldSongs, oldPresets] { setShow (oldSongs, oldPresets); },
                      [setShow, newSongs, newPresets] { setShow (newSongs, newPresets); });
    reload();
    if (! transport.playing)
        for (size_t m = 0; m < marks.size(); ++m)
            if (marks[m].time <= at + 1.0e-6 && (m + 1 == marks.size() || marks[m + 1].time > at)) lights.goToPart (songIndex, partOf[m]);

    juce::String msg;
    if (starter != nullptr)
    {
        // what it found, what it made of it
        msg << songName << ": found " << starter->sections.size() << (starter->sections.size() == 1 ? " section: " : " sections: ")
            << starter->sections.joinIntoString (", ") << ". " << (int) distinct.size() << (distinct.size() == 1 ? " part" : " parts")
            << " with their looks";
        if (starter->snares + starter->bigHits > 0)
            msg << ", " << starter->snares << " snare and " << starter->bigHits << " big-hit flashes from the drums";
        else if (starter->drumTrack && starter->padsMissing)
            msg << " (no Snare or Big hit flash pad for the drums)";
        else if (! starter->drumTrack)
            msg << " (no drum track: no flashes)";
        msg << ". Double-click a part to change its look; Z takes it all back.";
        if (full) msg << " My looks is full: some parts got look A1 (free some My looks).";
        showMessage (msg);
        return;
    }
    msg << songName << ": " << (int) distinct.size() << (distinct.size() == 1 ? " part" : " parts") << " from " << (int) marks.size()
        << " markers, " << (int) (distinct.size() - (size_t) madeCount - (size_t) keptCount) << " looks from the library, " << madeCount << " made to order"
        << (keptCount > 0 ? ", " + juce::String (keptCount) + " kept." : juce::String ("."));
    if (paletteFromWords) msg << " Colours: " << palette.name << " (from the markers).";
    else if (palette.isSet()) msg << " In its colours: " << palette.name << ".";
    if (recycled > 0) msg << " (" << recycled << " unused automatic looks made room.)";
    if (full) msg << " My looks is full: some parts got look A1 (free some My looks).";
    msg << " Double-click a part to change its look.";
    showMessage (msg);
}

namespace
{
    /** Does a track's (or clip's) name say it's drums: "Drums", "drum stem", "Kick (drum stem)", "OH L", "Schlagzeug". */
    bool saysDrums (const juce::String& name)
    {
        for (auto w : juce::StringArray::fromTokens (name.toLowerCase(), " _-.()[],;:/+0123456789", ""))
        {
            if (w.startsWith ("drum") || w.startsWith ("schlagzeug")) return true;
            for (auto* x : { "kick", "snare", "toms", "tom", "overhead", "overheads", "oh", "hihat", "cymbals", "kit" })
                if (w == x) return true;
        }
        return false;
    }

    /** The flash pad called like this (the factory pads: "Snare", "Big hit"); -1 when the show has none. */
    int padCalled (const Show& s, const juce::String& name)
    {
        for (int i = 0; i < kNumFlashes && i < (int) s.flashes.size(); ++i)
            if (! s.flashes[(size_t) i].isEmpty() && s.flashes[(size_t) i].name.trim().equalsIgnoreCase (name)) return i;
        for (int i = 0; i < kNumFlashes && i < (int) s.flashes.size(); ++i)
        {
            const auto n = s.flashes[(size_t) i].name.toLowerCase();
            if (! s.flashes[(size_t) i].isEmpty() && n.contains (name.toLowerCase()) && ! n.contains ("fade")) return i;
        }
        return -1;
    }
}

void TimelinePage::makeStarterShow (double atTime, StarterFrom from)
{
    auto& reaper = lights.getReaper();
    if (! reaper.isConnected()) { showMessage (reaper.problem()); return; }
    if (starterBusy) { showMessage ("Still listening to the song: a moment..."); return; }
    reload();
    const auto transport = reaper.transport();
    const double at = atTime >= 0.0 ? atTime : (transport.playing ? transport.playPosition : transport.editCursor);
    double start = 0.0, end = 0.0;
    if (! songSpan (at, start, end)) { showMessage ("Put REAPER's cursor in a song (its region, or its item on the Hedron track) first."); return; }
    const auto& data = view.getData();
    juce::String songName = "the song";
    for (const auto& m : data.markers) if (m.region && std::abs (m.time - start) < 1.0e-3) songName = m.name;

    // what the song has already: parts, part markers. Replaced only when the user says so
    int partMarks = 0, parts = 0;
    for (const auto& m : data.markers)
        if (! m.region && m.time >= start - 1.0e-3 && m.time < end && ! m.name.startsWith ("!") && m.name.trim().isNotEmpty()) ++partMarks;
    lights.readShow ([&] (const Show& s)
    {
        for (const auto& sg : s.songs) if (sg.name.equalsIgnoreCase (songName.trim())) parts = std::max (parts, (int) sg.parts.size());
        for (const auto& it : data.items)
            if (it.start < end - 0.05 && it.end > start + 0.05)
                if (const int song = songOfItem (it, s); juce::isPositiveAndBelow (song, (int) s.songs.size())) parts = std::max (parts, (int) s.songs[(size_t) song].parts.size());
    });
    const bool replacing = parts > 0 || partMarks > 0;
    if (replacing && from == StarterFrom::NewSong) return;
    if (replacing && from == StarterFrom::Menu)
    {
        juce::String what;
        if (parts > 0) what << parts << (parts == 1 ? " part" : " parts");
        if (partMarks > 0) what << (what.isEmpty() ? "" : " and ") << partMarks << (partMarks == 1 ? " marker" : " markers");
        auto* w = new juce::AlertWindow ("Replace the light show?",
                                         songName + " has " + what + " already. A starter light show replaces its markers and parts with the ones "
                                         "Hedron finds in the audio (and its snare and big-hit flashes). Z takes it back.",
                                         juce::MessageBoxIconType::QuestionIcon, this);
        w->addButton ("Replace", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TimelinePage> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, at] (int result)
        {
            if (safe != nullptr && result == 1) safe->makeStarterShow (at, StarterFrom::Confirmed);
        }), true);
        return;
    }

    // the song's audio: its original if it has one, else the backing tracks (and the drums with them); the drums
    // on their own as well, from tracks (or, in the app, files) that say they're drums. Not the click, cues, samples
    std::vector<int> mixTracks, originalTracks, drumTracks;
    auto* app = reaper.appHost();
    for (const auto& t : reaper.audioTracks())
    {
        if (t.audioItems == 0) continue;
        auto role = app::guessRole (t.name);
        auto words = t.name;
        if (app != nullptr)
        {
            const auto& set = app->document().get();
            if (! juce::isPositiveAndBelow (t.index, (int) set.tracks.size())) continue;
            const auto& st = set.tracks[(size_t) t.index];
            role = st.role;
            bool inSong = false;
            for (const auto& c : st.clips)
                if (! c.muted && c.position < end && c.position + c.length > start)
                {
                    inSong = true;
                    words << " " << c.name << " " << juce::File (set.resolve (c.file)).getFileNameWithoutExtension();   // (not its folders)
                }
            if (! inSong) continue;
        }
        if (role == Role::Click || role == Role::Cues || role == Role::Samples) continue;
        if (saysDrums (words)) drumTracks.push_back (t.index);
        else if (role == Role::Original) originalTracks.push_back (t.index);
        else mixTracks.push_back (t.index);
    }
    if (originalTracks.empty()) mixTracks.insert (mixTracks.end(), drumTracks.begin(), drumTracks.end());
    else mixTracks = originalTracks;
    if (mixTracks.empty()) { showMessage ("No audio in " + songName + " to listen to: put the song (its backing track or the original) on a track first."); return; }

    constexpr int sr = 22050;
    auto in = std::make_shared<SectionAudio>();
    in->sampleRate = sr;
    auto readInto = [&] (const std::vector<int>& tracks, std::vector<float>& sum)
    {
        std::vector<float> audio;
        for (int t : tracks)
        {
            if (! reaper.readTrackAudio (t, start, end, sr, audio)) continue;
            if (sum.size() < audio.size()) sum.resize (audio.size(), 0.0f);
            for (size_t i = 0; i < audio.size(); ++i) sum[i] += audio[i];
        }
    };
    readInto (mixTracks, in->mix);
    readInto (drumTracks, in->drums);
    // the song's bars (seconds from its start), the last one up to its end
    {
        std::vector<GridLine> lines;
        for (const auto& l : data.grid) if (l.time >= start - 1.0e-6 && l.time < end) lines.push_back (l);
        int beats = 0;
        for (const auto& l : lines) { if (l.beat == 0 && beats > 0) break; if (l.beat == 0 || beats > 0) ++beats; }
        in->beatsPerBar = std::max (1, beats);
        for (const auto& l : lines) if (l.beat == 0) in->bars.push_back (l.time - start);
        // past the grid REAPER gave (it covers the items): bars of the last bar's length
        const double barLen = in->bars.size() >= 2 ? in->bars.back() - in->bars[in->bars.size() - 2] : 0.0;
        if (barLen > 0.1) while (in->bars.back() + barLen < end - start + 1.0e-6) in->bars.push_back (in->bars.back() + barLen);
        if (! in->bars.empty() && in->bars.back() < end - start - 1.0e-3) in->bars.push_back (end - start);
    }
    if (in->bars.size() < 9) { showMessage (songName + " is too short for a starter light show: it needs 8 bars of music or more."); return; }

    starterBusy = true;
    showMessage ("Listening to " + songName + "...");
    juce::Component::SafePointer<TimelinePage> safe (this);
    const bool drumTrack = ! drumTracks.empty();
    juce::Thread::launch ([in, aliveFlag = alive, safe, at, start, end, from, drumTrack, songName]
    {
        auto found = std::make_shared<SectionAnalysis> (findSongSections (*in, [aliveFlag] { return ! aliveFlag->load(); }));
        auto picks = std::make_shared<std::vector<DrumPick>>();
        if (drumTrack && ! found->cancelled) *picks = starterDrumPicks (*found, *in);
        juce::MessageManager::callAsync ([in, found, picks, safe, at, start, end, from, drumTrack, songName]
        {
            if (safe == nullptr) return;
            auto& page = *safe;
            page.starterBusy = false;
            if (found->cancelled) return;
            if (found->firstSoundBar < 0 || found->lastSoundBar - found->firstSoundBar + 1 < 8)
            {
                page.showMessage (songName + " is too short (or too quiet) for a starter light show: it needs 8 bars of music or more.");
                return;
            }
            page.reload();
            // the markers, on the song's bars
            std::vector<TimelineMarker> markers;
            StarterParts starter;
            starter.drumTrack = drumTrack;
            for (const auto& [bar, words] : starterMarkers (*found))
            {
                TimelineMarker m;
                m.time = m.end = start + in->bars[(size_t) bar];
                m.name = words;
                markers.push_back (m);
                if (words != "End dark") starter.sections.add (words.upToFirstOccurrenceOf (" ", false, false));
            }
            // the flashes: snares and big hits, on the show's Snare and Big hit pads
            int snarePad = -1, bigPad = -1, flash0 = 96;
            page.lights.readShow ([&] (const Show& s) { snarePad = padCalled (s, "Snare"); bigPad = padCalled (s, "Big hit"); flash0 = s.midiIn.flashFirstNote; });
            starter.padsMissing = snarePad < 0 && bigPad < 0;
            if (! picks->empty() && ! starter.padsMissing && flash0 >= 0)
            {
                DrumFlashSettings fs;
                fs.pads[(size_t) DrumKind::Snare] = snarePad;
                fs.pads[(size_t) DrumKind::Crash] = bigPad;
                starter.flashes.add = drumPicksToNotes (*picks, page.view.getData().grid, fs, flash0, start, end);
                for (const auto& n : starter.flashes.add) (n.pitch == flash0 + snarePad ? starter.snares : starter.bigHits) += 1;
                // the song's old hits on those pads make way
                for (const auto& h : page.view.getLanes().hits)
                    if (h.start >= start - 1.0e-3 && h.start < end && (h.pad == snarePad || h.pad == bigPad))
                        starter.flashes.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
            }
            page.buildPartsFromMarkers (at, markers, &starter);
            // right after + Song: show what was made
            if (from == StarterFrom::NewSong && page.onShowMe) page.onShowMe();
        });
    });
}

void TimelinePage::startRecording()
{
    auto& reaper = lights.getReaper();
    if (! reaper.isConnected()) { recButton.setToggleState (false, juce::dontSendNotification); return; }
    const auto t = reaper.transport();
    take.clear();
    recordFrom = t.playing ? t.playPosition : t.editCursor;
    loopChanged = false;
    if (loopRec)
        if (auto* b = view.partBlockAtTime (recordFrom + 1.0e-6))
        {
            reaper.getLoop (oldLoopStart, oldLoopEnd, oldRepeat);
            reaper.setLoop (b->start, b->end, true);
            loopChanged = true;
            recordFrom = b->start;
        }
    lights.setRecordingPresses (true);
    view.recording = true;
    wasPlaying = t.playing;
    if (! t.playing)
    {
        // a bar to count in
        const auto& grid = view.getData().grid;
        const double bar = barAtOrBefore (grid, recordFrom - 1.0e-3);
        reaper.seek (bar < recordFrom - 1.0e-3 ? bar : std::max (0.0, recordFrom - 2.0));
        reaper.play();
    }
    showMessage ("Recording from bar " + barBeatText (view.getData().grid, recordFrom) + ": play the pads. Rec again, or stop REAPER, to write the take.");
}

void TimelinePage::stopRecording()
{
    if (! view.recording) return;
    auto& reaper = lights.getReaper();
    lights.setRecordingPresses (false);
    lights.popLivePresses (take);
    std::stable_sort (take.begin(), take.end(), [] (const LivePress& a, const LivePress& b) { return a.time < b.time; });
    view.recording = false;
    recButton.setToggleState (false, juce::dontSendNotification);
    if (reaper.transport().playing) reaper.stop();
    if (loopChanged) reaper.setLoop (oldLoopStart, oldLoopEnd, oldRepeat);
    loopChanged = false;

    auto hits = takeToHits (take, view.getData().grid, view.recordGrid(), quantizeRec, view.getLanes().hits, recordFrom);
    holdToDownbeats (hits, view.getData().grid, view.getPadDownbeats());
    view.setTakeGhost ({});
    take.clear();
    if (hits.empty()) { showMessage ("Nothing recorded."); return; }
    view.commitTake (hits);
    showMessage ("Recorded " + juce::String (hits.size()) + (hits.size() == 1 ? " hit." : " hits.") + " Undo takes the whole take back.");
}

void TimelinePage::updatePadFilterBox()
{
    juce::StringArray names;
    for (const auto& g : view.getPadGroups()) names.add (g.name);
    if (names == shownGroups && padFilterBox.getNumItems() > 0) return;
    shownGroups = names;
    padFilterBox.clear (juce::dontSendNotification);
    padFilterBox.addItem ("All pads", 1);
    padFilterBox.addItem ("Used pads", 2);
    padFilterBox.addSeparator();
    for (int i = 0; i < names.size(); ++i) padFilterBox.addItem (names[i], i + 3);
    const auto f = view.padFilter;
    const int id = f.isEmpty() ? 1 : f == "*used" ? 2 : (names.contains (f) ? names.indexOf (f) + 3 : 1);
    if (id == 1) view.padFilter = {};
    padFilterBox.setSelectedId (id, juce::dontSendNotification);
}

void TimelinePage::setShowMode (bool show)
{
    if (! runningAsApp()) show = false;
    if (keepsTimelineMode()) uiSettings().setValue ("timelineMode", show ? "show" : "lights");
    (show ? showModeButton : lightsModeButton).setToggleState (true, juce::dontSendNotification);
    if (show && view.markMode) { markButton.setToggleState (false, juce::dontSendNotification); markButton.onClick(); }
    view.setShowMode (show);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &paintTool, &linkButton, &recButton, &recMenu, &markButton, &padFilterBox })
        c->setVisible (! show);
    soundBox.setVisible (show);
    updateTools();
    resized();
    view.repaint();
}

void TimelinePage::updateTools()
{
    const auto t = view.getTool();
    selectTool.setToggleState (t == TimelineView::Tool::Select, juce::dontSendNotification);
    drawTool.setToggleState (t == TimelineView::Tool::Draw, juce::dontSendNotification);
    paintTool.setToggleState (t == TimelineView::Tool::Paint, juce::dontSendNotification);
    eraseTool.setToggleState (t == TimelineView::Tool::Erase, juce::dontSendNotification);
    patternBox.setVisible (t == TimelineView::Tool::Paint && ! view.isShowMode());   // only Paint uses it
    const bool show = view.isShowMode();
    toolHint.setText (t == TimelineView::Tool::Select ? "Select: click one, or drag a box around several"
                      : t == TimelineView::Tool::Paint ? "Paint: drag along a row for a run of hits"
                      : t == TimelineView::Tool::Erase ? "Erase: click or drag over what should go"
                      : show ? "Draw: click a row to add a change" : "Draw: click a row to add a hit, drag for a longer one",
                      juce::dontSendNotification);
}

void TimelinePage::showMessage (const juce::String& text)
{
    if (onMessageShown) onMessageShown (text);
    const auto m = forHost (text);
    // a note at the bottom of the timeline: it fades after a while (longer notes stay longer); warnings and notes
    // that say what to do next stay until clicked away
    const bool warning = m.containsIgnoreCase ("couldn't") || m.containsIgnoreCase ("can't") || m.containsIgnoreCase ("no room")
                         || m.containsIgnoreCase ("too many") || m.containsIgnoreCase ("first") || m.containsIgnoreCase ("needs")
                         || m.startsWithIgnoreCase ("no ") || m.containsIgnoreCase ("is full");
    const bool nextStep = m.contains ("Parts from markers") || m.containsIgnoreCase ("press ");
    messageStays = warning || nextStep;
    toast.setText (messageStays ? m + "   [x]" : m, juce::dontSendNotification);
    toast.setAlpha (1.0f);
    toast.setVisible (true);
    messageUntil = juce::Time::getMillisecondCounterHiRes() * 0.001 + juce::jlimit (5.0, 15.0, 3.0 + 0.06 * m.length());
    placeOverlays();
}

void TimelinePage::reload()
{
    TimelineData data;
    auto& reaper = lights.getReaper();
    connected = reaper.read (data);
    const auto was = problem;
    problem = connected ? juce::String() : reaper.problem();
    if (problem.isNotEmpty() && problem != was) showMessage (problem);

    TimelineLanes lanes;
    std::vector<juce::Colour> partColours;
    std::array<juce::String, kNumFlashes> names;
    std::array<juce::Colour, kNumFlashes> padColours;
    std::array<bool, kNumFlashes> defined {}, bump {}, latch {}, downbeat {};
    int flash0 = 96, channel = 0;
    lights.readShow ([&] (const Show& s)
    {
        flash0 = s.midiIn.flashFirstNote;
        channel = s.midiIn.channel > 0 ? s.midiIn.channel - 1 : 0;
        lanes = buildLanes (data, s);
        for (const auto& b : lanes.parts) partColours.push_back (lookColour (s, b.preset));
        if (connected) lights.timelineHits = (int) lanes.hits.size();
        for (int i = 0; i < kNumFlashes && i < (int) s.flashes.size(); ++i)
        {
            const auto& f = s.flashes[(size_t) i];
            names[(size_t) i] = f.name;
            defined[(size_t) i] = ! f.isEmpty();
            bump[(size_t) i] = f.bump;
            latch[(size_t) i] = f.latch;
            downbeat[(size_t) i] = f.toDownbeat && ! f.isEmpty();
            if (f.isEmpty()) padColours[(size_t) i] = juce::Colours::transparentBlack;
            else if (f.part == FlashPart::Position || f.part == FlashPart::Beam) padColours[(size_t) i] = colours::accent;
            else padColours[(size_t) i] = lookColour (s, f.preset, f.fixtures);
        }
    });
    std::vector<PadGroup> groups;
    lights.readShow ([&] (const Show& s) { groups = padGroups (s); });
    view.setPadGroups (std::move (groups));
    updatePadFilterBox();
    view.setPadInfo (names, padColours, defined, bump);
    view.setNoteInfo (flash0, channel, latch);
    view.setPadDownbeats (downbeat);
    view.setData (std::move (data), std::move (lanes), std::move (partColours));

    // the app's Show lanes: a lane per MIDI track, and the count-ins
    if (auto* host = runningAsApp() ? reaper.appHost() : nullptr)
    {
        const auto& set = host->document().get();
        std::vector<TimelineView::MidiLane> midi;
        for (int i = 0; i < (int) set.tracks.size(); ++i)
        {
            const auto& t = set.tracks[(size_t) i];
            if (t.kind != SetTrack::Kind::Midi) continue;
            TimelineView::MidiLane lane;
            lane.track = i;
            lane.trackName = t.name;
            lane.name = app::midiLaneName (t.name);
            lane.device = t.midiDevice;
            lane.channel = t.midiChannel;
            lane.playOffset = t.playOffset;
            lane.muted = t.muted;
            lane.model = app::helixModel (t.name, t.midiDevice);
            lane.changes = app::allMidiChanges (t);
            midi.push_back (std::move (lane));
        }
        view.setMidiLanes (std::move (midi));
        std::vector<TimelineView::CountInBlock> counts;
        for (const auto& c : set.countIns)
        {
            TimelineView::CountInBlock b;
            b.count = c;
            b.beats = countInBeatTimes (set.tempo, c);
            int num = 4, den = 4;
            set.tempo.timeSigAt (c.time + 1.0e-6, num, den);
            b.end = set.tempo.qnToTime (set.tempo.timeToQN (c.time) + c.beats * 4.0 / juce::jmax (1, den));
            b.label = app::countInLabel (c);
            counts.push_back (std::move (b));
        }
        view.setCountIns (std::move (counts));
        view.setSpokenWords (set.spokenWords);
        std::vector<TimelineView::AudioLane> audio;
        for (int i = 0; i < (int) set.tracks.size(); ++i)
        {
            const auto& t = set.tracks[(size_t) i];
            if (t.kind != SetTrack::Kind::Audio || t.clips.empty()) continue;
            TimelineView::AudioLane lane;
            lane.track = i;
            lane.name = t.name;
            lane.role = t.ownOutputs ? juce::String ("own outputs") : juce::String (roleName (t.role));
            for (const auto& c : t.clips)
                lane.clips.push_back ({ c, set.resolve (c.file), c.name.isNotEmpty() ? c.name : set.resolve (c.file).getFileNameWithoutExtension() });
            audio.push_back (std::move (lane));
        }
        view.setAudioLanes (std::move (audio));
    }
    updateTitle();
}

void TimelinePage::updateTitle()
{
    int item = view.currentItem();
    juce::String text = "Timeline";
    // past the end of the last item: the region the playhead is in names the song (a song without an item yet)
    const double ph = view.getPlayhead();
    const auto& d = view.getData();
    if (item < 0 || ph >= d.items[(size_t) item].end - 1.0e-6)
        for (const auto& m : d.markers)
            if (m.region && ph >= m.time && ph < m.end && m.name.trim().isNotEmpty()) { text << ": " << m.name.trim(); item = -1; break; }
    if (item >= 0)
    {
        const auto& lanes = view.getLanes();
        const int song = item < (int) lanes.itemSong.size() ? lanes.itemSong[(size_t) item] : -1;
        juce::String songName;
        lights.readShow ([&] (const Show& s) { if (juce::isPositiveAndBelow (song, (int) s.songs.size())) songName = s.songs[(size_t) song].name; });
        text << ": " << (songName.isNotEmpty() ? songName : view.getData().items[(size_t) item].name);
    }
    if (title.getText() != ("> " + text.toUpperCase()))
        styleHeading (title, text);
}

void TimelinePage::tick (const DmxFrame& frame)
{
    if (stage.isShowing()) stage.setFrame (frame);
    if (stageWindow != nullptr && stageWindow->isVisible())
        uiSettings().setValue ("timelineStageWindow", stageWindow->getBounds().toString());
    if (! isShowing()) return;

    auto& reaper = lights.getReaper();
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const int change = reaper.changeCount();
    const int patch = lights.getPatchVersion();
    // re-read when REAPER's project changed, the show changed, or every couple of seconds to be safe
    if (change != lastChange || patch != lastPatch || now - lastRead > 2.0)
    {
        lastChange = change;
        lastPatch = patch;
        lastRead = now;
        reload();
    }
    if (view.recording)
    {
        // the take so far; REAPER stopping ends it
        const auto t = reaper.transport();
        lights.popLivePresses (take);
        auto sorted = take;
        std::stable_sort (sorted.begin(), sorted.end(), [] (const LivePress& a, const LivePress& b) { return a.time < b.time; });
        auto ghost = takeToHits (sorted, view.getData().grid, view.recordGrid(), quantizeRec, view.getLanes().hits, recordFrom);
        holdToDownbeats (ghost, view.getData().grid, view.getPadDownbeats());
        view.setTakeGhost (ghost);
        if (t.playing) wasPlaying = true;
        else if (wasPlaying) stopRecording();
    }
    undoButton.setEnabled (reaper.isConnected());
    redoButton.setEnabled (reaper.isConnected());
    // the note fades over its last second (REAPER problems stay)
    if (toast.isVisible() && problem.isEmpty() && ! messageStays)
    {
        const double left = messageUntil - now;
        if (left <= 0.0) toast.setVisible (false);
        else if (left < 1.0) toast.setAlpha ((float) left);
    }
    placeOverlays();
    if (connected)
    {
        const auto t = reaper.transport();
        view.setTransport (t.playPosition, t.editCursor, t.playing);
        double selA = 0.0, selB = 0.0;
        reaper.getTimeSelection (selA, selB);
        view.setTimeSelection (selA, selB);
        updateTitle();
        if (view.markMode) updateMarkRow();   // the song's marks, as the playhead moves into another song
    }
}

void TimelinePage::resized()
{
    if (namePanel != nullptr) namePanel->setBounds (getLocalBounds());
    auto r = getLocalBounds().reduced (14, 10);
    auto bar = r.removeFromTop (36);
    auto slot = [&bar] (juce::Component& c, int w, bool right = false) { c.setBounds ((right ? bar.removeFromRight (w) : bar.removeFromLeft (w)).reduced (2, 2)); };

    // the app says the song and the bar in the bar along the bottom: no title here, the modes come first
    const bool app = runningAsApp();
    title.setVisible (! app);
    if (! app) title.setBounds (bar.removeFromLeft (std::min (260, bar.getWidth() / 4)));
    if (runningAsApp())
    {
        lightsModeButton.setBounds (bar.removeFromLeft (66).reduced (0, 4));
        showModeButton.setBounds (bar.removeFromLeft (60).reduced (0, 4));
        bar.removeFromLeft (12);
    }
    for (auto* b : { &selectTool, &drawTool, &paintTool, &eraseTool }) if (b->isVisible()) slot (*b, 38);
    if (patternBox.isVisible()) { bar.removeFromLeft (4); patternBox.setBounds (bar.removeFromLeft (180).reduced (2, 4)); }
    bar.removeFromLeft (8);
    if (linkButton.isVisible()) slot (linkButton, 38);
    if (soundBox.isVisible()) { soundBox.setBounds (bar.removeFromLeft (196).reduced (2, 4)); bar.removeFromLeft (4); }
    const int hintLeft = bar.getX() + 10;

    slot (stageButton, 86, true);
    bar.removeFromRight (10);
    slot (redoButton, 38, true);
    slot (undoButton, 38, true);
    bar.removeFromRight (10);
    slot (songButton, 82, true);
    if (! view.isShowMode())
    {
        slot (markButton, 60, true);
        bar.removeFromRight (6);
        slot (recMenu, 22, true);
        slot (recButton, 38, true);
    }

    // the tool in use, in words (the icons alone don't say), where the row has room
    toolHint.setBounds (juce::Rectangle<int>::leftTopRightBottom (hintLeft, bar.getY(), bar.getRight() - 8, bar.getBottom()).reduced (0, 6));
    toolHint.setVisible (app && toolHint.getWidth() > 220);
    if (view.markMode)
    {
        // the Mark row: a new part (energy 1-5), or one the song has again
        auto row = r.removeFromTop (32).reduced (0, 2);
        markNewLabel.setBounds (row.removeFromLeft (150));
        for (auto* b : energyButtons) b->setBounds (row.removeFromLeft (32).reduced (2, 0));
        row.removeFromLeft (14);
        markAgainLabel.setBounds (row.removeFromLeft (60));
        for (auto* b : againButtons)
        {
            const int w = juce::jlimit (60, 170, juce::roundToInt (juce::GlyphArrangement::getStringWidth (b->getLookAndFeel().getTextButtonFont (*b, 28), b->getButtonText())) + 22);
            if (row.getWidth() < w) { b->setVisible (false); continue; }
            b->setVisible (true);
            b->setBounds (row.removeFromLeft (w).reduced (2, 0));
        }
    }
    r.removeFromTop (6);
    const bool docked = stageShown && stageWindow == nullptr;
    divider.setVisible (docked);
    if (stageWindow == nullptr) stage.setVisible (docked);
    if (docked)
    {
        const int w = juce::jlimit (220, std::max (220, r.getWidth() - 500), stageWidth);
        stage.setBounds (r.removeFromRight (w));
        divider.setBounds (r.removeFromRight (10));
    }
    view.setBounds (r);

    // in the timeline's left column: follow and the grid by the ruler, which pads above the pad names
    const auto v = view.getBounds();
    followButton.setBounds (v.getX() + (app ? 6 : 112), v.getY() + 3, 72, 17);
    grid.setBounds (v.getX() + 6, v.getY() + 21, TimelineView::labelWidth - 12, 17);
    padFilterBox.setBounds (v.getX() + 6, v.getY() + TimelineView::rulerHeight + TimelineView::partsHeight + 4,
                            TimelineView::labelWidth - 12, TimelineView::padsBarHeight - 8);
    placeOverlays();
}

void TimelinePage::placeOverlays()
{
    const auto v = view.getBounds();
    const int left = v.getX() + TimelineView::labelWidth;

    // the note, at the bottom of the timeline
    if (toast.isVisible())
    {
        // long notes wrap onto more lines instead of being cut off
        const int room = std::max (160, v.getRight() - left - 20);
        const int textW = juce::roundToInt (juce::GlyphArrangement::getStringWidth (toast.getFont(), toast.getText())) + 28;
        const int w = std::min (room, textW);
        const int lines = juce::jlimit (1, 4, (textW + room - 1) / room + (textW > room ? 1 : 0));
        const int h = 10 + lines * 18;
        toast.setBounds (left + 10, v.getBottom() - 10 - h, std::max (120, w), h);
    }

    // the selection bar, just above the selected hits (below them when there's no room)
    const auto sel = view.selectionBounds();
    const bool show = view.selectionCount() > 0 && ! view.isBusy() && ! sel.isEmpty();
    selectionBar.setVisible (show);
    if (show)
    {
        selectionBar.setCount (view.selectionCount());
        const int w = 530, h = 30;
        int x = juce::jlimit (left + 4, std::max (left + 4, v.getRight() - w - 4), v.getX() + sel.getCentreX() - w / 2);
        int y = v.getY() + sel.getY() - h - 6;
        if (y < v.getY() + TimelineView::rulerHeight + TimelineView::partsHeight) y = v.getY() + sel.getBottom() + 6;
        selectionBar.setBounds (x, y, w, h);
    }
}

void TimelinePage::paint (juce::Graphics&) {}

} // namespace sl::ui
