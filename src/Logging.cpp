#include "Logging.h"
#include <SDL3/SDL.h>

void LogSDLError(const char* message) {
    SDL_Log("Error: %s: %s", message, SDL_GetError());
}