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
    bg.scriptOnly = true;   // (the stage view has the mouse: these are the scripts' way, AppScript.h)
    bg.tip = "The visualizer: click a light to pick it, Shift-click for more, or draw a box around lights";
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

    front.stage (u, sx, sy, sw, sh, sel, [this] (const std::vector<int>& now) { sel = now; });

    // (the stage view itself takes the mouse; these places are the scripts' way to a light: AppScript.h)
    for (int i = 0; i < (int) lights.size(); ++i)
    {
        const auto& l = lights[(size_t) i];
        const int lx = X (sx, sw, l.x), ly = Y (sy, sh, l.y);
        const auto rid = o.prefix + "light" + std::to_string (i);
        const bool on = picked (i);
        auto& r = u.region (rid, lx - 6, ly - 6, 13, 13);
        r.scriptOnly = true;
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
}

}
