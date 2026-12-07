// Mobile entry point. SDL's main-callbacks model is required on iOS and
// recommended on Android: SDL owns the loop and calls these four functions.

#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdlib>
#include <cstring>
#include <memory>

#include "drugie/platform/SdlPlatform.hpp"

using drugie::platform::PlatformOptions;
using drugie::platform::SdlPlatform;

SDL_AppResult SDL_AppInit(void** appstate, int argc, char* argv[]) {
    // Desktop-only developer flags (ignored on phones, where there are no args).
    PlatformOptions opt;
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        const bool hasNext = i + 1 < argc;
        if (std::strcmp(a, "--data") == 0 && hasNext) opt.dataDir = argv[++i];
        else if (std::strcmp(a, "--screenshot") == 0 && hasNext) opt.screenshotPath = argv[++i];
        else if (std::strcmp(a, "--width") == 0 && hasNext) opt.windowWidth = std::atoi(argv[++i]);
        else if (std::strcmp(a, "--height") == 0 && hasNext) opt.windowHeight = std::atoi(argv[++i]);
        else if (std::strcmp(a, "--open") == 0 && hasNext) opt.openKind = argv[++i];
        else if (std::strcmp(a, "--zoom") == 0 && hasNext) opt.zoom = static_cast<float>(std::atof(argv[++i]));
        else if (std::strcmp(a, "--empty") == 0) opt.seedDemoIfEmpty = false;
        else if (std::strcmp(a, "--reset") == 0) opt.resetData = true;
    }
    auto platform = std::make_unique<SdlPlatform>(std::move(opt));
    const SDL_AppResult result = platform->init();
    *appstate = platform.release();
    return result;
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    return static_cast<SdlPlatform*>(appstate)->handleEvent(event);
}

SDL_AppResult SDL_AppIterate(void* appstate) { return static_cast<SdlPlatform*>(appstate)->iterate(); }

void SDL_AppQuit(void* appstate, SDL_AppResult) { delete static_cast<SdlPlatform*>(appstate); }
