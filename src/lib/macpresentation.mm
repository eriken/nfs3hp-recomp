#include <lib/macpresentation.h>
#import <AppKit/AppKit.h>
namespace win32 {
void updateGameDockIcon(const char* path)
{
    @autoreleasepool {
        if (!NSApp || !path || !*path) return;
        NSString* filename = [NSString stringWithUTF8String:path];
        NSImage* icon = [[NSImage alloc] initWithContentsOfFile:filename];
        if (icon && [icon isValid]) {
            [NSApp setApplicationIconImage:icon];
            SDL_Log("Applied game Dock icon: %s", path);
        }
        [icon release];
    }
}

void updateFullscreenPresentation(SDL_Window* window)
{
    // AppKit applies these options only while this game is the active app.
    // Do not alter the user's global Dock/menu-bar preferences.
    @autoreleasepool {
        if (!NSApp) return;
        const bool fullscreen=window && (SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN) &&
            SDL_GetKeyboardFocus()==window && [NSApp isActive];
        if (fullscreen)
            SDL_HideCursor();
        else
            SDL_ShowCursor();
        [NSApp setPresentationOptions:fullscreen
            ? (NSApplicationPresentationAutoHideDock|NSApplicationPresentationAutoHideMenuBar)
            : NSApplicationPresentationDefault];
    }
}
}
