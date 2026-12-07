#pragma once

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <string>
#include <unordered_map>
#include <vector>

#include "drugie/ui/Renderer.hpp"

namespace drugie::platform {

// ui::Renderer on top of SDL_Renderer + SDL3_ttf. Drawing happens in dp:
// the SDL render scale is set to the display scale, and fonts are rasterised
// at the physical pixel size so text stays sharp on high-density screens.
class SdlRenderer final : public ui::Renderer {
public:
    explicit SdlRenderer(SDL_Renderer* renderer);
    ~SdlRenderer() override;

    // (Re)loads fonts for the given dp->pixel scale. Returns false when no
    // TTF font could be found (then SDL's built-in debug font is used).
    bool setScale(float scale);
    float scale() const { return scale_; }

    void clear(ui::Color color) override;
    void fillRect(const ui::Rect& rect, ui::Color color) override;
    void fillRoundedRect(const ui::Rect& rect, float radius, ui::Color color) override;
    void drawLine(ui::Vec2 a, ui::Vec2 b, float width, ui::Color color) override;
    void drawText(std::string_view text, ui::Vec2 topLeft, ui::TextStyle style, ui::Color color) override;
    ui::Vec2 measureText(std::string_view text, ui::TextStyle style) override;
    float lineHeight(ui::TextStyle style) override;
    void drawTextScaled(std::string_view text, ui::Vec2 topLeft, ui::TextStyle style, ui::Color color,
                        float scale) override;
    void pushClip(const ui::Rect& rect) override;
    void popClip() override;

    // Call once per frame (evicts unused cached text textures).
    void endFrame();

private:
    struct CachedText {
        SDL_Texture* texture = nullptr;
        float w = 0.f, h = 0.f;  // dp
        int q = 8;               // rasterised at q/8 of the style's size
        std::uint64_t lastFrame = 0;
    };

    void closeFonts();
    void clearCache();
    TTF_Font* font(ui::TextStyle style) const { return fonts_[static_cast<int>(style)]; }
    TTF_Font* scaledFont(ui::TextStyle style, int key);  // key = scale in eighths
    void applyClip();

    SDL_Renderer* r_;
    float scale_ = 1.f;
    TTF_Font* fonts_[4] = {nullptr, nullptr, nullptr, nullptr};
    struct FontSource {
        std::string path;
        bool synthBold = false;
    };
    FontSource sources_[4];
    std::unordered_map<int, TTF_Font*> scaledFonts_;
    std::unordered_map<std::string, CachedText> textCache_;
    std::unordered_map<std::string, ui::Vec2> measureCache_;
    std::vector<ui::Rect> clipStack_;
    std::vector<SDL_Vertex> verts_;
    std::vector<int> indices_;
    std::uint64_t frame_ = 0;
};

}  // namespace drugie::platform
