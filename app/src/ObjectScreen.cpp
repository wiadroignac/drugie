#include "drugie/app/ObjectScreen.hpp"

#include <algorithm>
#include <cmath>

#include "drugie/app/App.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/core/Views.hpp"
#include "drugie/ui/AlphaRenderer.hpp"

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
constexpr float kStep = th::kTileHeight + th::kTileGap;

std::string_view bodyLabel(ObjectKind kind) {
    switch (kind) {
        case ObjectKind::Note: return "Treść notatki";
        case ObjectKind::MindNode: return "Treść myśli";
        default: return "Opis";
    }
}

std::string firstLine(const std::string& s) {
    std::string out;
    for (const core::TextSegment& seg : core::splitLinks(s)) out += seg.link ? seg.text : seg.text;
    auto nl = out.find('\n');
    return nl == std::string::npos ? out : out.substr(0, nl);
}
}  // namespace

std::vector<ObjectKind> ObjectScreen::tileKinds(const Object& o) const {
    const auto allowed = core::allowedChildren(o.kind);
    std::vector<ObjectKind> out(allowed.begin(), allowed.end());
    switch (o.kind) {
        case ObjectKind::Task:
        case ObjectKind::MindMap: return {};                  // shown on the canvas / fractal
        case ObjectKind::MindNode: return {ObjectKind::Note};  // sub-thoughts live in the fractal
        default: return out;
    }
}

// ---- hit testing ------------------------------------------------------------------

void ObjectScreen::addHit(Hit::Kind kind, const Rect& contentRect, ObjectId id) {
    Rect screen = contentRect.translated(0.f, contentTop_ - scroller_.offset);
    // Content hidden under the top bar is not tappable.
    const Rect visible{viewport_.x, contentTop_, viewport_.w, viewport_.bottom() - contentTop_};
    screen = screen.intersection(visible);
    if (screen.w > 0 && screen.h > 0) hits_.push_back({kind, screen, std::move(id)});
}

std::optional<ObjectScreen::Hit> ObjectScreen::hitTest(Vec2 p) const {
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (it->rect.contains(p)) return *it;
    }
    return std::nullopt;
}

// ---- rendering ----------------------------------------------------------------------

std::vector<const Object*> ObjectScreen::orderedChildren(const Object& o) const {
    auto kids = app_.doc().children(o.id);
    const auto kinds = tileKinds(o);
    std::erase_if(kids, [&](const Object* k) { return std::find(kinds.begin(), kinds.end(), k->kind) == kinds.end(); });
    if (o.kind == ObjectKind::Calendar) {
        std::stable_sort(kids.begin(), kids.end(), [](const Object* a, const Object* b) {
            const auto sa = a->schedule ? a->schedule->startMs : 0;
            const auto sb = b->schedule ? b->schedule->startMs : 0;
            return sa < sb;
        });
    }
    return kids;
}

void ObjectScreen::render(ui::Renderer& r, const Rect& viewport, const ui::Insets& safe) {
    viewport_ = viewport;
    safe_ = safe;
    hits_.clear();
    slots_.clear();
    r.clear(th::kBackground);

    const Object* o = app_.doc().find(id_);
    if (!o) return;

    contentTop_ = viewport.y + safe.top + th::kTopBarHeight;
    scroller_.viewHeight = viewport.bottom() - contentTop_;
    const float x = viewport.x + safe.left + th::kPad;
    const float w = viewport.w - safe.left - safe.right - 2 * th::kPad;
    const float off = contentTop_ - scroller_.offset;  // content y -> screen y

    r.pushClip({viewport.x, contentTop_, viewport.w, scroller_.viewHeight});

    float y = th::kPad;
    y += drawHeader(r, *o, x, y, w) + 12.f;
    y += drawBody(r, *o, x, y, w) + 12.f;
    y += drawRelations(r, *o, x, y, w);
    y += drawSettings(r, *o, x, y, w);
    y += drawExtras(r, *o, x, y, w);

    const auto kinds = tileKinds(*o);
    if (!kinds.empty()) {
        auto kids = orderedChildren(*o);
        std::string label = "Zawartość · " + th::elementCount(kids.size());
        r.drawText(label, {x + 4.f, off + y}, TextStyle::Caption, th::kTextMuted);
        y += r.lineHeight(TextStyle::Caption) + 8.f;

        const float tilesTop = y;
        for (std::size_t i = 0; i < kids.size(); ++i)
            slots_.push_back({kids[i]->id, {x, tilesTop + static_cast<float>(i) * kStep, w, th::kTileHeight}});

        if (kids.empty()) {
            std::string hint = "Pusto. Dotknij +, aby dodać: ";
            bool first = true;
            for (ObjectKind k : kinds) {
                if (!first) hint += ", ";
                hint += std::string(core::kindDisplayName(k));
                first = false;
            }
            auto block = ui::layoutRuns(r, {{hint, th::kTextMuted}}, TextStyle::Body, w - 32.f);
            const Rect card{x, off + y, w, block.height + 32.f};
            r.fillRoundedRect(card, th::kRadius, th::kSurfaceAlt);
            ui::drawTextBlock(r, block, {card.x + 16.f, card.y + 16.f}, TextStyle::Body);
            y += card.h;
        } else if (drag_) {
            std::size_t k = 0;
            for (const Object* child : kids) {
                if (child->id == drag_->id) continue;
                const std::size_t slot = k < drag_->dropIndex ? k : k + 1;
                const Rect tile{x, off + tilesTop + static_cast<float>(slot) * kStep, w, th::kTileHeight};
                if (child->id == drag_->into)  // about to go inside this one
                    r.fillRoundedRect(tile.inset(-4.f), th::kRadius + 4.f, th::kAccent.withAlpha(90));
                drawTile(r, *child, tile, false);
                ++k;
            }
            y += static_cast<float>(kids.size()) * kStep - th::kTileGap;
        } else {
            for (std::size_t i = 0; i < kids.size(); ++i) {
                const Rect content = slots_[i].rect;
                drawTile(r, *kids[i], content.translated(0.f, off), false);
                addHit(Hit::Kind::Tile, content, kids[i]->id);
                if (widgets::hasCheckbox(app_.doc(), *kids[i])) {
                    addHit(Hit::Kind::TileDone, {content.right() - 56.f, content.y, 56.f, content.h}, kids[i]->id);
                }
            }
            y += static_cast<float>(kids.size()) * kStep - th::kTileGap;
        }
    }

    // Deleting the element (asks first); not the root nor the timeline.
    if (o->id != core::kRootId && o->kind != ObjectKind::Timeline) {
        y += 24.f;
        const Rect del{x, y, w, th::kRowHeight};
        const Rect dr = del.translated(0, off);
        r.fillRoundedRect(dr, 12.f, th::kDanger.withAlpha(28));
        widgets::centeredText(r, dr, "Usuń", TextStyle::BodyBold, th::kDanger);
        addHit(Hit::Kind::Delete, del, o->id);
        y += del.h;
    }

    y += th::kPad + th::kFabSize + safe.bottom + th::kPad;
    scroller_.contentHeight = y;
    if (!drag_) scroller_.clamp();

    if (drag_) {
        if (const Object* lifted = app_.doc().find(drag_->id)) {
            const float top = drag_->fingerY - drag_->grabOffsetY;
            ui::AlphaRenderer faded(r, widgets::kDraggedOpacity);  // see-through: what is under it shows
            drawTile(faded, *lifted, {x, top, w, th::kTileHeight}, true);
        }
    }
    r.popClip();

    drawTopBar(r, *o);
    if (drag_) {
        const bool canPull = app_.outerHome(drag_->id, id_).has_value();
        dragBar_ = widgets::dragBar(r, {viewport.x, viewport.y, viewport.w, contentTop_ - viewport.y}, safe,
                                    drag_->zone, canPull, canPull ? app_.pullOutLabel(drag_->id, id_) : std::string());
    } else if (!kinds.empty()) {
        drawFab(r);
    }
}

float ObjectScreen::drawHeader(ui::Renderer& r, const Object& o, float x, float y, float w) {
    const float off = contentTop_ - scroller_.offset;
    const bool isRoot = o.id == core::kRootId;
    const bool hasDone = widgets::hasCheckbox(app_.doc(), o) && !isRoot;
    const float inner = w - 32.f - (hasDone ? 44.f : 0.f);

    std::string kindLine(core::kindDisplayName(o.kind));
    const float capH = r.lineHeight(TextStyle::Caption);
    const std::string title = o.title.empty() ? std::string(th::defaultTitle(o.kind)) : o.title;
    auto block = ui::layoutRuns(r, {{title, o.done ? th::kTextMuted : th::kText}}, TextStyle::Title, inner);

    const std::string meta = widgets::scheduleText(app_.doc(), o);
    const float h = 16.f + capH + 4.f + block.height + (meta.empty() ? 0.f : capH + 4.f) + 16.f;
    const Rect card{x, off + y, w, h};
    r.fillRoundedRect(card.translated(0, 2), th::kRadius, th::kShadow);
    r.fillRoundedRect(card, th::kRadius, th::kSurface);
    r.fillRoundedRect({card.x, card.y, 6.f, card.h}, 3.f, th::kindColor(o.kind));

    r.drawText(kindLine, {card.x + 16.f, card.y + 16.f}, TextStyle::Caption, th::kindColor(o.kind));
    ui::drawTextBlock(r, block, {card.x + 16.f, card.y + 20.f + capH}, TextStyle::Title);
    if (!meta.empty())
        r.drawText(meta, {card.x + 16.f, card.y + 24.f + capH + block.height}, TextStyle::Caption, th::kTextMuted);

    addHit(Hit::Kind::Title, {x, y, w - (hasDone ? 56.f : 0.f), h});
    titleRect_ = hits_.empty() ? Rect{} : hits_.back().rect;
    if (hasDone) {
        const Rect box{card.right() - 16.f - 30.f, card.y + (h - 30.f) / 2, 30.f, 30.f};
        widgets::checkbox(r, box, o.done, th::kindColor(o.kind));
        addHit(Hit::Kind::Done, {x + w - 60.f, y, 60.f, h}, o.id);
    }
    return h;
}

float ObjectScreen::drawBody(ui::Renderer& r, const Object& o, float x, float y, float w) {
    const float off = contentTop_ - scroller_.offset;
    const float capH = r.lineHeight(TextStyle::Caption);

    std::vector<ui::TextRun> runs;
    std::vector<ObjectId> targets;
    if (o.body.empty()) {
        runs.push_back({"Dotknij, aby dodać tekst i linki do innych obiektów…", th::kTextMuted});
    } else {
        for (const core::TextSegment& seg : core::splitLinks(o.body)) {
            if (!seg.link) {
                runs.push_back({seg.text, th::kText});
                continue;
            }
            const Object* target = app_.doc().find(*seg.link);
            std::string label = target ? (target->title.empty() ? std::string(th::defaultTitle(target->kind))
                                                                : target->title)
                                       : (seg.text.empty() ? "usunięty obiekt" : seg.text);
            runs.push_back({label, target ? th::kLink : th::kTextMuted, static_cast<int>(targets.size()), true});
            targets.push_back(*seg.link);
        }
    }
    auto block = ui::layoutRuns(r, runs, TextStyle::Body, w - 32.f);
    const float h = 14.f + capH + 6.f + block.height + 16.f;
    const Rect card{x, off + y, w, h};
    r.fillRoundedRect(card, th::kRadius, th::kSurface);
    r.drawText(bodyLabel(o.kind), {card.x + 16.f, card.y + 14.f}, TextStyle::Caption, th::kTextMuted);
    const Vec2 origin{card.x + 16.f, card.y + 20.f + capH};
    ui::drawTextBlock(r, block, origin, TextStyle::Body);

    addHit(Hit::Kind::Body, {x, y, w, h}, o.id);
    const float lh = r.lineHeight(TextStyle::Body);
    for (const ui::PlacedFragment& f : block.fragments) {
        if (f.tag < 0) continue;
        const Rect content{origin.x + f.pos.x, y + 20.f + capH + f.pos.y, f.width, lh};
        addHit(Hit::Kind::Link, content.inset(-2.f, -4.f), targets[static_cast<std::size_t>(f.tag)]);
    }
    return h;
}

float ObjectScreen::drawRelations(ui::Renderer& r, const Object& o, float x, float y, float w) {
    const float off = contentTop_ - scroller_.offset;
    const auto outgoing = app_.doc().outgoingLinks(o.id);
    const auto incoming = app_.doc().backlinks(o.id);
    const float start = y;

    r.drawText("Powiązania", {x + 4.f, off + y}, TextStyle::Caption, th::kTextMuted);
    y += r.lineHeight(TextStyle::Caption) + 8.f;

    auto row = [&](const ObjectId& id, bool outgoingLink) {
        const Object* t = app_.doc().find(id);
        if (!t) return;
        const Rect content{x, y, w, th::kRowHeight};
        const Rect rr = content.translated(0, off);
        r.fillRoundedRect(rr, 10.f, th::kSurface);
        // Drawn arrow (system fonts on phones often lack arrow glyphs).
        widgets::arrow(r, {rr.x + 24.f, rr.center().y}, outgoingLink, th::kTextMuted);
        const float tx = rr.x + 42.f;
        const float lh = r.lineHeight(TextStyle::Body);
        const std::string kind(core::kindDisplayName(t->kind));
        const float kw = r.measureText(kind, TextStyle::Caption).x;
        const float removeW = 44.f;
        const std::string title =
            ui::ellipsize(r, t->title.empty() ? th::defaultTitle(t->kind) : t->title, TextStyle::Body,
                          rr.right() - tx - kw - 28.f - removeW);
        r.drawText(title, {tx, rr.center().y - lh / 2}, TextStyle::Body, th::kLink);
        r.drawText(kind, {rr.right() - removeW - 4.f - kw, rr.center().y - r.lineHeight(TextStyle::Caption) / 2},
                   TextStyle::Caption, th::kTextMuted);
        r.fillRect({rr.right() - removeW, rr.y + 10.f, 1.f, rr.h - 20.f}, th::kDivider);
        widgets::cross(r, {rr.right() - removeW / 2, rr.center().y}, 5.f, th::kTextMuted);
        addHit(Hit::Kind::Relation, content, id);
        // Added after the row, so it wins the hit test.
        const std::size_t before = hits_.size();
        addHit(Hit::Kind::RemoveRelation, {content.right() - removeW, content.y, removeW, content.h}, id);
        if (hits_.size() > before) hits_.back().outgoing = outgoingLink;
        y += th::kRowHeight + 6.f;
    };
    for (const ObjectId& id : outgoing) row(id, true);
    for (const ObjectId& id : incoming) row(id, false);

    const Rect btn{x, y, w, th::kRowHeight};
    const Rect br = btn.translated(0, off);
    r.fillRoundedRect(br, 10.f, th::kSurfaceAlt);
    const std::string_view label = "+  Dodaj powiązanie";
    const Vec2 sz = r.measureText(label, TextStyle::BodyBold);
    r.drawText(label, {br.x + 16.f, br.center().y - sz.y / 2}, TextStyle::BodyBold, th::kAccent);
    addHit(Hit::Kind::AddRelation, btn, o.id);
    y += th::kRowHeight + 16.f;
    return y - start;
}

float ObjectScreen::drawSettings(ui::Renderer& r, const Object& o, float x, float y, float w) {
    struct Row {
        std::string label;
        int value = 0;
        std::string note;
        core::ObjectId key;  // which setting the - / + buttons change (empty: the only one)
    };
    std::vector<Row> rows;
    if (o.kind == ObjectKind::TaskList) {
        rows.push_back({"Wiersze na kanwie", widgets::listRows(o), {}, {}});
    } else if (o.kind == ObjectKind::Calendar) {
        rows.push_back({"Tygodnie na kanwie", widgets::calendarWeeks(o), {}, {}});
    } else if (o.kind == ObjectKind::Agenda) {
        rows.push_back({"Wiersze na kanwie", widgets::agendaRows(o), {}, {}});
    } else if (o.kind == ObjectKind::Timetable) {
        rows.push_back({"Długość (dni)", core::cycleDaysOf(o), "Po tylu dniach rozkład zaczyna się od nowa", {}});
    } else if (o.kind == ObjectKind::Timeline) {
        const int fade = widgets::fadeHours(o);
        rows.push_back({"Przeszłość znika po (h)", fade,
                        fade >= 24 ? "24 h: nic nie znika" : "Wydarzenia i zadania znikają tyle godzin po swoim czasie",
                        "fade"});
        rows.push_back({"Nowy dzień od godziny", o.dayStartHour, "O tej godzinie oś przechodzi do następnego dnia",
                        "dayStart"});
    } else {
        return 0.f;
    }
    const float off = contentTop_ - scroller_.offset;
    const float start = y;
    r.drawText("Ustawienia", {x + 4.f, off + y}, TextStyle::Caption, th::kTextMuted);
    y += r.lineHeight(TextStyle::Caption) + 8.f;
    const float lh = r.lineHeight(TextStyle::Body);
    for (const Row& row : rows) {
        const Rect content{x, y, w, th::kRowHeight + 8.f};
        const Rect rr = content.translated(0, off);
        r.fillRoundedRect(rr, 10.f, th::kSurface);
        const float bw = 40.f;
        const Rect plus{rr.right() - 8.f - bw, rr.y + 6.f, bw, rr.h - 12.f};
        const Rect num{plus.x - 44.f, rr.y, 44.f, rr.h};
        const Rect minus{num.x - bw, plus.y, bw, plus.h};
        r.drawText(ui::ellipsize(r, row.label, TextStyle::Body, minus.x - 8.f - (rr.x + 16.f)),
                   {rr.x + 16.f, rr.center().y - lh / 2}, TextStyle::Body, th::kText);
        widgets::button(r, minus, "-", false);
        widgets::centeredText(r, num, std::to_string(row.value), TextStyle::BodyBold, th::kText);
        widgets::button(r, plus, "+", false);
        addHit(Hit::Kind::SettingMinus, minus.translated(0, -off), row.key);
        addHit(Hit::Kind::SettingPlus, plus.translated(0, -off), row.key);
        y += content.h;
        if (!row.note.empty()) {
            y += 4.f;
            r.drawText(row.note, {x + 4.f, off + y}, TextStyle::Caption, th::kTextMuted);
            y += r.lineHeight(TextStyle::Caption);
        }
        y += 10.f;
    }
    y += 6.f;
    return y - start;
}

float ObjectScreen::drawExtras(ui::Renderer& r, const Object& o, float x, float y, float w) {
    const core::Document& doc = app_.doc();
    const float off = contentTop_ - scroller_.offset;
    const float start = y;
    const float lh = r.lineHeight(TextStyle::Body), capH = r.lineHeight(TextStyle::Caption);
    auto caption = [&](std::string_view text) {
        r.drawText(text, {x + 4.f, off + y}, TextStyle::Caption, th::kTextMuted);
        y += capH + 8.f;
    };
    auto note = [&](std::string_view text) {
        auto block = ui::layoutRuns(r, {{std::string(text), th::kTextMuted}}, TextStyle::Body, w - 32.f);
        const Rect card{x, off + y, w, block.height + 24.f};
        r.fillRoundedRect(card, 10.f, th::kSurfaceAlt);
        ui::drawTextBlock(r, block, {card.x + 16.f, card.y + 12.f}, TextStyle::Body);
        y += card.h + 6.f;
    };
    // A row with a checkbox: tapping it toggles `id` in the selection.
    auto choice = [&](const ObjectId& id, std::string_view title, std::string_view sub, bool on) {
        const Rect content{x, y, w, th::kRowHeight + 4.f};
        const Rect rr = content.translated(0, off);
        r.fillRoundedRect(rr, 10.f, th::kSurface);
        widgets::checkbox(r, {rr.x + 14.f, rr.center().y - 11.f, 22.f, 22.f}, on, th::kindColor(o.kind));
        const float tx = rr.x + 48.f, sw = sub.empty() ? 0.f : r.measureText(sub, TextStyle::Caption).x + 12.f;
        r.drawText(ui::ellipsize(r, title, TextStyle::Body, rr.right() - tx - sw - 12.f), {tx, rr.center().y - lh / 2},
                   TextStyle::Body, th::kText);
        if (!sub.empty())
            r.drawText(sub, {rr.right() - sw, rr.center().y - capH / 2}, TextStyle::Caption, th::kTextMuted);
        addHit(Hit::Kind::Choice, content, id);
        y += content.h + 6.f;
    };

    if (o.kind == ObjectKind::Agenda) {
        const auto items = core::agendaItems(doc, o.id, doc.now());
        caption("Terminy · " + th::elementCount(items.size()));
        if (items.empty()) note("Brak nadchodzących terminów w zaznaczonych elementach.");
        for (const Object* t : items) {
            const Rect content{x, y, w, th::kRowHeight};
            const Rect rr = content.translated(0, off);
            r.fillRoundedRect(rr, 10.f, th::kSurface);
            const bool late = t->kind == ObjectKind::Task && t->schedule->startMs < doc.now();
            const std::string when = widgets::whenLabel(*t->schedule, doc.now());
            const float ww = std::max(96.f, r.measureText(when, TextStyle::Caption).x + 12.f);
            r.drawText(when, {rr.x + 14.f, rr.center().y - capH / 2}, TextStyle::Caption,
                       late ? th::kDanger : th::kTextMuted);
            const float tx = rr.x + 14.f + ww;
            r.drawText(ui::ellipsize(r, widgets::titleOf(*t), TextStyle::Body, rr.right() - tx - 12.f),
                       {tx, rr.center().y - lh / 2}, TextStyle::Body, t->done ? th::kTextMuted : th::kText);
            addHit(Hit::Kind::Tile, content, t->id);
            y += content.h + 6.f;
        }
        y += 10.f;
        const auto candidates = core::agendaCandidates(doc, o.id);
        caption("Źródła: elementy obok (także dodane później)");
        if (candidates.empty()) note("Obok tej listy nie ma jeszcze nic.");
        for (const ObjectId& id : candidates) {
            const Object* c = doc.find(id);
            if (c) choice(id, widgets::titleOf(*c), core::kindDisplayName(c->kind), core::agendaUses(o, id));
        }
        y += 10.f;
    } else if (o.kind == ObjectKind::Calendar) {
        const auto above = core::calendarsAbove(doc, o.id);
        caption("Pokazuje też zadania kalendarzy wyżej");
        if (above.empty()) {
            note("Nad tym kalendarzem nie ma innych.");
        } else {
            std::string names;
            for (const ObjectId& id : above)
                if (const Object* c = doc.find(id)) names += (names.empty() ? "" : ", ") + widgets::titleOf(*c);
            note(names);
        }
        y += 4.f;
        const auto below = core::calendarsBelow(doc, o.id);
        caption("Kalendarze niżej: zaznacz, by pokazać ich zadania");
        if (below.empty()) note("Pod tym kalendarzem nie ma innych.");
        for (const ObjectId& id : below) {
            const Object* c = doc.find(id);
            if (!c) continue;
            const Object* p = doc.find(c->parent);
            const bool on = std::find(o.selection.begin(), o.selection.end(), id) != o.selection.end();
            choice(id, widgets::titleOf(*c), p ? "w: " + widgets::titleOf(*p) : std::string(), on);
        }
        y += 10.f;
    } else if (o.kind == ObjectKind::Timeline) {
        caption("Rozkłady zajęć: zaznaczone powtarzają się na osi");
        const auto small = [&](const Rect& rr, std::string_view label, ui::Color color) {
            r.fillRoundedRect(rr, rr.h / 2, th::kSurfaceAlt);
            widgets::centeredText(r, rr, label, TextStyle::Caption, color);
        };
        for (const Object* tt : doc.children(o.id)) {
            if (tt->kind != ObjectKind::Timetable) continue;
            const bool on = core::isTimetableActive(doc, tt->id);
            const Rect content{x, y, w, 2 * th::kRowHeight};
            const Rect rr = content.translated(0, off);
            r.fillRoundedRect(rr, 10.f, th::kSurface);
            // The checkbox switches it on and off; the name opens it.
            const Rect box{rr.x + 14.f, rr.y + th::kRowHeight / 2 - 11.f, 22.f, 22.f};
            widgets::checkbox(r, box, on, th::kindColor(ObjectKind::Timetable));
            addHit(Hit::Kind::Choice, {content.x, content.y, 48.f, th::kRowHeight}, tt->id);
            const std::string days = th::elementCount(doc.children(tt->id).size()) + " · " +
                                     std::to_string(core::cycleDaysOf(*tt)) + " dni";
            const float dw = r.measureText(days, TextStyle::Caption).x + 12.f;
            r.drawText(ui::ellipsize(r, widgets::titleOf(*tt), TextStyle::BodyBold, rr.w - 48.f - dw - 12.f),
                       {rr.x + 48.f, rr.y + th::kRowHeight / 2 - lh / 2}, TextStyle::BodyBold, th::kText);
            r.drawText(days, {rr.right() - dw, rr.y + th::kRowHeight / 2 - capH / 2}, TextStyle::Caption, th::kTextMuted);
            addHit(Hit::Kind::Tile, {content.x + 48.f, content.y, content.w - 48.f, th::kRowHeight}, tt->id);
            // Its start day, and calling it off for a while.
            const core::TimeMs start = core::timetableStart(*tt);
            const std::string from = "od " + widgets::whenLabel(core::Schedule{start, start, true}, doc.now());
            const float bh = 30.f, by = th::kRowHeight + (th::kRowHeight - bh) / 2;
            const Rect fromBtn{content.x + 48.f, content.y + by, r.measureText(from, TextStyle::Caption).x + 24.f, bh};
            small(fromBtn.translated(0, off), from, th::kAccent);
            addHit(Hit::Kind::TimetableStart, fromBtn, tt->id);
            // Days it is called off, marked on a month (from day to day, several stretches).
            std::size_t offDays = 0;
            for (const auto& [from, to] : tt->pauses)
                offDays += static_cast<std::size_t>(std::llround(static_cast<double>(to - from) / core::kDayMs));
            const std::string label = offDays ? "odwołany: " + std::to_string(offDays) + (offDays == 1 ? " dzień" : " dni")
                                              : std::string("Odwołaj na czas…");
            const Rect pb{fromBtn.right() + 8.f, content.y + by,
                          std::min(r.measureText(label, TextStyle::Caption).x + 24.f, content.right() - fromBtn.right() - 56.f), bh};
            small(pb.translated(0, off), label, offDays ? th::kDanger : th::kTextMuted);
            addHit(Hit::Kind::TimetablePause, pb, tt->id);
            if (offDays) {  // × : all back on
                const Rect xb{pb.right() + 4.f, content.y + by, 36.f, bh};
                widgets::cross(r, xb.translated(0, off).center(), 5.f, th::kTextMuted);
                addHit(Hit::Kind::TimetableResume, xb, tt->id);
            }
            y += content.h + 6.f;
        }
        const Rect add{x, y, w, th::kRowHeight};
        const Rect ar = add.translated(0, off);
        r.fillRoundedRect(ar, 10.f, th::kSurfaceAlt);
        r.drawText("+  Nowy rozkład", {ar.x + 16.f, ar.center().y - lh / 2}, TextStyle::BodyBold, th::kAccent);
        addHit(Hit::Kind::NewTimetable, add, o.id);
        y += add.h + 16.f;
    } else if (const Object* parent = doc.find(o.parent);
               o.kind == ObjectKind::Task && o.schedule && !(parent && parent->kind == ObjectKind::Timetable)) {
        // A dated task: from when it shows in "Terminy" and the agendas (not on the timeline).
        caption("Początek wyświetlania (w terminach i listach terminów)");
        const Rect row{x, y, w, th::kRowHeight};
        const Rect rr = row.translated(0, off);
        r.fillRoundedRect(rr, 10.f, th::kSurfaceAlt);
        const std::string label = o.anchorMs ? "Pokazuj od " + widgets::whenLabel(core::Schedule{o.anchorMs, o.anchorMs, true}, doc.now())
                                             : std::string("Pokazuj od razu (ustaw dzień)");
        r.drawText(label, {rr.x + 16.f, rr.center().y - lh / 2}, TextStyle::BodyBold, th::kAccent);
        addHit(Hit::Kind::DisplayStart, row, o.id);
        if (o.anchorMs) {
            const Rect clear{row.right() - 48.f, row.y, 48.f, row.h};
            widgets::cross(r, clear.translated(0, off).center(), 6.f, th::kTextMuted);
            addHit(Hit::Kind::ClearDisplayStart, clear, o.id);
        }
        y += row.h + 16.f;
    } else if (o.kind == ObjectKind::Event) {
        const Rect btn{x, y, w, th::kRowHeight};
        const Rect br = btn.translated(0, off);
        r.fillRoundedRect(br, 10.f, th::kSurfaceAlt);
        r.drawText("Zmień czas", {br.x + 16.f, br.center().y - lh / 2}, TextStyle::BodyBold, th::kAccent);
        addHit(Hit::Kind::EditTime, btn, o.id);
        y += th::kRowHeight + 16.f;
    }
    return y - start;
}

void ObjectScreen::drawTile(ui::Renderer& r, const Object& child, const Rect& rect, bool lifted) {
    if (lifted) {
        r.fillRoundedRect(rect.translated(0, 6).inset(-2.f), th::kRadius + 2.f, th::kShadow.withAlpha(60));
    } else {
        r.fillRoundedRect(rect.translated(0, 2), th::kRadius, th::kShadow);
    }
    r.fillRoundedRect(rect, th::kRadius, th::kSurface);
    const ui::Color kc = th::kindColor(child.kind);

    const bool hasDone = widgets::hasCheckbox(app_.doc(), child);
    const float tx = rect.x + 16.f;
    const float avail = rect.right() - tx - (hasDone ? 56.f : 16.f);

    std::string sub;
    auto append = [&](const std::string& part) {
        if (part.empty()) return;
        if (!sub.empty()) sub += " · ";
        sub += part;
    };
    const std::size_t count = app_.doc().children(child.id).size();
    if (child.kind == ObjectKind::Task) {
        if (child.schedule) append(core::formatLocalDateTime(child.schedule->startMs));
        if (count) append(th::elementCount(count));
        if (child.done) append("zrobione");
        if (sub.empty()) append(child.body.empty() ? "Zadanie" : firstLine(child.body));
    } else if (child.kind == ObjectKind::Note || child.kind == ObjectKind::MindNode) {
        append(child.body.empty() ? std::string(core::kindDisplayName(child.kind)) : firstLine(child.body));
    } else {
        append(std::string(core::kindDisplayName(child.kind)));
        append(th::elementCount(count));
    }

    const std::string title = ui::ellipsize(
        r, child.title.empty() ? th::defaultTitle(child.kind) : child.title, TextStyle::Body, avail);
    const float lh = r.lineHeight(TextStyle::Body);
    const float ch = r.lineHeight(TextStyle::Caption);
    const float ty = rect.center().y - (lh + ch) / 2;
    r.drawText(title, {tx, ty}, TextStyle::Body, child.done ? th::kTextMuted : th::kText);
    if (child.done) {
        const float tw = r.measureText(title, TextStyle::Body).x;
        r.fillRect({tx, ty + lh * 0.55f, tw, 1.5f}, th::kTextMuted);
    }
    r.drawText(ui::ellipsize(r, sub, TextStyle::Caption, avail), {tx, ty + lh}, TextStyle::Caption, th::kTextMuted);

    if (hasDone) {
        const Rect box{rect.right() - 16.f - 26.f, rect.center().y - 13.f, 26.f, 26.f};
        widgets::checkbox(r, box, child.done, kc);
    }
}

void ObjectScreen::drawTopBar(ui::Renderer& r, const Object& o) {
    const Rect back = widgets::topBar(r, app_.doc(), o.id, viewport_, safe_, app_.canGoBack(), 0.f);
    if (back.w > 0) hits_.push_back({Hit::Kind::Back, back, {}});
}

void ObjectScreen::drawFab(ui::Renderer& r) {
    hits_.push_back({Hit::Kind::Fab, widgets::fab(r, viewport_, safe_), {}});
}

// ---- interaction ----------------------------------------------------------------------

std::size_t ObjectScreen::computeDropIndex() const {
    if (!drag_ || slots_.empty()) return 0;
    const Object* parent = app_.doc().find(id_);
    if (parent && parent->kind == ObjectKind::Calendar) return drag_->fromIndex;  // ordered by date
    const float tilesTop = slots_.front().rect.y;
    const float top = drag_->fingerY - contentTop_ + scroller_.offset - drag_->grabOffsetY;
    const float idx = std::round((top - tilesTop) / kStep);
    return static_cast<std::size_t>(std::clamp(idx, 0.f, static_cast<float>(slots_.size() - 1)));
}

void ObjectScreen::updateDrag(ui::Vec2 finger) {
    if (!drag_) return;
    const float fingerY = finger.y;
    drag_->fingerX = finger.x;
    drag_->fingerY = fingerY;
    drag_->into.clear();
    drag_->zone = dragBar_.at(finger);
    if (drag_->zone != widgets::DropZone::None || slots_.empty()) return;
    // The middle of another tile, where it is shown now: inside that element.
    const Object* moving = app_.doc().find(drag_->id);
    const float y = fingerY - contentTop_ + scroller_.offset;
    const float tilesTop = slots_.front().rect.y;
    std::size_t k = 0;
    for (const TileSlot& s : slots_) {
        if (s.id == drag_->id) continue;
        const std::size_t slot = k < drag_->dropIndex ? k : k + 1;
        ++k;
        const float t0 = tilesTop + static_cast<float>(slot) * kStep;
        const float f = (y - t0) / th::kTileHeight;
        if (f <= 0.3f || f >= 0.7f) continue;
        const Object* target = app_.doc().find(s.id);
        if (moving && target && kindInside(moving->kind, target->kind)) {
            drag_->into = s.id;
            return;
        }
    }
    drag_->dropIndex = computeDropIndex();
}

bool ObjectScreen::cancelDrag() {
    if (!drag_) return false;
    drag_.reset();
    return true;
}

void ObjectScreen::onGesture(const Gesture& g) {
    core::Document& doc = app_.doc();
    switch (g.type) {
        case Gesture::Type::Tap: {
            auto hit = hitTest(g.pos);
            if (!hit) return;
            switch (hit->kind) {
                case Hit::Kind::Back: app_.back(); break;
                case Hit::Kind::Fab: {
                    const Object* o = doc.find(id_);
                    const auto kinds = o ? tileKinds(*o) : std::vector<ObjectKind>{};
                    if (kinds.size() == 1) app_.createAndName(id_, kinds.front());
                    else app_.beginCreate(id_);
                    break;
                }
                case Hit::Kind::Delete: app_.confirmRemove(hit->id); break;
                case Hit::Kind::TimetableStart: app_.pickTimetableStart(hit->id); break;
                case Hit::Kind::DisplayStart: app_.pickDisplayStart(hit->id); break;
                case Hit::Kind::ClearDisplayStart: (void)doc.setAnchor(hit->id, 0); break;
                case Hit::Kind::TimetablePause: app_.pickTimetablePause(hit->id); break;
                case Hit::Kind::TimetableResume: (void)doc.setPauses(hit->id, {}); break;
                case Hit::Kind::NewTimetable: app_.createAndName(hit->id, ObjectKind::Timetable); break;
                case Hit::Kind::Title: app_.editTitle(id_, hit->rect); break;  // in place
                case Hit::Kind::Body: app_.editBody(id_, hit->rect); break;
                case Hit::Kind::Done:
                case Hit::Kind::TileDone:
                    app_.toggleDone(hit->id);
                    break;
                case Hit::Kind::Link:
                case Hit::Kind::Relation:
                case Hit::Kind::Tile: app_.navigateTo(hit->id); break;
                case Hit::Kind::RemoveRelation:
                    if (hit->outgoing) app_.removeLink(id_, hit->id);
                    else app_.removeLink(hit->id, id_);
                    break;
                case Hit::Kind::SettingMinus:
                case Hit::Kind::SettingPlus: {
                    const Object* o = doc.find(id_);
                    if (!o) break;
                    const int step = hit->kind == Hit::Kind::SettingPlus ? 1 : -1;
                    if (o->kind == ObjectKind::TaskList)
                        (void)doc.setRowLimit(id_, std::clamp(widgets::listRows(*o) + step, 1, 50));
                    else if (o->kind == ObjectKind::Calendar)
                        (void)doc.setWeeks(id_, std::clamp(widgets::calendarWeeks(*o) + step, 1, 12));
                    else if (o->kind == ObjectKind::Agenda)
                        (void)doc.setRowLimit(id_, std::clamp(widgets::agendaRows(*o) + step, 1, 50));
                    else if (o->kind == ObjectKind::Timetable)
                        (void)doc.setCycleDays(id_, std::clamp(core::cycleDaysOf(*o) + step, 1, 366));
                    else if (o->kind == ObjectKind::Timeline && hit->id == "dayStart")
                        (void)doc.setDayStartHour(id_, (o->dayStartHour + step + 24) % 24);
                    else if (o->kind == ObjectKind::Timeline)
                        (void)doc.setFadeHours(id_, std::clamp(widgets::fadeHours(*o) + step, 1, 24));
                    break;
                }
                case Hit::Kind::Choice: {
                    const Object* o = doc.find(id_);
                    if (!o) break;
                    std::vector<ObjectId> sel = o->selection;
                    if (std::erase(sel, hit->id) == 0) sel.push_back(hit->id);
                    (void)doc.setSelection(id_, std::move(sel));
                    break;
                }
                case Hit::Kind::EditTime: app_.setDeadline(hit->id); break;
                case Hit::Kind::AddRelation: {
                    const ObjectId self = id_;
                    app_.pickObject(self, "Powiąż z…", [this, self](const ObjectId& target) {
                        auto s = app_.doc().addReference(self, target);
                        if (!s) app_.showMessage(s.error().message);
                    });
                    break;
                }
            }
            break;
        }
        case Gesture::Type::LongPress: {
            auto hit = hitTest(g.pos);
            if (!hit || (hit->kind != Hit::Kind::Tile && hit->kind != Hit::Kind::TileDone)) return;
            for (std::size_t i = 0; i < slots_.size(); ++i) {
                if (slots_[i].id != hit->id) continue;
                Drag d;
                d.id = hit->id;
                d.fingerY = g.pos.y;
                d.fingerX = g.pos.x;
                d.grabOffsetY = (g.pos.y - contentTop_ + scroller_.offset) - slots_[i].rect.y;
                d.fromIndex = d.dropIndex = i;
                drag_ = d;
                scroller_.stop();
                break;
            }
            break;
        }
        case Gesture::Type::Drag:
            updateDrag(g.pos);
            break;
        case Gesture::Type::DragEnd:
            if (drag_) {
                updateDrag(g.pos);
                const Drag d = *drag_;
                drag_.reset();
                if (d.zone == widgets::DropZone::Trash) {
                    app_.removeObject(d.id);
                } else if (d.zone == widgets::DropZone::PullOut) {
                    app_.pullOut(d.id, id_);
                } else if (!d.into.empty()) {
                    app_.moveInto(d.id, d.into);
                } else if (d.dropIndex != d.fromIndex) {
                    // Tiles may be a filtered subset of the children: reorder relative to them.
                    if (d.dropIndex < slots_.size()) {
                        const Object* parent = doc.find(id_);
                        const ObjectId& anchor = slots_[d.dropIndex].id;
                        if (parent) {
                            auto it = std::find(parent->children.begin(), parent->children.end(), anchor);
                            if (it != parent->children.end())
                                (void)doc.reorder(d.id, static_cast<std::size_t>(it - parent->children.begin()));
                        }
                    }
                }
            }
            break;
        case Gesture::Type::Pan:
            if (!drag_) scroller_.pan(g.delta.y);
            break;
        case Gesture::Type::PanEnd: scroller_.fling(g.velocity.y); break;
        case Gesture::Type::Cancel: drag_.reset(); break;
        default: break;
    }
}

void ObjectScreen::onScroll(const ui::ScrollEvent& e) { scroller_.pan(e.dy); }

void ObjectScreen::update(float dt) {
    scroller_.update(dt);
    if (editTitleOnShow_ && titleRect_.w > 0) {  // shown once: now the title is where it is drawn
        editTitleOnShow_ = false;
        app_.editTitle(id_, titleRect_);
    }
    if (drag_) {
        // Auto-scroll while dragging near the edges.
        const float speed = 700.f * dt;
        if (drag_->fingerY > contentTop_ && drag_->fingerY < contentTop_ + 48.f) {
            scroller_.offset -= speed;
        } else if (drag_->fingerY > viewport_.bottom() - 64.f) {
            scroller_.offset += speed;
        }
        scroller_.clamp();
        updateDrag({drag_->fingerX, drag_->fingerY});
    }
}

}  // namespace drugie::app
