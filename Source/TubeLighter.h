#pragma once

#include <algorithm>

namespace sl::tube
{

/** Lighter drawing (Settings): for slow computers, the tube draws fewer pictures a second, without the glow and the
    flicker, the logo standing still and the 3D view at the tube's own pixels. Auto turns it on by itself when the
    computer can't keep up (SlowWatch says so); On and Off are the user's. Kept per computer, as the look is. */
enum class Lighter { autoChoice = 0, on = 1, off = 2 };

/** Watches how the frames come, for Lighter drawing's Auto: slow when, for two stretches of eight seconds in a row,
    the tube got fewer than six in ten of the frames it wanted, or spent more than half the time drawing them. Only
    time when the tube wanted frames counts (not while it is away or hidden), the first ten seconds don't (the app is
    starting, a set is being read), and a stretch with a long stall in it (a file dialog, a set being opened) starts
    again. Once slow it stays slow. No JUCE: unit tested (Tests/LighterTests.cpp). */
class SlowWatch
{
public:
    static constexpr double settle = 10.0;     // seconds after the start that don't count
    static constexpr double stretch = 8.0;     // seconds a judgement takes
    static constexpr double stall = 1.0;       // a gap between two beats this long: not the drawing's fault, start again
    static constexpr double minGot = 0.6;      // of the frames wanted
    static constexpr double maxBusy = 0.5;     // of the time, spent drawing
    static constexpr int strikesToSlow = 2;

    /** A beat (each time the tube is asked whether to draw): now in seconds; the frames a second it wants (0: it isn't
        drawing for anyone now: away, hidden); whether it drew one, and how long that took (ms). */
    void beat (double now, double wantedHz, bool drew, double ms)
    {
        if (slowNow) return;
        if (startedAt < 0.0) startedAt = now;
        const double gap = lastBeat < 0.0 ? 0.0 : now - lastBeat;
        lastBeat = now;
        if (now - startedAt < settle || wantedHz <= 0.0 || gap >= stall) { restart(); return; }
        elapsed += gap;
        wanted += gap * wantedHz;
        if (drew) { ++frames; busyMs += ms; }
        if (elapsed < stretch) return;
        const bool bad = (double) frames < minGot * wanted || busyMs > maxBusy * elapsed * 1000.0;
        strikes = bad ? strikes + 1 : 0;
        if (strikes >= strikesToSlow) slowNow = true;
        elapsed = wanted = busyMs = 0.0; frames = 0;
    }
    bool slow() const { return slowNow; }
    /** The share of the frames wanted that came, and of the time spent drawing, in the stretch so far (for the log). */
    double gotShare() const { return wanted > 0.0 ? (double) frames / wanted : 1.0; }
    double busyShare() const { return elapsed > 0.0 ? busyMs / (elapsed * 1000.0) : 0.0; }

private:
    void restart() { elapsed = wanted = busyMs = 0.0; frames = 0; }

    double startedAt = -1.0, lastBeat = -1.0;
    double elapsed = 0.0, wanted = 0.0, busyMs = 0.0;
    int frames = 0, strikes = 0;
    bool slowNow = false;
};

/** Auto found this computer slow to draw the tube (in this run of the app: every tube in it, the visualizer's window
    too, follows; it is found again each time the app starts). */
inline bool& autoFoundSlow()
{
    static bool slow = false;
    return slow;
}

/** Is Lighter drawing on, for this choice and what Auto found? */
inline bool lighterOn (Lighter choice, bool autoFoundSlow)
{
    return choice == Lighter::on || (choice == Lighter::autoChoice && autoFoundSlow);
}

/** The frames a second the tube wants: while a hand is on it or the lights move (fast), otherwise, and while nobody
    can be looking (away). Lighter drawing halves them; when nothing has changed on it for a while (settled) it waits
    longer still. */
inline double framesWanted (bool fast, bool away, bool lighter, bool settled)
{
    if (away) return 5.0;
    if (! lighter) return fast ? 60.0 : 30.0;
    return fast ? 30.0 : settled ? 5.0 : 15.0;
}

}
