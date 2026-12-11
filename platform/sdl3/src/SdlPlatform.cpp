#include "drugie/platform/SdlPlatform.hpp"

#include <SDL3_ttf/SDL_ttf.h>

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>
#include <vector>

#ifdef SDL_PLATFORM_ANDROID
#include <jni.h>
#endif

#include "drugie/app/DemoData.hpp"
#include "drugie/core/Serialization.hpp"

namespace drugie::platform {

namespace {
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
constexpr bool kMobile = true;
#else
constexpr bool kMobile = false;
#endif

constexpr const char* kDataFile = "drugie.json";
constexpr Uint64 kAutosaveDelayMs = 800;

ui::TimeMs eventMs(const SDL_Event& e) { return static_cast<ui::TimeMs>(e.common.timestamp / 1'000'000); }

// The display cutout's areas, in window units (Android: pixels).
std::vector<SDL_Rect> displayCutout() {
    std::vector<SDL_Rect> out;
#ifdef SDL_PLATFORM_ANDROID
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return out;
    jclass cls = env->GetObjectClass(activity);
    jmethodID m = env->GetStaticMethodID(cls, "displayCutout", "()Ljava/lang/String;");
    if (!m) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(cls);
        env->DeleteLocalRef(activity);
        return out;
    }
    auto s = static_cast<jstring>(env->CallStaticObjectMethod(cls, m));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    } else if (s) {
        const char* chars = env->GetStringUTFChars(s, nullptr);
        std::string text = chars ? chars : "";
        if (chars) env->ReleaseStringUTFChars(s, chars);
        env->DeleteLocalRef(s);
        std::stringstream all(text);
        std::string one;
        while (std::getline(all, one, ';')) {
            std::istringstream in(one);
            int l = 0, t = 0, r = 0, b = 0;
            if (in >> l >> t >> r >> b && r > l && b > t) out.push_back({l, t, r - l, b - t});
        }
    }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
#endif
    return out;
}
}  // namespace

SdlPlatform::SdlPlatform(PlatformOptions options) : opt_(std::move(options)) {}

SdlPlatform::~SdlPlatform() { shutdown(); }

SDL_AppResult SdlPlatform::init() {
    SDL_SetAppMetadata("drugie", "0.1.0", "com.drugie.app");
    // Deliver the Android back button to us instead of closing the activity.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    // We handle touch ourselves; do not also get synthetic mouse events for it.
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    if (!TTF_Init()) {
        SDL_Log("TTF_Init failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (kMobile) flags |= SDL_WINDOW_FULLSCREEN;
        window_ = SDL_CreateWindow("drugie", opt_.windowWidth, opt_.windowHeight, flags);
    if (!window_) {
        SDL_Log("SDL_CreateWindow failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    sdlRenderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!sdlRenderer_) {
        SDL_Log("SDL_CreateRenderer failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_SetRenderVSync(sdlRenderer_, 1);
    renderer_ = std::make_unique<SdlRenderer>(sdlRenderer_);

    storage_ = std::make_unique<SdlStorage>(opt_.dataDir);
    load();
#ifdef SDL_PLATFORM_ANDROID
    app_ = std::make_unique<app::App>(*doc_, *this, &calendar_);
#else
    app_ = std::make_unique<app::App>(*doc_, *this);
#endif
    updateMetrics();
    if (auto kind = core::kindFromString(opt_.openKind)) {
        for (const core::Object* o : doc_->liveObjects()) {
            if (o->kind == *kind) {
                app_->navigateTo(o->id);
                break;
            }
        }
    }
    zoomPending_ = opt_.zoom;
    return SDL_APP_CONTINUE;
}

void SdlPlatform::load() {
    const std::string device = storage_->deviceId();
    std::optional<std::string> text;
    if (!opt_.resetData) text = storage_->read(kDataFile);
    if (text) {
        std::vector<std::string> repairs;
        auto loaded = core::deserializeDocument(*text, device, {}, &repairs);
        if (loaded) {
            doc_ = std::make_unique<core::Document>(std::move(loaded).value());
            for (const auto& r : repairs) SDL_Log("drugie: repaired: %s", r.c_str());
        } else {
            // Keep the unreadable file for inspection instead of overwriting it.
            SDL_Log("drugie: cannot load data (%s), starting fresh", loaded.error().message.c_str());
            storage_->writeAtomic(std::string(kDataFile) + ".broken", *text);
        }
    }
    if (!doc_) {
        doc_ = std::make_unique<core::Document>(device);
        if (opt_.seedDemoIfEmpty) app::seedDemoData(*doc_);
        dirty_ = true;
    }
    docListener_ = doc_->addListener([this](const core::Change&) {
        dirty_ = true;
        lastChangeMs_ = SDL_GetTicks();
        needsRedraw_ = true;
    });
    SDL_Log("drugie: data in %s (%u objects)", storage_->directory().c_str(), static_cast<unsigned>(doc_->liveCount()));
}

void SdlPlatform::save() {
    if (!doc_ || !dirty_ || !opt_.screenshotPath.empty()) return;
    if (storage_->writeAtomic(kDataFile, core::serializeDocument(*doc_))) dirty_ = false;
}

float SdlPlatform::dpPerWindowUnit() const {
    return SDL_GetWindowPixelDensity(window_) / renderer_->scale();
}

void SdlPlatform::updateMetrics() {
    float scale = SDL_GetWindowDisplayScale(window_);
    if (scale <= 0.f) scale = 1.f;
    if (std::abs(scale - renderer_->scale()) > 0.01f || framesRendered_ == 0) renderer_->setScale(scale);

    int pw = 0, ph = 0;
    SDL_GetCurrentRenderOutputSize(sdlRenderer_, &pw, &ph);
    const float w = static_cast<float>(pw) / renderer_->scale();
    const float h = static_cast<float>(ph) / renderer_->scale();

    ui::Insets insets;
    SDL_Rect safe{};
    int ww = 0, wh = 0;
    SDL_GetWindowSize(window_, &ww, &wh);
    if (SDL_GetWindowSafeArea(window_, &safe) && ww > 0 && wh > 0) {
        const float f = dpPerWindowUnit();
        insets.left = static_cast<float>(safe.x) * f;
        insets.top = static_cast<float>(safe.y) * f;
        insets.right = static_cast<float>(ww - safe.x - safe.w) * f;
        insets.bottom = static_cast<float>(wh - safe.y - safe.h) * f;
        // On Android SDL's safe area also covers the side strips of the "back"
        // gesture (~30 dp each). Nothing is drawn there in portrait, so keeping
        // them out only narrows the app; the full width is usable.
        if (kMobile && wh > ww) insets.left = insets.right = 0.f;
        // A front camera as an island in the middle of the top edge (not a notch from a
        // side, not a strip across): the screen beside it is used, only the island is kept
        // clear. Any other cutout at the top keeps everything below it.
        const std::vector<SDL_Rect> cut = displayCutout();
        for (const SDL_Rect& c : cut) {
            if (c.y > wh / 10) continue;  // not at the top
            const ui::Rect area{c.x * f, c.y * f, c.w * f, c.h * f};
            const bool middle = c.x > ww / 5 && c.x + c.w < ww - ww / 5;
            if (cut.size() == 1 && middle && area.bottom() <= 56.f) {
                insets.top = 0.f;
                insets.island = area;
            } else {
                insets.top = std::max(insets.top, area.bottom());
            }
        }
    }
    SDL_Log("drugie: viewport %.1fx%.1f dp, scale %.3f, window %dx%d, density %.3f, safe %d,%d %dx%d -> "
            "insets l%.1f t%.1f r%.1f b%.1f, island %.0f,%.0f %.0fx%.0f",
            w, h, renderer_->scale(), ww, wh, SDL_GetWindowPixelDensity(window_), safe.x, safe.y, safe.w, safe.h,
            insets.left, insets.top, insets.right, insets.bottom, insets.island.x, insets.island.y, insets.island.w,
            insets.island.h);
    app_->setViewport(w, h, insets);
    needsRedraw_ = true;
}

void SdlPlatform::startTextInput(const ui::Rect& area) {
    const float f = dpPerWindowUnit();
    const SDL_Rect r{static_cast<int>(area.x / f), static_cast<int>(area.y / f), static_cast<int>(area.w / f),
                     static_cast<int>(area.h / f)};
    SDL_SetTextInputArea(window_, &r, 0);
    SDL_StartTextInput(window_);
}

void SdlPlatform::stopTextInput() { SDL_StopTextInput(window_); }

SDL_AppResult SdlPlatform::handleEvent(SDL_Event* e) {
    needsRedraw_ = true;
    switch (e->type) {
        case SDL_EVENT_QUIT:
            save();
            return SDL_APP_SUCCESS;

        // Mobile lifecycle: the OS may kill us at any time once in background.
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
        case SDL_EVENT_DID_ENTER_BACKGROUND:
        case SDL_EVENT_TERMINATING:
        case SDL_EVENT_LOW_MEMORY:
            save();
            break;

        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            updateMetrics();
            break;

        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED: {
            SDL_ConvertEventToRenderCoordinates(sdlRenderer_, e);
            using T = ui::PointerEvent::Type;
            T type = T::Move;
            if (e->type == SDL_EVENT_FINGER_DOWN) type = T::Down;
            else if (e->type == SDL_EVENT_FINGER_UP) type = T::Up;
            else if (e->type == SDL_EVENT_FINGER_CANCELED) type = T::Cancel;
            app_->onPointer({type, static_cast<std::int64_t>(e->tfinger.fingerID), {e->tfinger.x, e->tfinger.y},
                             eventMs(*e)});
            break;
        }

        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e->button.which == SDL_TOUCH_MOUSEID || e->button.button != SDL_BUTTON_LEFT) break;
            SDL_ConvertEventToRenderCoordinates(sdlRenderer_, e);
            app_->onPointer({e->type == SDL_EVENT_MOUSE_BUTTON_DOWN ? ui::PointerEvent::Type::Down
                                                                   : ui::PointerEvent::Type::Up,
                             -1, {e->button.x, e->button.y}, eventMs(*e)});
            break;
        case SDL_EVENT_MOUSE_MOTION:
            if (e->motion.which == SDL_TOUCH_MOUSEID) break;
            SDL_ConvertEventToRenderCoordinates(sdlRenderer_, e);
            app_->onPointer({ui::PointerEvent::Type::Move, -1, {e->motion.x, e->motion.y}, eventMs(*e)});
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            SDL_ConvertEventToRenderCoordinates(sdlRenderer_, e);
            app_->onScroll({{e->wheel.mouse_x, e->wheel.mouse_y}, e->wheel.y * 48.f,
                            (SDL_GetModState() & SDL_KMOD_CTRL) != 0});
            break;

        case SDL_EVENT_KEY_DOWN: {
            ui::KeyEvent k{ui::Key::Other, (e->key.mod & SDL_KMOD_SHIFT) != 0};
            switch (e->key.key) {
                case SDLK_AC_BACK:
                case SDLK_ESCAPE: k.key = ui::Key::Back; break;
                case SDLK_RETURN:
                case SDLK_KP_ENTER: k.key = ui::Key::Enter; break;
                case SDLK_BACKSPACE: k.key = ui::Key::Backspace; break;
                case SDLK_DELETE: k.key = ui::Key::Delete; break;
                case SDLK_LEFT: k.key = ui::Key::Left; break;
                case SDLK_RIGHT: k.key = ui::Key::Right; break;
                case SDLK_UP: k.key = ui::Key::Up; break;
                case SDLK_DOWN: k.key = ui::Key::Down; break;
                case SDLK_HOME: k.key = ui::Key::Home; break;
                case SDLK_END: k.key = ui::Key::End; break;
                default: break;
            }
            if (k.key == ui::Key::Back) {
                if (!app_->back() && kMobile) {
                    save();
                    return SDL_APP_SUCCESS;  // back on the start screen leaves the app
                }
            } else if (k.key != ui::Key::Other) {
                app_->onKey(k);
            }
            break;
        }
        case SDL_EVENT_TEXT_INPUT:
            app_->onText({e->text.text});
            break;
        default: break;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SdlPlatform::iterate() {
    const Uint64 now = SDL_GetTicks();
    app_->update(now);

    if (dirty_ && now - lastChangeMs_ > kAutosaveDelayMs) save();

    // Only redraw when something changed, to save battery.
    if (!needsRedraw_ && !app_->isAnimating() && framesRendered_ > 2 && opt_.screenshotPath.empty()) {
        SDL_Delay(8);
        return SDL_APP_CONTINUE;
    }
    needsRedraw_ = false;

    app_->render(*renderer_);
    renderer_->endFrame();
    if (zoomPending_ != 1.f && zoomPending_ > 0.f && framesRendered_ == 1) {
        // Zoom around the window centre, as Ctrl + wheel would.
        const ui::Vec2 c{static_cast<float>(opt_.windowWidth) / 2, static_cast<float>(opt_.windowHeight) / 2};
        app_->onScroll({c, 48.f * std::log(zoomPending_) / std::log(1.12f), true});
        zoomPending_ = 1.f;
        needsRedraw_ = true;
    }

    if (!opt_.screenshotPath.empty() && framesRendered_ == 3) {
        if (SDL_Surface* shot = SDL_RenderReadPixels(sdlRenderer_, nullptr)) {
            if (!SDL_SavePNG(shot, opt_.screenshotPath.c_str())) SDL_Log("screenshot: %s", SDL_GetError());
            SDL_DestroySurface(shot);
        } else {
            SDL_Log("screenshot: %s", SDL_GetError());
        }
        SDL_RenderPresent(sdlRenderer_);
        return SDL_APP_SUCCESS;
    }
    SDL_RenderPresent(sdlRenderer_);
    ++framesRendered_;
    return SDL_APP_CONTINUE;
}

void SdlPlatform::shutdown() {
    if (doc_) save();
    app_.reset();
    if (doc_ && docListener_) doc_->removeListener(docListener_);
    docListener_ = 0;
    doc_.reset();
    renderer_.reset();
    if (sdlRenderer_) SDL_DestroyRenderer(sdlRenderer_);
    if (window_) SDL_DestroyWindow(window_);
    sdlRenderer_ = nullptr;
    window_ = nullptr;
    if (TTF_WasInit()) TTF_Quit();
}

}  // namespace drugie::platform
