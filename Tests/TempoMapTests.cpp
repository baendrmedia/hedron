#include "AppTests.h"
#include "../Source/AppSet.h"

#include <cmath>

using namespace sl;

static bool near (double a, double b, double tol = 1.0e-6) { return std::abs (a - b) < tol; }

void runTempoMapTests (int& failures)
{
    {   // one tempo: 120 bpm, 4/4 -> a quarter note every half second, bars every 2 s
        TempoMap m;
        APP_CHECK (near (m.timeToQN (1.0), 2.0));
        APP_CHECK (near (m.qnToTime (8.0), 4.0));
        const auto g = m.grid (0.0, 4.0);
        APP_CHECK (g.size() == 9);
        APP_CHECK (g[0].bar == 1 && g[0].beat == 0 && near (g[0].time, 0.0));
        APP_CHECK (g[4].bar == 2 && g[4].beat == 0 && near (g[4].time, 2.0) && near (g[4].qn, 4.0));
        APP_CHECK (g[5].beat == 1 && near (g[5].beatQN, 1.0));
    }
    {   // a step change: 100 bpm from 0, 180 from 12 s (20 qn = 5 bars)
        TempoMap m ({ { 0.0, 100.0, 4, 4, false }, { 12.0, 180.0, 0, 0, false } });
        APP_CHECK (near (m.timeToQN (12.0), 20.0));
        APP_CHECK (near (m.timeToQN (13.0), 23.0));
        APP_CHECK (near (m.qnToTime (23.0), 13.0));
        APP_CHECK (near (m.bpmAt (12.5), 180.0));
        const auto g = m.grid (11.9, 12.1);
        APP_CHECK (g.size() == 1 && g[0].bar == 6 && g[0].beat == 0);
    }
    {   // a linear ramp 60 -> 120 over 10 s: 15 qn; there and back
        TempoMap m ({ { 0.0, 60.0, 4, 4, true }, { 10.0, 120.0, 0, 0, false } });
        APP_CHECK (near (m.timeToQN (10.0), 15.0));
        APP_CHECK (near (m.bpmAt (5.0), 90.0));
        for (double t : { 0.3, 2.0, 7.7, 10.0, 12.5 })
            APP_CHECK (near (m.qnToTime (m.timeToQN (t)), t, 1.0e-9));
    }
    {   // a time signature change: 4/4 at 120 for 2 bars (4 s), then 7/8
        TempoMap m ({ { 0.0, 120.0, 4, 4, false }, { 4.0, 120.0, 7, 8, false } });
        const auto g = m.grid (3.9, 8.0);
        int bars = 0;
        for (const auto& l : g) if (l.beat == 0) ++bars;
        APP_CHECK (g.front().bar == 3 && g.front().beat == 0 && near (g.front().time, 4.0));
        APP_CHECK (near (g.front().beatQN, 0.5));
        APP_CHECK (bars == 3);   // bars of 3.5 qn = 1.75 s: at 4, 5.75, 7.5
        int num = 0, den = 0;
        m.timeSigAt (5.0, num, den);
        APP_CHECK (num == 7 && den == 8);
    }
}
