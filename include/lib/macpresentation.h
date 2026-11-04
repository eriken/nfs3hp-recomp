#pragma once
#include <SDL3/SDL.h>
namespace win32 {
#ifdef __APPLE__
void updateFullscreenPresentation(SDL_Window* window);
void updateGameDockIcon(const char* path);
#else
inline void updateFullscreenPresentation(SDL_Window*) {}
inline void updateGameDockIcon(const char*) {}
#endif
}
