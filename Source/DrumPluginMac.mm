#import <AppKit/AppKit.h>

namespace sl::app
{

void stayAwakeInTheBackground()
{
    static id<NSObject> activity = nil;   // (for as long as the program runs)
    activity = [[NSProcessInfo processInfo] beginActivityWithOptions: NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical
                                                              reason: @"Hedron's drum plugin plays"];
    [activity retain];
}

} // namespace sl::app
