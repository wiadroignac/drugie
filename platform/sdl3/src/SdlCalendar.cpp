#include "drugie/platform/SdlCalendar.hpp"

#include <SDL3/SDL.h>

#include <string>
#include <string_view>

#ifdef SDL_PLATFORM_ANDROID
#include <jni.h>
#endif

namespace drugie::platform {

namespace {
#ifdef SDL_PLATFORM_ANDROID
// One event per line: begin \t end \t allDay(0/1) \t colour(ARGB) \t calendar \t title
std::vector<ui::DeviceEvent> parse(std::string_view text) {
    std::vector<ui::DeviceEvent> out;
    while (!text.empty()) {
        const std::size_t nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        std::string_view f[6];
        int n = 0;
        while (n < 5) {
            const std::size_t tab = line.find('\t');
            if (tab == std::string_view::npos) break;
            f[n++] = line.substr(0, tab);
            line = line.substr(tab + 1);
        }
        if (n < 5) continue;
        f[5] = line;
        ui::DeviceEvent e;
        e.startMs = std::stoll(std::string(f[0]));
        e.endMs = std::stoll(std::string(f[1]));
        e.allDay = f[2] == "1";
        const auto argb = static_cast<std::uint32_t>(std::stoll(std::string(f[3])));
        e.color = argb ? ui::Color{static_cast<std::uint8_t>(argb >> 16), static_cast<std::uint8_t>(argb >> 8),
                                   static_cast<std::uint8_t>(argb), 255}
                       : ui::Color{};
        e.calendar = std::string(f[4]);
        e.title = std::string(f[5]);
        out.push_back(std::move(e));
    }
    return out;
}
#endif
}  // namespace

std::vector<ui::DeviceEvent> SdlCalendar::events(std::int64_t fromMs, std::int64_t toMs) {
#ifdef SDL_PLATFORM_ANDROID
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return {};
    std::vector<ui::DeviceEvent> out;
    jclass cls = env->GetObjectClass(activity);
    jmethodID m = env->GetStaticMethodID(cls, "queryCalendar", "(JJ)Ljava/lang/String;");
    if (m) {
        auto s = static_cast<jstring>(env->CallStaticObjectMethod(cls, m, static_cast<jlong>(fromMs), static_cast<jlong>(toMs)));
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        } else if (!s) {
            // No access yet: ask once (the answer shows up at the next refresh).
            if (!asked_) {
                asked_ = true;
                SDL_RequestAndroidPermission("android.permission.READ_CALENDAR",
                                             [](void*, const char* permission, bool granted) {
                                                 SDL_Log("drugie: %s %s", permission, granted ? "granted" : "denied");
                                             },
                                             nullptr);
            }
        } else {
            const char* chars = env->GetStringUTFChars(s, nullptr);
            try {
                out = parse(chars ? chars : "");
            } catch (...) {
                out.clear();
            }
            if (chars) env->ReleaseStringUTFChars(s, chars);
            env->DeleteLocalRef(s);
        }
    } else if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
    return out;
#else
    (void)fromMs;
    (void)toMs;
    return {};
#endif
}

}  // namespace drugie::platform
