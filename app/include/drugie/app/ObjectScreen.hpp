#pragma once
// The inner view of any object ("widok wewnętrzny"). The start screen is this
// same screen showing the root task, so everything that works on the start
// screen works at every level of nesting.
//
// Layout (top to bottom): top bar with back + breadcrumb, header card (kind,
// title, done/date), body card (description with tappable links), relations
// (outgoing links + "mentioned in"), and the children as tiles that can be
// reordered by long-press + drag (drop on the red zone to delete).

#include <optional>
#include <vector>

#include "drugie/core/Document.hpp"
#include "drugie/ui/Gestures.hpp"
#include "drugie/ui/Renderer.hpp"
#include "drugie/ui/Scroller.hpp"
#include "drugie/ui/TextLayout.hpp"

namespace drugie::app {

class App;

class ObjectScreen {
public:
    explicit ObjectScreen(App& app) : app_(app) {}

    void show(const core::ObjectId& id, float scroll);
    float scrollOffset() const { return scroller_.offset; }
    const core::ObjectId& objectId() const { return id_; }

    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe);
    void onGesture(const ui::Gesture& g);
    void onScroll(const ui::ScrollEvent& e);
    void update(float dt);
    bool isAnimating() const { return scroller_.animating() || drag_.has_value(); }
    bool cancelDrag();

private:
    struct Hit {
        enum class Kind { Back, Fab, Title, Done, Body, Link, Relation, AddRelation, Tile, TileDone };
        Kind kind;
        ui::Rect rect;        // screen coordinates
        core::ObjectId id;    // target object, if any
    };
    struct TileSlot {
        core::ObjectId id;
        ui::Rect rect;        // content coordinates
    };
    struct Drag {
        core::ObjectId id;
        float grabOffsetY = 0.f;  // finger y minus tile top, in content coordinates
        float fingerY = 0.f;      // screen
        std::size_t fromIndex = 0;
        std::size_t dropIndex = 0;
        bool overDelete = false;
    };

    // Rendering helpers; each returns the height it used.
    float drawHeader(ui::Renderer& r, const core::Object& o, float x, float y, float w);
    float drawBody(ui::Renderer& r, const core::Object& o, float x, float y, float w);
    float drawRelations(ui::Renderer& r, const core::Object& o, float x, float y, float w);
    void drawTile(ui::Renderer& r, const core::Object& child, const ui::Rect& rect, bool lifted);
    void drawTopBar(ui::Renderer& r, const core::Object& o);
    void drawFab(ui::Renderer& r);
    std::vector<const core::Object*> orderedChildren(const core::Object& o) const;
    std::size_t computeDropIndex() const;

    void addHit(Hit::Kind kind, const ui::Rect& contentRect, core::ObjectId id = {});
    std::optional<Hit> hitTest(ui::Vec2 p) const;

    App& app_;
    core::ObjectId id_;
    ui::Scroller scroller_;
    ui::Rect viewport_{};
    ui::Insets safe_{};
    float contentTop_ = 0.f;  // screen y where scrolled content starts
    std::vector<Hit> hits_;
    std::vector<TileSlot> slots_;
    ui::Rect deleteZone_{};
    std::optional<Drag> drag_;
};

}  // namespace drugie::app
