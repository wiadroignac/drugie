#include "drugie/platform/SdlRenderer.hpp"

#include <algorithm>
#include <cmath>

namespace drugie::platform {

namespace {

constexpr float kFontSizes[4] = {13.f, 16.f, 16.f, 22.f};  // Caption, Body, BodyBold, Title (dp)
constexpr float kDebugChar = static_cast<float>(SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE);

// Bundled font first (assets/fonts, packaged into the APK), then system fonts.
const char* const kRegularFonts[] = {
    "fonts/app-regular.ttf",
    "assets/fonts/app-regular.ttf",
    "/system/fonts/Roboto-Regular.ttf",
    "/system/fonts/RobotoStatic-Regular.ttf",
    "/system/fonts/NotoSans-Regular.ttf",
    "/system/fonts/DroidSans.ttf",
    "C:/Windows/Fonts/segoeui.ttf",
    "C:/Windows/Fonts/arial.ttf",
    "/System/Library/Fonts/Supplemental/Arial.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/TTF/DejaVuSans.ttf",
};
const char* const kBoldFonts[] = {
    "fonts/app-bold.ttf",
    "assets/fonts/app-bold.ttf",
    "/system/fonts/Roboto-Bold.ttf",
    "C:/Windows/Fonts/segoeuib.ttf",
    "C:/Windows/Fonts/arialbd.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
};

TTF_Font* openFirst(const char* const* paths, std::size_t count, float px, const char* basePath, std::string& used) {
    for (std::size_t i = 0; i < count; ++i) {
        if (TTF_Font* f = TTF_OpenFont(paths[i], px)) {
            used = paths[i];
            return f;
        }
        if (basePath && paths[i][0] != '/' && paths[i][1] != ':') {
            std::string full = std::string(basePath) + paths[i];
            if (TTF_Font* f = TTF_OpenFont(full.c_str(), px)) {
                used = full;
                return f;
            }
        }
    }
    return nullptr;
}

// Scaled text is rasterised at a quantised size (eighths), so zoomed or
// shrunken text stays sharp without a font per exact scale.
int scaleKey(float scale) { return std::clamp(static_cast<int>(std::lround(scale * 8.f)), 1, 64); }

SDL_FColor toF(ui::Color c) { return {c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f}; }

std::string cacheKey(std::string_view text, ui::TextStyle style) {
    std::string key;
    key.reserve(text.size() + 2);
    key += static_cast<char>('0' + static_cast<int>(style));
    key += '|';
    key += text;
    return key;
}

}  // namespace

SdlRenderer::SdlRenderer(SDL_Renderer* renderer) : r_(renderer) {
    SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
}

SdlRenderer::~SdlRenderer() {
    clearCache();
    closeFonts();
}

void SdlRenderer::closeFonts() {
    // Regular and bold may share one TTF_Font when no bold face exists.
    for (int i = 0; i < 4; ++i) {
        if (!fonts_[i]) continue;
        for (int j = i + 1; j < 4; ++j)
            if (fonts_[j] == fonts_[i]) fonts_[j] = nullptr;
        TTF_CloseFont(fonts_[i]);
        fonts_[i] = nullptr;
    }
    for (auto& [k, f] : scaledFonts_) TTF_CloseFont(f);
    scaledFonts_.clear();
}

TTF_Font* SdlRenderer::scaledFont(ui::TextStyle style, int key) {
    const int s = static_cast<int>(style);
    if (key == 8 || sources_[s].path.empty()) return fonts_[s];
    const int mapKey = s * 100 + key;
    if (auto it = scaledFonts_.find(mapKey); it != scaledFonts_.end()) return it->second;
    TTF_Font* f = TTF_OpenFont(sources_[s].path.c_str(), kFontSizes[s] * scale_ * static_cast<float>(key) / 8.f);
    if (f && sources_[s].synthBold) TTF_SetFontStyle(f, TTF_STYLE_BOLD);
    if (!f) f = fonts_[s];
    else scaledFonts_.emplace(mapKey, f);
    return f;
}

void SdlRenderer::clearCache() {
    for (auto& [k, c] : textCache_) SDL_DestroyTexture(c.texture);
    textCache_.clear();
    measureCache_.clear();
}

bool SdlRenderer::setScale(float scale) {
    scale_ = std::max(0.5f, scale);
    SDL_SetRenderScale(r_, scale_, scale_);
    clearCache();
    closeFonts();

    const char* base = SDL_GetBasePath();
    constexpr std::size_t nReg = sizeof(kRegularFonts) / sizeof(kRegularFonts[0]);
    constexpr std::size_t nBold = sizeof(kBoldFonts) / sizeof(kBoldFonts[0]);
    for (int s = 0; s < 4; ++s) {
        const float px = kFontSizes[s] * scale_;
        const bool bold = s == static_cast<int>(ui::TextStyle::BodyBold) || s == static_cast<int>(ui::TextStyle::Title);
        sources_[s] = {};
        TTF_Font* f = bold ? openFirst(kBoldFonts, nBold, px, base, sources_[s].path) : nullptr;
        if (!f) {
            f = openFirst(kRegularFonts, nReg, px, base, sources_[s].path);
            if (f && bold) {
                TTF_SetFontStyle(f, TTF_STYLE_BOLD);  // synthesised bold
                sources_[s].synthBold = true;
            }
        }
        fonts_[s] = f;
    }
    if (!fonts_[0]) SDL_Log("drugie: no TTF font found, using SDL debug font");
    return fonts_[0] != nullptr;
}

void SdlRenderer::clear(ui::Color c) {
    SDL_SetRenderClipRect(r_, nullptr);
    clipStack_.clear();
    SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
    SDL_RenderClear(r_);
}

void SdlRenderer::fillRect(const ui::Rect& rect, ui::Color c) {
    SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
    const SDL_FRect fr{rect.x, rect.y, rect.w, rect.h};
    SDL_RenderFillRect(r_, &fr);
}

void SdlRenderer::fillRoundedRect(const ui::Rect& rect, float radius, ui::Color c) {
    radius = std::min({radius, rect.w / 2, rect.h / 2});
    if (radius < 0.5f) {
        fillRect(rect, c);
        return;
    }
    // Triangle fan: centre + points around the four corner arcs.
    const int seg = std::clamp(static_cast<int>(radius * scale_ / 2.f), 4, 16);
    const SDL_FColor col = toF(c);
    verts_.clear();
    indices_.clear();
    verts_.push_back({{rect.x + rect.w / 2, rect.y + rect.h / 2}, col, {0, 0}});
    const struct {
        float cx, cy, start;
    } corners[4] = {
        {rect.right() - radius, rect.y + radius, -SDL_PI_F / 2},
        {rect.right() - radius, rect.bottom() - radius, 0.f},
        {rect.x + radius, rect.bottom() - radius, SDL_PI_F / 2},
        {rect.x + radius, rect.y + radius, SDL_PI_F},
    };
    for (const auto& k : corners) {
        for (int i = 0; i <= seg; ++i) {
            const float a = k.start + (SDL_PI_F / 2) * static_cast<float>(i) / static_cast<float>(seg);
            verts_.push_back({{k.cx + std::cos(a) * radius, k.cy + std::sin(a) * radius}, col, {0, 0}});
        }
    }
    const int n = static_cast<int>(verts_.size()) - 1;
    for (int i = 1; i <= n; ++i) {
        indices_.push_back(0);
        indices_.push_back(i);
        indices_.push_back(i == n ? 1 : i + 1);
    }
    SDL_RenderGeometry(r_, nullptr, verts_.data(), static_cast<int>(verts_.size()), indices_.data(),
                       static_cast<int>(indices_.size()));
}

void SdlRenderer::drawLine(ui::Vec2 a, ui::Vec2 b, float width, ui::Color c) {
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.001f) return;
    // Extend by half the width so joined segments meet without gaps.
    const float ux = dx / len, uy = dy / len;
    const float hw = width / 2;
    const float nx = -uy * hw, ny = ux * hw;
    const ui::Vec2 a2{a.x - ux * hw * 0.5f, a.y - uy * hw * 0.5f};
    const ui::Vec2 b2{b.x + ux * hw * 0.5f, b.y + uy * hw * 0.5f};
    const SDL_FColor col = toF(c);
    const SDL_Vertex v[4] = {
        {{a2.x + nx, a2.y + ny}, col, {0, 0}},
        {{b2.x + nx, b2.y + ny}, col, {0, 0}},
        {{b2.x - nx, b2.y - ny}, col, {0, 0}},
        {{a2.x - nx, a2.y - ny}, col, {0, 0}},
    };
    const int idx[6] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(r_, nullptr, v, 4, idx, 6);
}

float SdlRenderer::lineHeight(ui::TextStyle style) {
    if (TTF_Font* f = font(style)) return static_cast<float>(TTF_GetFontHeight(f)) / scale_;
    return kDebugChar * 1.5f;
}

ui::Vec2 SdlRenderer::measureText(std::string_view text, ui::TextStyle style) {
    if (text.empty()) return {0.f, lineHeight(style)};
    TTF_Font* f = font(style);
    if (!f) return {static_cast<float>(text.size()) * kDebugChar, lineHeight(style)};
    const std::string key = cacheKey(text, style);
    if (auto it = measureCache_.find(key); it != measureCache_.end()) return it->second;
    int w = 0, h = 0;
    TTF_GetStringSize(f, text.data(), text.size(), &w, &h);
    const ui::Vec2 size{static_cast<float>(w) / scale_, lineHeight(style)};
    if (measureCache_.size() > 8192) measureCache_.clear();
    measureCache_.emplace(key, size);
    return size;
}

void SdlRenderer::drawText(std::string_view text, ui::Vec2 p, ui::TextStyle style, ui::Color c) {
    drawTextScaled(text, p, style, c, 1.f);
}

void SdlRenderer::drawTextScaled(std::string_view text, ui::Vec2 p, ui::TextStyle style, ui::Color c, float scale) {
    if (text.empty() || scale <= 0.f) return;
    TTF_Font* f = font(style);
    if (!f) {
        SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
        std::string s(text);
        SDL_RenderDebugText(r_, p.x, p.y + kDebugChar * 0.25f, s.c_str());
        return;
    }
    const int q = scale == 1.f ? 8 : scaleKey(scale);
    std::string key = cacheKey(text, style);
    if (q != 8) key += "@" + std::to_string(q);
    auto it = textCache_.find(key);
    if (it == textCache_.end()) {
        // Rendered once in white, tinted per draw with colour modulation.
        TTF_Font* rf = q == 8 ? f : scaledFont(style, q);
        SDL_Surface* surf = TTF_RenderText_Blended(rf, text.data(), text.size(), SDL_Color{255, 255, 255, 255});
        if (!surf) return;
        CachedText ct;
        ct.texture = SDL_CreateTextureFromSurface(r_, surf);
        ct.w = static_cast<float>(surf->w) / scale_;
        ct.h = static_cast<float>(surf->h) / scale_;
        ct.q = rf == f ? 8 : q;
        SDL_DestroySurface(surf);
        if (!ct.texture) return;
        SDL_SetTextureBlendMode(ct.texture, SDL_BLENDMODE_BLEND);
        it = textCache_.emplace(key, ct).first;
    }
    CachedText& ct = it->second;
    ct.lastFrame = frame_;
    SDL_SetTextureColorMod(ct.texture, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(ct.texture, c.a);
    if (scale != 1.f) {
        // The texture is at q/8 of the normal size; stretch the small rest.
        const float k = scale * 8.f / static_cast<float>(ct.q);
        const SDL_FRect dst{p.x, p.y, ct.w * k, ct.h * k};
        SDL_RenderTexture(r_, ct.texture, nullptr, &dst);
        return;
    }
    // Snap to the pixel grid to avoid blurry glyphs.
    const float px = std::round(p.x * scale_) / scale_;
    const float py = std::round(p.y * scale_) / scale_;
    const SDL_FRect dst{px, py, ct.w, ct.h};
    SDL_RenderTexture(r_, ct.texture, nullptr, &dst);
}

void SdlRenderer::applyClip() {
    if (clipStack_.empty()) {
        SDL_SetRenderClipRect(r_, nullptr);
        return;
    }
    const ui::Rect& c = clipStack_.back();
    const SDL_Rect rect{static_cast<int>(std::floor(c.x)), static_cast<int>(std::floor(c.y)),
                        static_cast<int>(std::ceil(c.w)), static_cast<int>(std::ceil(c.h))};
    SDL_SetRenderClipRect(r_, &rect);
}

void SdlRenderer::pushClip(const ui::Rect& rect) {
    clipStack_.push_back(clipStack_.empty() ? rect : clipStack_.back().intersection(rect));
    applyClip();
}

void SdlRenderer::popClip() {
    if (!clipStack_.empty()) clipStack_.pop_back();
    applyClip();
}

void SdlRenderer::endFrame() {
    ++frame_;
    if (textCache_.size() < 3000) return;
    for (auto it = textCache_.begin(); it != textCache_.end();) {
        if (frame_ - it->second.lastFrame > 120) {
            SDL_DestroyTexture(it->second.texture);
            it = textCache_.erase(it);
        } else {
            ++it;
        }
    }
}

}  // namespace drugie::platform
