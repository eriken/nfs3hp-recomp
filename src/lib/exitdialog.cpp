#include <lib/exitdialog.h>
#include <lib/mainthread.h>

namespace win32 {
bool handleSystemExitDialog(WinApplication* app, x86::CPU& cpu)
{
#ifdef __APPLE__
    // cdecl: return address, Yes/No style, localized prompt identifier.
    // Other in-game dialogs continue through their original implementation.
    if (app->getMemory<x86::reg32>(cpu.esp + 4) != 1 ||
        app->getMemory<x86::reg32>(cpu.esp + 8) != 773) return false;
    app->unlockContext(cpu);
    int answer = onMainThread([] {
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 1, "Cancel"},
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Quit"}
        };
        const SDL_MessageBoxData dialog = {
            SDL_MESSAGEBOX_INFORMATION, SDL_GetKeyboardFocus(),
            "Quit Need for Speed II SE?", "Exit the game and return to the launcher?",
            2, buttons, nullptr
        };
        int selected = 1;
        if (!SDL_ShowMessageBox(&dialog, &selected))
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Exit confirmation failed: %s", SDL_GetError());
        return selected == 0 ? 1 : 0;
    });
    app->lockContext(cpu);
    // Guest convention: Yes = 1, No = 0. The caller removes its arguments.
    cpu.eax = answer;
    cpu.esp += 4;
    return true;
#else
    NFS2_USE(app);
    NFS2_USE(cpu);
    return false;
#endif
}
}
