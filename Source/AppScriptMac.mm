// Developer aid, the Mac half of the scripted click-through (AppScript.h): the run mustn't take the screen, the
// pointer or the keyboard from whoever sits at the computer, so the app is never the one in front and its window
// may lie under others or on another desktop. JUCE asks the system three things that would then stop the script:
// is the app active (else menus close themselves), which window is at a point (else a covered window gets no
// mouse events), and where the pointer is (else a button doesn't count a click). For the run the app answers
// them itself: yes, its own frontmost window there, and where the script last pointed.

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

static NSPoint scriptPointer = { -10000, -10000 };

static BOOL scriptIsActive (id, SEL) { return YES; }
static NSPoint scriptMouseLocation (id, SEL) { return scriptPointer; }
static NSInteger scriptWindowAtPoint (id, SEL, NSPoint point, NSInteger)
{
    for (NSWindow* w in [NSApp orderedWindows])
        if ([w isVisible] && NSPointInRect (point, [w frame])) return [w windowNumber];
    return 0;
}

void hedronScriptOwnScreen()
{
    static bool done = false;
    if (done) return;
    done = true;
    method_setImplementation (class_getInstanceMethod ([NSApplication class], @selector (isActive)), (IMP) scriptIsActive);
    method_setImplementation (class_getClassMethod ([NSEvent class], @selector (mouseLocation)), (IMP) scriptMouseLocation);
    method_setImplementation (class_getClassMethod ([NSWindow class], @selector (windowNumberAtPoint:belowWindowWithWindowNumber:)), (IMP) scriptWindowAtPoint);
}

/** x, y as JUCE counts them: from the main screen's top left. */
void hedronScriptPointerAt (float x, float y)
{
    scriptPointer = NSMakePoint (x, [[[NSScreen screens] firstObject] frame].size.height - y);
}
