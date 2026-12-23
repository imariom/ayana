#include "SystemInfo.h"

#include <SDL3/SDL.h>

namespace ayana::editor {

std::string userSettingsDir() {
    char* path = SDL_GetPrefPath("Ayana", "Editor");
    std::string s = path ? path : "";
    SDL_free(path);
    return s;
}

} // namespace ayana::editor
