#pragma once
// Glue between SDL3 and the app: owns window/renderer, translates events,
// loads/saves the document. The executable's SDL_App* callbacks only forward
// to this class, so a desktop executable can reuse it with other options.

#include <SDL3/SDL.h>

#include <memory>
#include <string>

#include "drugie/app/App.hpp"
#include "drugie/core/Document.hpp"
#include "drugie/platform/SdlCalendar.hpp"
#include "drugie/platform/SdlRenderer.hpp"
#include "drugie/platform/SdlStorage.hpp"

namespace drugie::platform {

struct PlatformOptions {
    std::string dataDir;         // empty = SDL pref path
    std::string screenshotPath;  // render a few frames, save PNG, quit
    std::string openKind;        // dev: open the first object of this kind ("calendar", "mindmap", ...)
    float zoom = 1.f;            // dev: initial canvas zoom (as Ctrl + wheel at the centre)
    int windowWidth = 412;       // dp, desktop only (mobile is fullscreen)
    int windowHeight = 860;
    bool seedDemoIfEmpty = true;
    bool resetData = false;
};

class SdlPlatform final : public ui::TextInputService {
public:
    explicit SdlPlatform(PlatformOptions options);
    ~SdlPlatform() override;

    SDL_AppResult init();
    SDL_AppResult handleEvent(SDL_Event* event);
    SDL_AppResult iterate();
    void shutdown();

    // ui::TextInputService
    void startTextInput(const ui::Rect& area) override;
    void stopTextInput() override;

private:
    void updateMetrics();
    void load();
    void save();
    float dpPerWindowUnit() const;

    PlatformOptions opt_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* sdlRenderer_ = nullptr;
    std::unique_ptr<SdlRenderer> renderer_;
    std::unique_ptr<SdlStorage> storage_;
    std::unique_ptr<core::Document> doc_;
    SdlCalendar calendar_;  // the phone's calendars (Android only)
    std::unique_ptr<app::App> app_;
    int docListener_ = 0;
    bool dirty_ = false;
    Uint64 lastChangeMs_ = 0;
    bool needsRedraw_ = true;
    int framesRendered_ = 0;
    float zoomPending_ = 1.f;  // dev --zoom, applied after the first frame
};

}  // namespace drugie::platform
