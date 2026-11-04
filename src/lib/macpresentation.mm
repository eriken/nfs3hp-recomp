#include <lib/macpresentation.h>
#import <AppKit/AppKit.h>
namespace win32 {
void updateFullscreenPresentation(SDL_Window* window)
{
    // AppKit applies these options only while this game is the active app.
    // Do not alter the user's global Dock/menu-bar preferences.
    @autoreleasepool {
        if (!NSApp) return;
        const bool fullscreen=window && (SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN) &&
            SDL_GetKeyboardFocus()==window && [NSApp isActive];
        [NSApp setPresentationOptions:fullscreen
            ? (NSApplicationPresentationAutoHideDock|NSApplicationPresentationAutoHideMenuBar)
            : NSApplicationPresentationDefault];
    }
}
}
