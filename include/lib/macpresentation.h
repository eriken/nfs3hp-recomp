#pragma once
#include <SDL3/SDL.h>
namespace win32 {
#ifdef __APPLE__
void updateFullscreenPresentation(SDL_Window* window);
#else
inline void updateFullscreenPresentation(SDL_Window*) {}
#endif
}
