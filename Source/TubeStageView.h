#pragma once

#include "Tube.h"
#include "Visualizer.h"

namespace sl::tube
{

/** The stage view inside the new interface: Hedron's own (Visualizer: 2D, 3D, the lights picked, moved and aimed),
    drawn by the tube like everything else. Its picture of the stage goes into the tube's framebuffer (Screen::image:
    a pixel a tube pixel in the CRT look, as sharp as the screen in Plain), and its buttons, the lights' names, the
    handles and the ball are the tube's own controls and shapes (Visualizer::drawOver). It is still a component (out of
    the mouse's reach): the tube passes it what is pressed on it (TubeView), and it has the keys while lights are moved. */
class LiveStage : public juce::Component,
                  private juce::ChangeListener
{
public:
    explicit LiveStage (HedronProcessor&);
    ~LiveStage() override;

    /** What a page wants of it in this frame (Frontend::stage). */
    struct Ask
    {
        bool on = false;
        int x = 0, y = 0, w = 0, h = 0;                     // in tube pixels
        bool picks = false;
        std::vector<int> picked;                            // the lights picked on the page
        std::function<void (const std::vector<int>&)> pick; // others were picked on the stage
        bool closeUp = false;                               // the picked light close up in 3D (Visualizer::closeUp)
    };
    /** In this frame, where the page asks for it: its picture (rendered again when it is due, `sharp` picture pixels a
        tube pixel), the region the tube passes the mouse through ("livestage"), and what lies over it. k: points a tube
        pixel. True when the picture is new. */
    bool draw (Ui&, const Ask&, float k, float sharp);
    /** Not on this frame's page. */
    void away();

    /** The lights are moving (the song plays, or they changed in the last half second): the view wants every frame. */
    bool lively() const;
    /** It moves by itself (the 3D band, the flying camera). */
    bool wantsFrames() const { return isVisible() && view.wantsFrames(); }
    /** How often the lights changed in the last second (as this view saw them). */
    int lightChangesPerSecond() const;
    void themeChanged() { dirty = true; }
    /** Lighter drawing (TubeLighter.h): the lights' pictures fifteen times a second (every other frame), the 3D band
        waiting by itself as often, and the 3D picture no finer than the tube's pixels. */
    void setLighter (bool on) { if (on != lighter) { lighter = on; view.setLighter (on); dirty = true; } }

    // the mouse, from the tube (TubeView: what was pressed on the stage, until it is let go; moves over it)
    enum MouseKind { Down, Drag, Up, Move, Enter, Double };
    void mouse (MouseKind, const juce::MouseEvent&);
    /** The wheel and a pinch: only the 3D view uses them (looking round, coming closer); in 2D the tube keeps them. */
    bool wantsWheel() const { return view.in3D(); }
    void wheel (const juce::MouseEvent&, const juce::MouseWheelDetails&);
    void magnify (const juce::MouseEvent&, float scale);
    /** The pointer the stage wants where the mouse is (a hand over a light, a cross to point). */
    juce::MouseCursor cursor() { return view.getMouseCursor(); }
    /** A light's menu: the tube shows it, at this place (points, in the parent's). */
    std::function<void (std::vector<MenuItem>, juce::Point<float>)> openMenu;
    /** The light's menu's Replace with another model... for these lights (none set: it isn't offered). */
    std::function<void (const std::vector<int>&)> replaceModel;

    void resized() override;

private:
    struct Catcher;
    /** The show changed (a light moved on the Patch page, the stage's colors): a new picture. */
    void changeListenerCallback (juce::ChangeBroadcaster*) override { dirty = true; }
    /** Where the page wants it, in points of the parent, and what is picked. */
    void place (const Ask&, float k);
    /** Renders it when it is due, w x h pixels: true when there is a new picture. */
    bool render (int w, int h);

    HedronProcessor& processor;
    sl::ui::UiState state;
    sl::ui::Visualizer view;
    juce::Image image;
    std::shared_ptr<const juce::Image> shown;   // the picture as the tube has it (another one each time it is new)
    DmxFrame frame {};
    bool dirty = true;
    double framedAt = 0.0;
    double changedAt = -1.0e9;    // when the lights last changed (ms)
    std::vector<double> changes;  // when they changed, the last second (ms)
    std::vector<int> agreed;      // the picked lights, as the page and the stage both know them
    bool closeUpAsked = false;    // the page wants the picked light close up (Ask::closeUp)
    bool passing = false;         // a wheel or a pinch is being passed to the view
    bool lighter = false;
};

}
