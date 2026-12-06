#include "drugie/app/FractalScreen.hpp"

#include <algorithm>
#include <cmath>

#include "drugie/app/App.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/ui/TextLayout.hpp"

namespace drugie::app {

using core::Object;
using core::ObjectId;
using core::ObjectKind;
using ui::Gesture;
using ui::Rect;
using ui::TextStyle;
using ui::Vec2;
namespace th = theme;

namespace {
constexpr float kLabelRef = 70.f;    // disc radius at which labels reach full size
constexpr float kMinLabelScale = 0.5f;

std::size_t noteCount(const core::Document& doc, const ObjectId& id) {
    std::size_t n = 0;
    for (const Object* k : doc.children(id)) n += k->kind == ObjectKind::Note;
    return n;
}

Rect label(ui::Renderer& r, std::string_view text, Vec2 anchorTop, TextStyle style, float scale, float maxW,
           ui::Color color) {
    const std::string s = ui::ellipsize(r, text, style, maxW / scale);
    const Vec2 sz = r.measureText(s, style) * scale;
    const Rect pill{anchorTop.x - sz.x / 2 - 5.f * scale, anchorTop.y, sz.x + 10.f * scale, sz.y + 2.f * scale};
    r.fillRoundedRect(pill, pill.h / 2, th::kBackground.withAlpha(225));
    r.drawTextScaled(s, {pill.x + 5.f * scale, pill.y + 1.f * scale}, style, color, scale);
    return pill;
}
}  // namespace

void FractalScreen::render(ui::Renderer& r, const Rect& vp, const ui::Insets& safe) {
    r.clear(th::kBackground);
    const core::Document& doc = app_.doc();
    const Object* center = doc.find(id_);
    nodes_.clear();
    labels_.clear();
    if (!center) return;

    const float top = vp.y + safe.top + th::kTopBarHeight;
    const float bottom = vp.bottom() - safe.bottom - th::kFabSize - 2 * th::kPad;
    const Rect area{vp.x + safe.left, top, vp.w - safe.left - safe.right, std::max(80.f, bottom - top)};
    const float r0 = std::min(area.w, area.h) / 2 - 22.f;
    nodes_ = fractal::layout(doc, id_, area.center(), r0, 1.5f);
    // Zoom to fill the screen, keeping room for the labels at the sides.
    fractal::fit(nodes_, area.center(), std::min(area.w / 2 - 64.f, area.h / 2 - 32.f));

    const ui::Color nodeColor = th::kindColor(ObjectKind::MindNode);
    const ui::Color centerColor = th::kindColor(center->kind);
    // Edges first, thick near the centre, thinner with every level.
    for (std::size_t i = 1; i < nodes_.size(); ++i) {
        const auto& n = nodes_[i];
        const auto& p = nodes_[static_cast<std::size_t>(n.parent)];
        const auto alpha = static_cast<std::uint8_t>(std::max(90, 210 - 30 * n.depth));
        r.drawLine(p.pos, n.pos, std::clamp(n.bound * 0.05f, 1.f, 4.f), nodeColor.withAlpha(alpha));
    }
    // Nodes.
    for (std::size_t i = 0; i < nodes_.size(); ++i) {
        const auto& n = nodes_[i];
        const float rad = std::max(n.radius, 1.5f);
        if (i == 0) {
            widgets::circle(r, n.pos, rad + 3.f, th::kSurface);
            widgets::circle(r, n.pos, rad, centerColor);
        } else {
            widgets::circle(r, n.pos, rad, nodeColor);
        }
        if (n.hiddenChildren && rad > 3.f) {
            // More branches than can be drawn: three dots beyond the node.
            const Vec2 dir{std::cos(n.angle), std::sin(n.angle)};
            for (int k = 1; k <= 3; ++k)
                widgets::circle(r, n.pos + dir * (rad + 3.f * static_cast<float>(k) + 2.f), 1.f, nodeColor);
        }
        if (const std::size_t notes = noteCount(doc, n.id); notes > 0 && rad > 4.f) {
            const Vec2 b{n.pos.x + rad * 0.75f, n.pos.y - rad * 0.75f};
            widgets::circle(r, b, std::max(3.f, rad * 0.28f), th::kindColor(ObjectKind::Note));
        }
    }
    // Labels on top of everything.
    for (std::size_t i = 0; i < nodes_.size(); ++i) {
        const auto& n = nodes_[i];
        const Object* o = doc.find(n.id);
        if (!o) continue;
        if (i == 0) {
            labels_.emplace_back(0, label(r, widgets::titleOf(*o), {n.pos.x, n.pos.y + n.radius + 6.f},
                                          TextStyle::BodyBold, 1.f, std::max(120.f, n.bound * 0.9f), th::kText));
            continue;
        }
        const float scale = std::min(1.f, n.bound / kLabelRef);
        if (scale < kMinLabelScale) continue;
        labels_.emplace_back(static_cast<int>(i), label(r, widgets::titleOf(*o), {n.pos.x, n.pos.y + n.radius + 3.f},
                                                        TextStyle::Body, scale, std::max(70.f, n.bound * 1.7f),
                                                        th::kText));
    }
    if (nodes_.size() == 1) {
        const std::string_view hint = "Dotknij +, aby dodać odgałęzienie";
        const Vec2 sz = r.measureText(hint, TextStyle::Caption);
        r.drawText(hint, {area.center().x - sz.x / 2, area.center().y + nodes_[0].radius + 40.f}, TextStyle::Caption,
                   th::kTextMuted);
    }

    // Notes / description button (bottom-left).
    const std::size_t notes = noteCount(doc, id_);
    const std::string notesLabel = center->kind == ObjectKind::MindNode
                                       ? "Notatki · " + std::to_string(notes)
                                       : std::string("Opis mapy");
    const float nw = r.measureText(notesLabel, TextStyle::BodyBold).x + 32.f;
    notes_ = {vp.x + safe.left + th::kPad, vp.bottom() - safe.bottom - th::kPad - 44.f - 8.f, nw, 44.f};
    r.fillRoundedRect(notes_, 22.f, th::kSurface);
    widgets::centeredText(r, notes_, notesLabel, TextStyle::BodyBold, th::kindColor(ObjectKind::Note));

    back_ = widgets::topBar(r, doc, id_, vp, safe, app_.canGoBack(), 48.f);
    info_ = {vp.right() - safe.right - 52.f, vp.y + safe.top + 6.f, 44.f, 44.f};
    widgets::infoButton(r, info_);
    fab_ = widgets::fab(r, vp, safe);
}

int FractalScreen::nodeAt(Vec2 p) const {
    for (auto it = labels_.rbegin(); it != labels_.rend(); ++it) {
        if (it->second.inset(-2.f).contains(p)) return it->first;
    }
    int best = -1;
    float bestScore = 1e9f;
    for (std::size_t i = 0; i < nodes_.size(); ++i) {
        const auto& n = nodes_[i];
        const float hitR = std::max(n.radius + 4.f, 18.f);
        const float d = std::hypot(p.x - n.pos.x, p.y - n.pos.y);
        if (d > hitR) continue;
        // Prefer the node whose centre is closest relative to its size.
        const float score = d / hitR;
        if (score < bestScore) {
            bestScore = score;
            best = static_cast<int>(i);
        }
    }
    return best;
}

void FractalScreen::showActions(const ObjectId& id, bool isCenter) {
    const Object* o = app_.doc().find(id);
    if (!o) return;
    std::vector<Action> actions;
    if (!isCenter) actions.push_back({"Otwórz odgałęzienia", [this, id] { app_.navigateTo(id); }});
    actions.push_back({"Dodaj odgałęzienie", [this, id] { app_.createAndName(id, ObjectKind::MindNode); }});
    actions.push_back({"Zmień nazwę", [this, id] { app_.editTitle(id); }});
    actions.push_back({o->kind == ObjectKind::MindNode ? "Treść, linki i notatki" : "Opis i linki",
                       [this, id] { app_.openDetails(id); }});
    if (o->kind == ObjectKind::MindNode)
        actions.push_back({"Dodaj notatkę", [this, id] { app_.createAndName(id, ObjectKind::Note); }});
    actions.push_back({"Usuń", [this, id] { app_.removeObject(id); }, true});
    app_.showActions(widgets::titleOf(*o), std::move(actions));
}

void FractalScreen::onGesture(const Gesture& g) {
    if (g.type == Gesture::Type::Tap) {
        if (back_.contains(g.pos)) {
            app_.back();
        } else if (info_.contains(g.pos) || notes_.contains(g.pos)) {
            app_.openDetails(id_);
        } else if (fab_.contains(g.pos)) {
            app_.createAndName(id_, ObjectKind::MindNode);
        } else if (const int i = nodeAt(g.pos); i == 0) {
            app_.openDetails(id_);
        } else if (i > 0) {
            app_.navigateTo(nodes_[static_cast<std::size_t>(i)].id);
        }
    } else if (g.type == Gesture::Type::LongPress) {
        if (const int i = nodeAt(g.pos); i >= 0) showActions(nodes_[static_cast<std::size_t>(i)].id, i == 0);
    }
}

}  // namespace drugie::app
