#include "TubeLightsStage.h"
#include "PluginProcessor.h"

namespace sl::tube::lights
{

void StagePick::pick (int i, const juce::ModifierKeys& mods)
{
    if (mods.isShiftDown() || mods.isCommandDown())
    {
        if (picked (i)) sel.erase (std::find (sel.begin(), sel.end(), i)); else sel.push_back (i);
    }
    else sel = { i };
}

void StagePick::prune (int count)
{
    sel.erase (std::remove_if (sel.begin(), sel.end(), [count] (int i) { return ! juce::isPositiveAndBelow (i, count); }), sel.end());
}

void StagePick::draw (Ui& u, Frontend& front, int sx, int sy, int sw, int sh, const Opts& o)
{
    auto& s = u.s; const auto& c = u.c;
    auto& processor = front.processor;
    struct L { juce::String name, address; float x, y; };
    const auto lights = processor.readShow ([] (const Show& show)
    {
        std::vector<L> out;
        for (const auto& f : show.fixtures) out.push_back ({ f.name, f.addressText(), f.x, f.y });
        return out;
    });
    prune ((int) lights.size());

    // the floor: a click picks nothing, a box drawn picks what is in it
    auto& bg = u.region (o.prefix + "map", sx, sy, sw, sh);
    bg.tip = "The stage: click a light to pick it, Shift-click for more, or draw a box around lights";
    bg.down = [this] (const Pointer& m, const juce::ModifierKeys& mods)
    {
        banding = true; bandX0 = bandX1 = m.x; bandY0 = bandY1 = m.y;
        bandFrom = (mods.isShiftDown() || mods.isCommandDown()) ? sel : std::vector<int>();
        sel = bandFrom;
    };
    bg.drag = [this, &processor, sx, sy, sw, sh] (const Pointer& m, const juce::ModifierKeys&)
    {
        bandX1 = m.x; bandY1 = m.y;
        auto now = bandFrom;
        const int x0 = juce::jmin (bandX0, bandX1), x1 = juce::jmax (bandX0, bandX1), y0 = juce::jmin (bandY0, bandY1), y1 = juce::jmax (bandY0, bandY1);
        processor.readShow ([&] (const Show& show)
        {
            for (int i = 0; i < (int) show.fixtures.size(); ++i)
            {
                const int lx = X (sx, sw, show.fixtures[(size_t) i].x), ly = Y (sy, sh, show.fixtures[(size_t) i].y);
                if (lx >= x0 && lx <= x1 && ly >= y0 && ly <= y1 && std::find (now.begin(), now.end(), i) == now.end()) now.push_back (i);
            }
            return 0;
        });
        sel = now;
    };
    bg.up = [this] { banding = false; };

    front.stage (u, sx, sy, sw, sh);
    s.clip (sx, sy, sw, sh);
    if (o.under) o.under (sx, sy, sw, sh);

    // what is written under the lights (the show's Names and DMX addresses), the picked ones' names always
    for (int i = 0; i < (int) lights.size(); ++i)
    {
        const auto& l = lights[(size_t) i];
        juce::String label;
        if (o.names || picked (i)) label = Ui::fit (l.name, 14);
        if (o.addresses) label << (label.isNotEmpty() ? " " : "") << l.address;
        if (label.isEmpty()) continue;
        const int lx = X (sx, sw, l.x), ly = Y (sy, sh, l.y);
        const int tw = label.length() * 6, tx0 = juce::jlimit (sx + 1, juce::jmax (sx + 1, sx + sw - 1 - tw), lx - tw / 2);
        const int ty0 = ly + 9 + 12 <= sy + sh ? ly + 9 : ly - 21;
        s.fill (tx0 - 1, ty0, tw + 2, 12, c.bg);
        u.tx (tx0, ty0, label, picked (i) ? c.hi : c.dim);
    }

    for (int i = 0; i < (int) lights.size(); ++i)
    {
        const auto& l = lights[(size_t) i];
        const int lx = X (sx, sw, l.x), ly = Y (sy, sh, l.y);
        const auto rid = o.prefix + "light" + std::to_string (i);
        const bool on = picked (i), over = u.hot (rid);
        if (on || over) s.frame (lx - 6, ly - 6, 13, 13, on ? c.hi : c.ink, 1);
        auto& r = u.region (rid, lx - 6, ly - 6, 13, 13);
        r.on = on;
        r.cursor = o.move ? Region::cross : Region::arrow;
        r.tip = l.name + ": " + (o.move ? juce::String ("drag it to where it stands, ") : juce::String()) + "click to pick it, Shift-click to pick more"
              + (o.what.isNotEmpty() ? " (" + o.what + ")" : juce::String());
        r.down = [this, i] (const Pointer& m, const juce::ModifierKeys& mods)
        {
            narrowOnUp = false;
            if (mods.isShiftDown() || mods.isCommandDown()) pick (i, mods);
            else if (! picked (i)) sel = { i };
            else narrowOnUp = sel.size() > 1;
            moved = false; lastX = m.x; lastY = m.y;
        };
        r.drag = [this, &processor, sw, sh] (const Pointer& m, const juce::ModifierKeys&)
        {
            if (! processor.readShow ([] (const Show& show) { return show.visual.editLayout; })) return;
            if (m.x == lastX && m.y == lastY) return;
            const float dx = (float) (m.x - lastX) / ((float) sw * 0.92f), dy = (float) (m.y - lastY) / ((float) sh * 0.9f);
            lastX = m.x; lastY = m.y;
            const auto now = sel;
            processor.editShow ([&] (Show& show)
            {
                for (int k : now)
                    if (juce::isPositiveAndBelow (k, (int) show.fixtures.size()))
                    {
                        auto& f = show.fixtures[(size_t) k];
                        f.x = juce::jlimit (0.0f, 1.0f, f.x + dx); f.y = juce::jlimit (0.0f, 1.0f, f.y + dy);
                    }
            });
            moved = true;
        };
        r.up = [this, &processor, i]
        {
            if (narrowOnUp && ! moved) sel = { i };
            // a light moved on stage can change side (and role): the factory looks follow the rig, so build them again
            if (moved) processor.editShow ([] (Show&) {}, true);
            narrowOnUp = moved = false;
        };
    }
    if (banding) s.frame (juce::jmin (bandX0, bandX1), juce::jmin (bandY0, bandY1), std::abs (bandX1 - bandX0) + 1, std::abs (bandY1 - bandY0) + 1, c.ink, 0, true);
    s.unclip();
}

}
