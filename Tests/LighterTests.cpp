// Lighter drawing (Settings): when Auto finds the computer too slow to draw the tube, how many frames a second it
// wants, and which lights make the stage view's picture move by itself.
#include "AppTests.h"
#include "../Source/TubeLighter.h"
#include "../Source/LookPreview.h"

using namespace sl;
using sl::tube::SlowWatch;
using sl::tube::Lighter;

namespace
{
/** Beats like the screen's (60 a second) for `seconds`, from `from`: the tube wants `hz`, draws every n-th beat
    (none: 0), each frame taking `ms`. Returns where it ended. */
double run (SlowWatch& w, double from, double seconds, double hz, int every, double ms, double beatHz = 60.0)
{
    const int beats = (int) (seconds * beatHz);
    double t = from;
    for (int i = 1; i <= beats; ++i)
    {
        t = from + i / beatHz;
        const bool drew = every > 0 && i % every == 0;
        w.beat (t, hz, drew, drew ? ms : 0.0);
    }
    return t;
}
} // namespace

void runLighterTests (int& failures)
{
    // a computer that keeps up: 60 frames a second wanted, 60 drawn, 2 ms each: never slow
    {
        SlowWatch w;
        run (w, 0.0, 60.0, 60.0, 1, 2.0);
        APP_CHECK (! w.slow());
    }
    // 30 wanted (nothing moves) on a 60 Hz screen: every other beat draws, that's all it wants
    {
        SlowWatch w;
        run (w, 0.0, 60.0, 30.0, 2, 3.0);
        APP_CHECK (! w.slow());
    }
    // one that gets a third of the frames it wants: slow, after the first ten seconds and two stretches of eight
    {
        SlowWatch w;
        double t = run (w, 0.0, 10.0 + 8.0 + 4.0, 60.0, 3, 5.0);
        APP_CHECK (! w.slow());   // one stretch is not enough
        t = run (w, t, 20.0, 60.0, 3, 5.0);
        APP_CHECK (w.slow());
        // and it stays slow, whatever comes after
        run (w, t, 30.0, 60.0, 1, 1.0);
        APP_CHECK (w.slow());
    }
    // every frame comes, but drawing takes most of the time (14 ms of 16.7): slow too
    {
        SlowWatch w;
        run (w, 0.0, 40.0, 60.0, 1, 14.0);
        APP_CHECK (w.slow());
    }
    // the main thread so busy that the beats come only ten times a second (the screen's beats are lost): slow
    {
        SlowWatch w;
        run (w, 0.0, 40.0, 30.0, 1, 4.0, 10.0);
        APP_CHECK (w.slow());
    }
    // a slow start (the set being read) doesn't count: the first ten seconds are skipped
    {
        SlowWatch w;
        double t = run (w, 0.0, 9.0, 60.0, 6, 40.0);
        t = run (w, t, 40.0, 60.0, 1, 2.0);
        APP_CHECK (! w.slow());
    }
    // slow stretches with a good one between them: not two in a row, not slow
    {
        SlowWatch w;
        double t = run (w, 0.0, 10.0, 60.0, 1, 2.0);
        t = run (w, t, 8.2, 60.0, 4, 5.0);
        t = run (w, t, 8.2, 60.0, 1, 2.0);
        t = run (w, t, 8.2, 60.0, 4, 5.0);
        APP_CHECK (! w.slow());
    }
    // a stall (a file dialog, a set being opened: no beat for two seconds) starts the stretch again: a slow stretch
    // cut by stalls never counts
    {
        SlowWatch w;
        double t = run (w, 0.0, 10.0, 60.0, 1, 2.0);
        for (int k = 0; k < 8; ++k) { t = run (w, t, 6.0, 60.0, 4, 5.0); t += 2.0; }
        APP_CHECK (! w.slow());
    }
    // while nobody is looking (the app away, the window hidden: 0 wanted) nothing counts
    {
        SlowWatch w;
        run (w, 0.0, 60.0, 0.0, 0, 0.0);
        APP_CHECK (! w.slow());
    }

    // the choice and what Auto found
    APP_CHECK (sl::tube::lighterOn (Lighter::on, false));
    APP_CHECK (! sl::tube::lighterOn (Lighter::off, true));
    APP_CHECK (sl::tube::lighterOn (Lighter::autoChoice, true));
    APP_CHECK (! sl::tube::lighterOn (Lighter::autoChoice, false));

    // frames a second: as before without it (60 moving, 30 still, 5 away); with it half, and 5 once settled
    APP_CHECK (sl::tube::framesWanted (true, false, false, true) == 60.0);
    APP_CHECK (sl::tube::framesWanted (false, false, false, true) == 30.0);
    APP_CHECK (sl::tube::framesWanted (false, true, false, false) == 5.0);
    APP_CHECK (sl::tube::framesWanted (true, false, true, true) == 30.0);
    APP_CHECK (sl::tube::framesWanted (false, false, true, false) == 15.0);
    APP_CHECK (sl::tube::framesWanted (false, false, true, true) == 5.0);
    APP_CHECK (sl::tube::framesWanted (false, true, true, false) == 5.0);

    // the lights whose picture moves while their channels stand still: the stage view keeps drawing those a few
    // times a second, and stops drawing the others while nothing changes
    {
        FixtureType spot;
        spot.name = "Spot";
        spot.channels = { ChannelKind::Dimmer, ChannelKind::Strobe, ChannelKind::ColorWheel, ChannelKind::Gobo, ChannelKind::Prism };
        Fixture f;
        f.address = 10;
        DmxFrame frame {};
        auto set = [&] (int channel, int v) { frame[(size_t) (f.firstChannel() + channel)] = (uint8_t) v; };
        set (0, 255);
        APP_CHECK (! changesByItself (spot, f, frame));
        set (1, 10);  APP_CHECK (! changesByItself (spot, f, frame));   // the strobe open
        set (1, 11);  APP_CHECK (changesByItself (spot, f, frame));     // flashing
        set (1, 0);
        set (2, 149); APP_CHECK (! changesByItself (spot, f, frame));   // a colour of the wheel
        set (2, 150); APP_CHECK (changesByItself (spot, f, frame));     // the wheel turning round
        set (2, 0);
        set (3, 63);  APP_CHECK (! changesByItself (spot, f, frame));   // a gobo
        set (3, 64);  APP_CHECK (changesByItself (spot, f, frame));     // shaking
        set (3, 200); APP_CHECK (changesByItself (spot, f, frame));     // spinning round
        set (3, 0);
        set (4, 100); APP_CHECK (! changesByItself (spot, f, frame));   // the prism in, standing
        set (4, 128); APP_CHECK (changesByItself (spot, f, frame));     // turning
        // a par has none of these: never
        FixtureType par;
        par.channels = { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue };
        DmxFrame full {};
        full.fill (255);
        APP_CHECK (! changesByItself (par, f, full));
    }
}
