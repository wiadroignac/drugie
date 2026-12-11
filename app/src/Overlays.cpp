#include "drugie/app/Overlays.hpp"

#include "drugie/core/Views.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "drugie/app/App.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/ui/TextLayout.hpp"
#include "drugie/ui/Utf8.hpp"

namespace drugie::app {

using core::Object;
using core::ObjectId;
using core::ObjectKind;
using ui::Gesture;
using ui::Rect;
using ui::TextStyle;
using ui::Vec2;
namespace th = theme;

// ---- CreateSheet ------------------------------------------------------------------------

CreateSheet::CreateSheet(App& app, ObjectId parent, std::function<void(ObjectKind)> onPick)
    : Overlay(app), parent_(std::move(parent)), onPick_(std::move(onPick)) {}

void CreateSheet::render(ui::Renderer& r, const Rect& vp, const ui::Insets& safe) {
    r.fillRect(vp, th::kScrim);
    const auto kinds = core::creatableChildren(app_.doc().find(parent_) ? app_.doc().find(parent_)->kind
                                                                         : ObjectKind::Note);
    const float rowH = 68.f;
    const float headerH = 56.f;
    const float h = headerH + rowH * static_cast<float>(kinds.size()) + safe.bottom + 16.f;
    sheet_ = {vp.x, vp.bottom() - h, vp.w, h + 24.f};
    r.fillRoundedRect(sheet_, 22.f, th::kSurface);
    r.fillRoundedRect({sheet_.center().x - 20.f, sheet_.y + 8.f, 40.f, 4.f}, 2.f, th::kDivider);

    const Object* parent = app_.doc().find(parent_);
    const std::string title = "Dodaj do: " + (parent ? parent->title : std::string());
    const float x = vp.x + safe.left + th::kPad;
    const float w = vp.w - safe.left - safe.right - 2 * th::kPad;
    r.drawText(ui::ellipsize(r, title, TextStyle::BodyBold, w), {x, sheet_.y + 22.f}, TextStyle::BodyBold, th::kText);

    rows_.clear();
    float y = sheet_.y + headerH;
    for (ObjectKind k : kinds) {
        const Rect row{x, y, w, rowH - 6.f};
        r.fillRoundedRect(row, 12.f, th::kBackground);
        const float tx = row.x + 16.f;
        const float lh = r.lineHeight(TextStyle::Body);
        const float ty = row.center().y - (lh + r.lineHeight(TextStyle::Caption)) / 2;
        r.drawText(core::kindDisplayName(k), {tx, ty}, TextStyle::Body, th::kText);
        r.drawText(ui::ellipsize(r, th::kindDescription(k), TextStyle::Caption, row.right() - tx - 12.f),
                   {tx, ty + lh}, TextStyle::Caption, th::kTextMuted);
        rows_.emplace_back(k, row);
        y += rowH;
    }
}

void CreateSheet::onGesture(const Gesture& g) {
    if (g.type != Gesture::Type::Tap) return;
    for (const auto& [kind, rect] : rows_) {
        if (rect.contains(g.pos)) {
            close();
            onPick_(kind);
            return;
        }
    }
    if (!sheet_.contains(g.pos)) close();
}

// ---- ActionSheet ------------------------------------------------------------------------

ActionSheet::ActionSheet(App& app, std::string title, std::vector<Action> actions)
    : Overlay(app), title_(std::move(title)), actions_(std::move(actions)) {}

void ActionSheet::render(ui::Renderer& r, const Rect& vp, const ui::Insets& safe) {
    r.fillRect(vp, th::kScrim);
    const float rowH = 52.f;
    const float headerH = 56.f;
    const float h = headerH + rowH * static_cast<float>(actions_.size()) + safe.bottom + 16.f;
    sheet_ = {vp.x, vp.bottom() - h, vp.w, h + 24.f};
    r.fillRoundedRect(sheet_, 22.f, th::kSurface);
    r.fillRoundedRect({sheet_.center().x - 20.f, sheet_.y + 8.f, 40.f, 4.f}, 2.f, th::kDivider);
    const float x = vp.x + safe.left + th::kPad;
    const float w = vp.w - safe.left - safe.right - 2 * th::kPad;
    r.drawText(ui::ellipsize(r, title_, TextStyle::BodyBold, w), {x, sheet_.y + 22.f}, TextStyle::BodyBold, th::kText);
    rows_.clear();
    float y = sheet_.y + headerH;
    for (const Action& a : actions_) {
        const Rect row{x, y, w, rowH - 6.f};
        r.fillRoundedRect(row, 12.f, th::kBackground);
        r.drawText(a.label, {row.x + 16.f, row.center().y - r.lineHeight(TextStyle::Body) / 2}, TextStyle::Body,
                   a.danger ? th::kDanger : th::kText);
        rows_.push_back(row);
        y += rowH;
    }
}

void ActionSheet::onGesture(const Gesture& g) {
    if (g.type != Gesture::Type::Tap) return;
    for (std::size_t i = 0; i < rows_.size() && i < actions_.size(); ++i) {
        if (rows_[i].contains(g.pos)) {
            close();
            auto run = actions_[i].run;  // the sheet may be destroyed by what runs
            if (run) run();
            return;
        }
    }
    if (!sheet_.contains(g.pos)) close();
}

// ---- MonthSheet ----------------------------------------------------------------------------

MonthSheet::MonthSheet(App& app, std::string title, core::TimeMs shown, std::function<bool(core::TimeMs)> onDay,
                       std::function<DayLook(core::TimeMs)> look, std::string hint)
    : Overlay(app), title_(std::move(title)), hint_(std::move(hint)), onDay_(std::move(onDay)), look_(std::move(look)) {
    const core::LocalDate d = core::localDate(shown ? shown : app_.doc().now());
    year_ = d.year;
    month_ = d.month;
}

void MonthSheet::render(ui::Renderer& r, const Rect& vp, const ui::Insets& safe) {
    r.fillRect(vp, th::kScrim);
    const float w = std::min(380.f, vp.w - safe.left - safe.right - 2 * th::kPad);
    const float cell = (w - 24.f) / 7.f, cellH = 42.f;
    const float capH = r.lineHeight(TextStyle::Caption);
    const float hintH = hint_.empty() ? 0.f : capH + 10.f;
    const float h = 16.f + 24.f + hintH + 44.f + 22.f + 6.f * cellH + 12.f + 44.f + 16.f;
    card_ = {vp.center().x - w / 2, std::max(vp.y + safe.clearTop() + 16.f, vp.center().y - h / 2), w, h};
    r.fillRoundedRect(card_, 18.f, th::kSurface);
    r.drawText(ui::ellipsize(r, title_, TextStyle::BodyBold, w - 32.f), {card_.x + 16.f, card_.y + 16.f},
               TextStyle::BodyBold, th::kText);
    float y = card_.y + 40.f;
    if (!hint_.empty()) {
        r.drawText(ui::ellipsize(r, hint_, TextStyle::Caption, w - 32.f), {card_.x + 16.f, y}, TextStyle::Caption,
                   th::kTextMuted);
        y += hintH;
    }
    prev_ = {card_.x + 8.f, y, 44.f, 44.f};
    next_ = {card_.right() - 52.f, y, 44.f, 44.f};
    widgets::chevronLeft(r, prev_.center(), th::kText);
    widgets::arrow(r, next_.center(), true, th::kText);
    widgets::centeredText(r, {prev_.right(), y, next_.x - prev_.right(), 44.f},
                          std::string(th::monthName(month_)) + " " + std::to_string(year_), TextStyle::BodyBold, th::kText);
    y += 44.f;
    const float x0 = card_.x + 12.f;
    for (int i = 0; i < 7; ++i)
        widgets::centeredText(r, {x0 + cell * static_cast<float>(i), y, cell, 22.f}, th::weekdayShort(i), TextStyle::Caption,
                              th::kTextMuted);
    y += 22.f;
    days_.clear();
    const int first = core::weekdayMondayFirst(year_, month_, 1);
    const core::TimeMs today = core::startOfLocalDay(app_.doc().now());
    for (int i = 0; i < 42; ++i) {
        const core::TimeMs day = core::localTime(year_, month_, 1 - first + i);
        const core::LocalDate d = core::localDate(day);
        const Rect c{x0 + cell * static_cast<float>(i % 7), y + cellH * static_cast<float>(i / 7), cell, cellH};
        DayLook look = look_ ? look_(day) : DayLook{};
        if (!look_ && day == today) look.fill = th::kAccent.withAlpha(40);
        if (look.fill.a) widgets::circle(r, c.center(), 17.f, look.fill);
        if (day == today) {  // today: a ring
            widgets::circle(r, c.center(), 19.f, th::kPresent);
            widgets::circle(r, c.center(), 17.5f, look.fill.a ? look.fill : th::kSurface);
        }
        ui::Color col = look.text;
        if (d.month != month_) col = col.withAlpha(110);
        const std::string num = std::to_string(d.day);
        widgets::centeredText(r, c, num, TextStyle::Body, col);
        if (look.strike) {
            const float tw = r.measureText(num, TextStyle::Body).x;
            r.fillRect({c.center().x - tw / 2 - 3.f, c.center().y, tw + 6.f, 1.5f}, col);
        }
        days_.emplace_back(day, c);
    }
    y += 6.f * cellH + 12.f;
    const float dw = r.measureText("Gotowe", TextStyle::BodyBold).x + 40.f;
    doneBtn_ = {card_.right() - 12.f - dw, y, dw, 44.f};
    widgets::button(r, doneBtn_, "Gotowe", true);
}

void MonthSheet::onGesture(const Gesture& g) {
    if (g.type != Gesture::Type::Tap) return;
    const auto shift = [&](int delta) {
        const core::LocalDate d = core::localDate(core::localTime(year_, month_ + delta, 1, 12));
        year_ = d.year;
        month_ = d.month;
    };
    if (prev_.contains(g.pos)) return shift(-1);
    if (next_.contains(g.pos)) return shift(1);
    if (doneBtn_.contains(g.pos) || !card_.contains(g.pos)) {
        close();
        return;
    }
    for (const auto& [day, rect] : days_) {
        if (!rect.contains(g.pos)) continue;
        auto pick = onDay_;
        if (pick && pick(day)) close();
        return;
    }
}

// ---- DoneCheckSheet ----------------------------------------------------------------------

DoneCheckSheet::DoneCheckSheet(App& app, ObjectId id) : Overlay(app), id_(std::move(id)) {}

void DoneCheckSheet::render(ui::Renderer& r, const Rect& vp, const ui::Insets& safe) {
    r.fillRect(vp, th::kScrim);
    const core::Document& doc = app_.doc();
    const Object* o = doc.find(id_);
    if (!o) {
        close();
        return;
    }
    // The undone tasks inside, as rows of a list (including those just ticked off here).
    std::vector<const Object*> tasks = core::undoneTasksInside(doc, id_);
    const float rowH = 40.f, headerH = 64.f, btnH = 44.f;
    const float x = vp.x + safe.left + th::kPad, w = vp.w - safe.left - safe.right - 2 * th::kPad;
    const float listH = std::min(static_cast<float>(std::max<std::size_t>(tasks.size(), 1)) * rowH, vp.h * 0.45f);
    const float h = headerH + listH + 16.f + btnH + 16.f + safe.bottom;
    sheet_ = {vp.x, vp.bottom() - h, vp.w, h + 24.f};
    r.fillRoundedRect(sheet_, 22.f, th::kSurface);
    r.fillRoundedRect({sheet_.center().x - 20.f, sheet_.y + 8.f, 40.f, 4.f}, 2.f, th::kDivider);
    const std::string title = "„" + widgets::titleOf(*o) + "” ma niezrobione zadania";
    r.drawText(ui::ellipsize(r, title, TextStyle::BodyBold, w), {x, sheet_.y + 22.f}, TextStyle::BodyBold, th::kText);
    r.drawText(ui::ellipsize(r, "Odhacz je tutaj albo zignoruj", TextStyle::Caption, w),
               {x, sheet_.y + 22.f + r.lineHeight(TextStyle::BodyBold)}, TextStyle::Caption, th::kTextMuted);
    list_ = {x, sheet_.y + headerH, w, listH};
    rows_.clear();
    r.pushClip(list_);
    scroll_ = std::clamp(scroll_, 0.f, std::max(0.f, static_cast<float>(tasks.size()) * rowH - listH));
    float y = list_.y - scroll_;
    const float lh = r.lineHeight(TextStyle::Body);
    if (tasks.empty())
        r.drawText("Wszystkie zadania są zrobione", {x + 12.f, y + rowH / 2 - lh / 2}, TextStyle::Body, th::kTextMuted);
    for (const Object* t : tasks) {  // drawn like a list widget's rows
        const Rect row{x, y, w, rowH};
        r.fillRect({row.x + 8.f, row.y, row.w - 16.f, 1.f}, th::kDivider);
        const Rect box{row.x + 12.f, row.center().y - 10.f, 20.f, 20.f};
        widgets::checkbox(r, box, t->done, th::kindColor(ObjectKind::Task));
        const float tx = box.right() + 10.f;
        r.drawText(ui::ellipsize(r, widgets::titleOf(*t), TextStyle::Body, row.right() - 10.f - tx),
                   {tx, row.center().y - lh / 2}, TextStyle::Body, th::kText);
        rows_.emplace_back(t->id, row.intersection(list_));
        y += rowH;
    }
    r.popClip();
    const float by = list_.bottom() + 16.f;
    const std::string_view ok = tasks.empty() ? "Odhacz" : "Zignoruj zadania";
    const float okW = r.measureText(ok, TextStyle::BodyBold).x + 40.f;
    const float cancelW = r.measureText("Anuluj", TextStyle::BodyBold).x + 40.f;
    okBtn_ = {x + w - okW, by, okW, btnH};
    cancelBtn_ = {okBtn_.x - 8.f - cancelW, by, cancelW, btnH};
    widgets::button(r, cancelBtn_, "Anuluj", false);
    widgets::button(r, okBtn_, ok, true);
}

void DoneCheckSheet::onGesture(const Gesture& g) {
    if (g.type == Gesture::Type::Pan && list_.contains(g.pos)) {
        scroll_ -= g.delta.y;
        return;
    }
    if (g.type != Gesture::Type::Tap) return;
    core::Document& doc = app_.doc();
    if (okBtn_.contains(g.pos)) {  // tick it off (whatever is left stays undone)
        close();
        (void)doc.setDone(id_, true);
        return;
    }
    if (cancelBtn_.contains(g.pos) || !sheet_.contains(g.pos)) {
        close();
        return;
    }
    for (const auto& [task, rect] : rows_) {
        if (!rect.contains(g.pos)) continue;
        if (const Object* t = doc.find(task)) (void)doc.setDone(task, !t->done);
        return;
    }
}

// ---- TextEditor --------------------------------------------------------------------------

TextEditor::TextEditor(App& app, Options options, std::function<void(std::string)> onCommit)
    : Overlay(app), opt_(std::move(options)), onCommit_(std::move(onCommit)), caret_(opt_.text.size()) {}

namespace {
// Previous code point boundary before `i`.
std::size_t prevBoundary(std::string_view s, std::size_t i) {
    if (i == 0) return 0;
    --i;
    while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) --i;
    return i;
}
}  // namespace

void TextEditor::showCaret() {
    caretOn_ = true;
    caretTimer_ = 0.f;
    revealCaret_ = true;
}

void TextEditor::insert(std::string_view s) {
    caret_ = std::min(caret_, opt_.text.size());
    opt_.text.insert(caret_, s);
    caret_ += s.size();
    showCaret();
}

void TextEditor::moveCaret(int dir) {
    selectedLink_.reset();
    const auto links = core::findLinks(opt_.text);
    if (dir < 0) {
        if (caret_ == 0) return;
        for (const auto& l : links)
            if (l.end == caret_) {
                caret_ = l.begin;
                showCaret();
                return;
            }
        caret_ = prevBoundary(opt_.text, caret_);
    } else {
        if (caret_ >= opt_.text.size()) return;
        for (const auto& l : links)
            if (l.begin == caret_) {
                caret_ = l.end;
                showCaret();
                return;
            }
        caret_ += ui::utf8::codepointLength(opt_.text, caret_);
    }
    showCaret();
}

void TextEditor::moveCaretLine(int dir) {
    if (!renderer_) return;
    selectedLink_.reset();
    const Vec2 c = ui::caretPosition(*renderer_, block_, style_, caret_);
    const float lh = block_.lineHeight;
    const Vec2 target{c.x, c.y + lh / 2 + static_cast<float>(dir) * lh};
    if (target.y < 0.f) caret_ = 0;
    else if (target.y > block_.height) caret_ = opt_.text.size();
    else caret_ = ui::caretOffsetAt(*renderer_, block_, style_, target);
    showCaret();
}

void TextEditor::placeCaret(Vec2 screen) {
    if (!renderer_ || opt_.text.empty()) {
        caret_ = opt_.text.size();
        return;
    }
    caret_ = std::min(ui::caretOffsetAt(*renderer_, block_, style_, screen - origin_), opt_.text.size());
    showCaret();
}

void TextEditor::render(ui::Renderer& r, const Rect& vp, const ui::Insets& safe) {
    const bool inPlace = opt_.inlineArea.has_value();
    if (!inPlace) r.fillRect(vp, th::kScrim);
    const float x = vp.x + safe.left + th::kPad;
    const float w = vp.w - safe.left - safe.right - 2 * th::kPad;
    const TextStyle style = inPlace ? opt_.inlineStyle : (opt_.multiline ? TextStyle::Body : TextStyle::Title);

    renderer_ = &r;
    style_ = style;
    caret_ = std::min(caret_, opt_.text.size());
    // Build display runs: links show their target's current title. Each run
    // knows where it comes from in the text, so the caret can be placed.
    std::vector<ui::TextRun> runs;
    if (opt_.text.empty()) {
        runs.push_back({opt_.placeholder, th::kTextMuted});
    } else {
        std::size_t pos = 0;
        int linkIndex = 0;
        for (const core::LinkSpan& l : core::findLinks(opt_.text)) {
            if (l.begin > pos) {
                ui::TextRun plain{opt_.text.substr(pos, l.begin - pos), th::kText};
                plain.source = pos;
                runs.push_back(std::move(plain));
            }
            const Object* t = app_.doc().find(l.target);
            const bool selected = selectedLink_ && *selectedLink_ == static_cast<std::size_t>(linkIndex);
            ui::TextRun link{t ? t->title : (l.label.empty() ? "usunięty obiekt" : l.label),
                             selected ? th::kDanger : th::kLink, linkIndex++, true};
            link.source = l.begin;
            link.sourceEnd = l.end;
            link.atomic = true;
            runs.push_back(std::move(link));
            pos = l.end;
        }
        if (pos < opt_.text.size()) {
            ui::TextRun plain{opt_.text.substr(pos), th::kText};
            plain.source = pos;
            runs.push_back(std::move(plain));
        }
    }
    const float lh = r.lineHeight(style);
    const float capH = r.lineHeight(TextStyle::Caption);
    float pad = 10.f;
    if (inPlace) {
        // Over the text itself: as wide as it, growing down with the text.
        const Rect a = *opt_.inlineArea;
        pad = 6.f;
        block_ = ui::layoutRuns(r, runs, style, std::max(40.f, a.w - 2 * pad));
        const float maxH = std::max(a.h, (vp.bottom() - a.y) * 0.6f);
        field_ = {a.x, a.y, a.w, std::clamp(block_.height + 2 * pad, std::max(a.h, lh + 2 * pad), maxH)};
        r.fillRoundedRect(field_.inset(-3.f), 12.f, th::kAccent);
        r.fillRoundedRect(field_, 10.f, th::kSurface);
    } else {
        const float fieldW = w - 32.f;
        block_ = ui::layoutRuns(r, runs, style, fieldW - 16.f);
        const float minH = opt_.multiline ? 5 * lh + 16.f : lh + 20.f;
        const float maxH = std::max(minH, vp.h * 0.4f);
        const float fieldH = std::clamp(block_.height + 20.f, minH, maxH);
        const float cardH = 16.f + capH + 8.f + fieldH + 14.f + 44.f + 16.f;
        card_ = {x, vp.y + safe.clearTop() + 24.f, w, cardH};
        r.fillRoundedRect(card_, 18.f, th::kSurface);
        r.drawText(opt_.label, {card_.x + 16.f, card_.y + 16.f}, TextStyle::Caption, th::kTextMuted);
        field_ = {card_.x + 16.f, card_.y + 24.f + capH, fieldW, fieldH};
        r.fillRoundedRect(field_, 10.f, th::kBackground);
    }
    const ui::TextBlock& block = block_;
    r.pushClip(field_);
    // Keep the caret visible (scrolls only when it would leave the field).
    const Vec2 caretPos = opt_.text.empty() ? Vec2{} : ui::caretPosition(r, block, style, caret_);
    const float visible = field_.h - 2 * pad;
    if (revealCaret_) {
        if (caretPos.y < scroll_) scroll_ = caretPos.y;
        if (caretPos.y + lh > scroll_ + visible) scroll_ = caretPos.y + lh - visible;
        revealCaret_ = false;
    }
    scroll_ = std::clamp(scroll_, 0.f, std::max(0.f, block.height - visible));
    const Vec2 origin{field_.x + (inPlace ? pad : 8.f), field_.y + pad - scroll_};
    origin_ = origin;
    linkRects_.clear();
    for (const ui::PlacedFragment& f : block.fragments) {
        if (f.tag < 0) continue;
        const Rect fr = Rect{origin.x + f.pos.x, origin.y + f.pos.y, f.width, lh}.intersection(field_);
        if (fr.w <= 0 || fr.h <= 0) continue;
        if (selectedLink_ && *selectedLink_ == static_cast<std::size_t>(f.tag))
            r.fillRoundedRect(fr.inset(-2.f, 0.f), 4.f, th::kDanger.withAlpha(40));
        linkRects_.emplace_back(static_cast<std::size_t>(f.tag), fr.inset(-4.f, -4.f));
    }
    ui::drawTextBlock(r, block, origin, style);
    if (caretOn_ || caretDrag_) {
        const Vec2 c = origin + caretPos;
        r.fillRect({c.x - 1.f, c.y + 2.f, 2.f, lh - 4.f}, th::kAccent);
        if (caretDrag_) widgets::circle(r, {c.x, c.y + lh + 4.f}, 5.f, th::kAccent);  // drag handle
    }
    r.popClip();

    // Buttons are as wide as their labels, so "Usuń link" fits on narrow phones.
    const auto btnWidth = [&](std::string_view label, float minW) {
        return std::max(minW, std::ceil(r.measureText(label, TextStyle::BodyBold).x) + 36.f);
    };
    const float btnH = inPlace ? 38.f : 44.f;
    const float by = field_.bottom() + (inPlace ? 8.f : 14.f);
    float left = inPlace ? field_.x : card_.x + 16.f;
    if (inPlace) {
        // Under the field: "Gotowe" (tapping elsewhere keeps the edit too).
        const float saveW = btnWidth("Gotowe", 88.f);
        saveBtn_ = {field_.right() - saveW, by, saveW, btnH};
        cancelBtn_ = {};
        r.fillRoundedRect(saveBtn_.translated(0, 2), btnH / 2, th::kShadow);
        widgets::button(r, saveBtn_, "Gotowe", true);
    } else {
        const float saveW = btnWidth("Zapisz", 88.f), cancelW = btnWidth("Anuluj", 80.f);
        saveBtn_ = {card_.right() - 16.f - saveW, by, saveW, btnH};
        cancelBtn_ = {saveBtn_.x - 8.f - cancelW, by, cancelW, btnH};
        widgets::button(r, saveBtn_, "Zapisz", true);
        widgets::button(r, cancelBtn_, "Anuluj", false);
    }
    const float rightEdge = inPlace ? saveBtn_.x : cancelBtn_.x;
    if (opt_.allowLinks) {
        const float room = rightEdge - 8.f - left;
        std::string_view label = selectedLink_ ? "Usuń link" : "+ Link";
        if (btnWidth(label, 0.f) > room) label = selectedLink_ ? "Usuń" : "+";
        linkBtn_ = {left, by, std::min(btnWidth(label, 72.f), room), btnH};
        if (inPlace) r.fillRoundedRect(linkBtn_.translated(0, 2), btnH / 2, th::kShadow);
        if (selectedLink_) {
            r.fillRoundedRect(linkBtn_, btnH / 2, th::kDanger);
            widgets::centeredText(r, linkBtn_, label, TextStyle::BodyBold, th::kSurface);
        } else {
            widgets::button(r, linkBtn_, label, false);
        }
    } else {
        linkBtn_ = {};
    }
    // In place, "the card" is the field and the buttons under it (tapping elsewhere commits).
    if (inPlace) card_ = {field_.x - 4.f, field_.y - 4.f, field_.w + 8.f, by + btnH + 4.f - (field_.y - 4.f)};
    (void)left;
}

void TextEditor::commit() {
    close();
    onCommit_(opt_.text);
}

void TextEditor::backspace() {
    selectedLink_.reset();
    caret_ = std::min(caret_, opt_.text.size());
    if (caret_ == 0) return;
    for (const auto& l : core::findLinks(opt_.text)) {
        if (l.end == caret_) {  // a link goes as a whole
            opt_.text.erase(l.begin, l.end - l.begin);
            caret_ = l.begin;
            showCaret();
            return;
        }
    }
    const std::size_t from = prevBoundary(opt_.text, caret_);
    opt_.text.erase(from, caret_ - from);
    caret_ = from;
    showCaret();
}

void TextEditor::deleteForward() {
    selectedLink_.reset();
    if (caret_ >= opt_.text.size()) return;
    for (const auto& l : core::findLinks(opt_.text)) {
        if (l.begin == caret_) {
            opt_.text.erase(l.begin, l.end - l.begin);
            showCaret();
            return;
        }
    }
    opt_.text.erase(caret_, ui::utf8::codepointLength(opt_.text, caret_));
    showCaret();
}

void TextEditor::onGesture(const Gesture& g) {
    // Long-press in the text and drag: the caret follows the finger.
    if (g.type == Gesture::Type::LongPress && field_.contains(g.pos)) {
        caretDrag_ = true;
        selectedLink_.reset();
        placeCaret(g.pos);
        return;
    }
    if (caretDrag_ && g.type == Gesture::Type::Drag) {
        placeCaret(g.pos);
        return;
    }
    if (g.type == Gesture::Type::DragEnd || g.type == Gesture::Type::Cancel) {
        caretDrag_ = false;
        return;
    }
    if (g.type == Gesture::Type::Pan && field_.contains(g.pos)) {  // scroll long text
        scroll_ -= g.delta.y;
        return;
    }
    if (g.type != Gesture::Type::Tap) return;
    if (saveBtn_.contains(g.pos)) {
        commit();
    } else if (cancelBtn_.w > 0 && cancelBtn_.contains(g.pos)) {
        close();
    } else if (opt_.allowLinks && selectedLink_ && linkBtn_.contains(g.pos)) {
        // The title the link was showing stays as plain text.
        std::string title;
        if (const auto links = core::findLinks(opt_.text); *selectedLink_ < links.size()) {
            if (const Object* t = app_.doc().find(links[*selectedLink_].target)) title = t->title;
        }
        const auto links = core::findLinks(opt_.text);
        const std::size_t begin = *selectedLink_ < links.size() ? links[*selectedLink_].begin : caret_;
        opt_.text = core::unlinkAt(opt_.text, *selectedLink_, title);
        caret_ = std::min(begin + title.size(), opt_.text.size());
        selectedLink_.reset();
    } else if (opt_.allowLinks && linkBtn_.contains(g.pos)) {
        app_.pickObject(opt_.linkExclude, "Wstaw link do…", [this](const ObjectId& target) {
            // The link goes in at the caret, separated by spaces.
            const Object* t = app_.doc().find(target);
            caret_ = std::min(caret_, opt_.text.size());
            std::string s;
            if (caret_ > 0 && opt_.text[caret_ - 1] != ' ' && opt_.text[caret_ - 1] != '\n') s += ' ';
            s += core::makeLink(target, t ? t->title : std::string());
            if (caret_ >= opt_.text.size() || opt_.text[caret_] != ' ') s += ' ';
            insert(s);
        });
    } else if (!card_.contains(g.pos)) {
        commit();  // tapping outside keeps the edit, like most mobile editors
    } else {
        std::optional<std::size_t> hit;
        for (const auto& [index, rect] : linkRects_) {
            if (rect.contains(g.pos)) hit = index;
        }
        selectedLink_ = hit && hit != selectedLink_ ? hit : std::nullopt;
        if (hit) {
            // The caret goes right after the tapped link.
            const auto links = core::findLinks(opt_.text);
            if (*hit < links.size()) caret_ = links[*hit].end;
            showCaret();
        } else if (field_.contains(g.pos)) {
            placeCaret(g.pos);
        }
    }
}

bool TextEditor::onKey(const ui::KeyEvent& e) {
    switch (e.key) {
        case ui::Key::Backspace: backspace(); return true;
        case ui::Key::Delete: deleteForward(); return true;
        case ui::Key::Left: moveCaret(-1); return true;
        case ui::Key::Right: moveCaret(+1); return true;
        case ui::Key::Up: moveCaretLine(-1); return true;
        case ui::Key::Down: moveCaretLine(+1); return true;
        case ui::Key::Home:
            caret_ = 0;
            showCaret();
            return true;
        case ui::Key::End:
            caret_ = opt_.text.size();
            showCaret();
            return true;
        case ui::Key::Enter:
            if (opt_.multiline && !e.shift) insert("\n");
            else commit();
            return true;
        case ui::Key::Back: close(); return true;
        default: return false;
    }
}

void TextEditor::onText(const ui::TextInputEvent& e) {
    selectedLink_.reset();
    std::string s;
    for (char c : e.text) {
        if (c == '\n' && !opt_.multiline) continue;
        s += c;
    }
    insert(s);
}

void TextEditor::update(ui::TimeMs, float dt) {
    caretTimer_ += dt;
    if (caretTimer_ > 0.55f) {
        caretTimer_ = 0.f;
        caretOn_ = !caretOn_;
    }
}

// ---- ObjectPicker ----------------------------------------------------------------------

ObjectPicker::ObjectPicker(App& app, ObjectId exclude, std::string title,
                           std::function<void(const ObjectId&)> onPick, Filter filter)
    : Overlay(app),
      exclude_(std::move(exclude)),
      title_(std::move(title)),
      onPick_(std::move(onPick)),
      filter_(std::move(filter)) {}

void ObjectPicker::render(ui::Renderer& r, const Rect& vp, const ui::Insets& safe) {
    r.fillRect(vp, th::kScrim);
    const float x = vp.x + safe.left + th::kPad;
    const float w = vp.w - safe.left - safe.right - 2 * th::kPad;
    card_ = {x, vp.y + safe.clearTop() + 40.f, w, vp.h - safe.clearTop() - safe.bottom - 80.f};
    r.fillRoundedRect(card_, 18.f, th::kSurface);
    r.drawText(title_, {card_.x + 16.f, card_.y + 16.f}, TextStyle::BodyBold, th::kText);

    const float headerH = 52.f;
    list_ = {card_.x, card_.y + headerH, card_.w, card_.h - headerH - 8.f};
    scroller_.viewHeight = list_.h;

    rows_.clear();
    const float rowH = 48.f;
    float y = 0.f;
    r.pushClip(list_);
    for (const Object* o : app_.doc().liveObjects()) {
        if (o->id == exclude_ || (filter_ && !filter_(*o))) continue;
        if (o->id == core::kRootId) continue;  // it only holds the timeline
        const float depth = static_cast<float>(std::max<std::size_t>(1, app_.doc().pathTo(o->id).size()) - 1);
        const float indent = std::min(depth, 6.f) * 14.f;
        const Rect row{list_.x + 8.f, list_.y + y - scroller_.offset, list_.w - 16.f, rowH};
        if (row.bottom() >= list_.y && row.y <= list_.bottom()) {
            const float cx = row.x + 12.f + indent;
            r.fillRoundedRect({cx, row.center().y - 6.f, 12.f, 12.f}, 6.f, th::kindColor(o->kind));
            const std::string kind(core::kindDisplayName(o->kind));
            const float kw = r.measureText(kind, TextStyle::Caption).x;
            const float tx = cx + 22.f;
            const std::string title = ui::ellipsize(
                r, o->title.empty() ? th::defaultTitle(o->kind) : o->title, TextStyle::Body, row.right() - tx - kw - 20.f);
            r.drawText(title, {tx, row.center().y - r.lineHeight(TextStyle::Body) / 2}, TextStyle::Body, th::kText);
            r.drawText(kind, {row.right() - 8.f - kw, row.center().y - r.lineHeight(TextStyle::Caption) / 2},
                       TextStyle::Caption, th::kTextMuted);
            r.fillRect({tx, row.bottom() - 1.f, row.right() - tx, 1.f}, th::kDivider);
            rows_.emplace_back(o->id, row.intersection(list_));
        }
        y += rowH;
    }
    r.popClip();
    scroller_.contentHeight = y;
    scroller_.clamp();
}

void ObjectPicker::onGesture(const Gesture& g) {
    switch (g.type) {
        case Gesture::Type::Tap:
            for (const auto& [id, rect] : rows_) {
                if (rect.contains(g.pos)) {
                    close();
                    onPick_(id);
                    return;
                }
            }
            if (!card_.contains(g.pos)) close();
            break;
        case Gesture::Type::Pan: scroller_.pan(g.delta.y); break;
        case Gesture::Type::PanEnd: scroller_.fling(g.velocity.y); break;
        default: break;
    }
}

void ObjectPicker::onScroll(const ui::ScrollEvent& e) { scroller_.pan(e.dy); }

void ObjectPicker::update(ui::TimeMs, float dt) { scroller_.update(dt); }

// ---- DatePicker ---------------------------------------------------------------------------

DatePicker::DatePicker(App& app, std::string title, core::Schedule initial, std::function<void(core::Schedule)> onPick,
                       bool withEnd)
    : Overlay(app), title_(std::move(title)), onPick_(std::move(onPick)), withEnd_(withEnd) {
    const core::TimeMs start = initial.startMs ? initial.startMs : app_.doc().now();
    day_ = core::startOfLocalDay(start);
    if (initial.startMs) {
        minutes_ = static_cast<int>((initial.startMs - day_) / core::kMinuteMs);
        duration_ = initial.endMs > initial.startMs ? initial.endMs - initial.startMs : 0;
        allDay_ = initial.allDay;
    }
    const core::LocalDate d = core::localDate(day_);
    year_ = d.year;
    month_ = d.month;
}

void DatePicker::render(ui::Renderer& r, const Rect& vp, const ui::Insets& safe) {
    r.fillRect(vp, th::kScrim);
    const float w = std::min(380.f, vp.w - safe.left - safe.right - 2 * th::kPad);
    const float cell = (w - 24.f) / 7.f, cellH = 40.f;
    const float h = 16.f + 24.f + 44.f + 6.f * cellH + 12.f + 48.f + (withEnd_ ? 56.f : 0.f) + 12.f + 44.f + 16.f;
    card_ = {vp.center().x - w / 2, std::max(vp.y + safe.clearTop() + 16.f, vp.center().y - h / 2), w, h};
    r.fillRoundedRect(card_, 18.f, th::kSurface);
    r.drawText(ui::ellipsize(r, title_, TextStyle::BodyBold, w - 32.f), {card_.x + 16.f, card_.y + 16.f},
               TextStyle::BodyBold, th::kText);

    // Month navigation.
    float y = card_.y + 40.f;
    prev_ = {card_.x + 8.f, y, 44.f, 44.f};
    next_ = {card_.right() - 52.f, y, 44.f, 44.f};
    widgets::chevronLeft(r, prev_.center(), th::kText);
    const Vec2 nc = next_.center();
    r.drawLine({nc.x - 4.f, nc.y - 8.f}, {nc.x + 4.f, nc.y}, 2.5f, th::kText);
    r.drawLine({nc.x + 4.f, nc.y}, {nc.x - 4.f, nc.y + 8.f}, 2.5f, th::kText);
    widgets::centeredText(r, {prev_.right(), y, next_.x - prev_.right(), 44.f},
                          std::string(th::monthName(month_)) + " " + std::to_string(year_), TextStyle::BodyBold,
                          th::kText);
    y += 44.f;

    // Six weeks from the Monday before the 1st; weekends shaded, no weekday names.
    days_.clear();
    const float x0 = card_.x + 12.f;
    const int first = core::weekdayMondayFirst(year_, month_, 1);
    const core::TimeMs today = core::startOfLocalDay(app_.doc().now());
    for (int col = 5; col < 7; ++col)
        r.fillRect({x0 + cell * static_cast<float>(col), y, cell, 6.f * cellH}, th::kSurfaceAlt.withAlpha(120));
    for (int i = 0; i < 42; ++i) {
        const core::TimeMs dayStart = core::localTime(year_, month_, 1 - first + i);
        const core::LocalDate d = core::localDate(dayStart);
        const Rect c{x0 + cell * static_cast<float>(i % 7), y + cellH * static_cast<float>(i / 7), cell, cellH};
        const bool chosen = dayStart == day_;
        if (chosen) widgets::circle(r, c.center(), 16.f, th::kAccent);
        else if (dayStart == today) widgets::circle(r, c.center(), 16.f, th::kAccent.withAlpha(40));
        const ui::Color col = chosen ? th::kSurface : (d.month == month_ ? th::kText : th::kTextMuted.withAlpha(140));
        widgets::centeredText(r, c, std::to_string(d.day), TextStyle::Body, col);
        days_.emplace_back(dayStart, c);
    }
    for (int i = 1; i < 6; ++i)
        r.fillRect({x0, y + cellH * static_cast<float>(i), 7.f * cell, 1.f}, th::kDivider.withAlpha(140));
    y += 6.f * cellH + 12.f;

    // Time of day (15-minute steps) or all day; an event also has its end.
    const Rect row{card_.x + 12.f, y, w - 24.f, 48.f};
    r.fillRoundedRect(row, 10.f, th::kBackground);
    char buf[8];
    std::snprintf(buf, sizeof buf, "%02d:%02d", minutes_ / 60, minutes_ % 60);
    float lx = row.x + 6.f;
    if (withEnd_) {  // "od" / "do" in front of the two clocks
        r.drawText("od", {lx + 4.f, row.center().y - r.lineHeight(TextStyle::Caption) / 2}, TextStyle::Caption,
                   th::kTextMuted);
        lx += 30.f;
    }
    minus_ = {lx, row.y + 6.f, 40.f, 36.f};
    const Rect clock{minus_.right(), row.y, 64.f, row.h};
    plus_ = {clock.right(), row.y + 6.f, 40.f, 36.f};
    widgets::button(r, minus_, "-", false);
    widgets::centeredText(r, clock, buf, TextStyle::BodyBold, allDay_ ? th::kTextMuted : th::kText);
    widgets::button(r, plus_, "+", false);
    const float aw = r.measureText("Cały dzień", TextStyle::Body).x + 28.f;
    allDayBtn_ = {row.right() - 6.f - aw, row.y + 6.f, aw, 36.f};
    widgets::button(r, allDayBtn_, "Cały dzień", allDay_);
    y += 48.f;
    if (withEnd_) {
        y += 8.f;
        const Rect endRow{card_.x + 12.f, y, w - 24.f, 48.f};
        r.fillRoundedRect(endRow, 10.f, th::kBackground);
        const core::TimeMs length = duration_ > 0 ? duration_ : core::kHourMs;
        const int endMinutes = static_cast<int>((minutes_ + length / core::kMinuteMs) % (24 * 60));
        char ebuf[8];
        std::snprintf(ebuf, sizeof ebuf, "%02d:%02d", endMinutes / 60, endMinutes % 60);
        r.drawText("do", {endRow.x + 10.f, endRow.center().y - r.lineHeight(TextStyle::Caption) / 2}, TextStyle::Caption,
                   th::kTextMuted);
        endMinus_ = {lx, endRow.y + 6.f, 40.f, 36.f};
        const Rect endClock{endMinus_.right(), endRow.y, 64.f, endRow.h};
        endPlus_ = {endClock.right(), endRow.y + 6.f, 40.f, 36.f};
        widgets::button(r, endMinus_, "-", false);
        widgets::centeredText(r, endClock, ebuf, TextStyle::BodyBold, allDay_ ? th::kTextMuted : th::kText);
        widgets::button(r, endPlus_, "+", false);
        const std::string len = widgets::durationLabel(length);
        r.drawText(len, {endPlus_.right() + 12.f, endRow.center().y - r.lineHeight(TextStyle::Caption) / 2},
                   TextStyle::Caption, th::kTextMuted);
        y += 48.f;
    } else {
        endMinus_ = endPlus_ = {};
    }
    y += 12.f;

    const float saveW = r.measureText("Zapisz", TextStyle::BodyBold).x + 40.f;
    const float cancelW = r.measureText("Anuluj", TextStyle::BodyBold).x + 40.f;
    saveBtn_ = {card_.right() - 12.f - saveW, y, saveW, 44.f};
    cancelBtn_ = {saveBtn_.x - 8.f - cancelW, y, cancelW, 44.f};
    widgets::button(r, cancelBtn_, "Anuluj", false);
    widgets::button(r, saveBtn_, "Zapisz", true);
}

void DatePicker::onGesture(const Gesture& g) {
    if (g.type != Gesture::Type::Tap) return;
    const auto shift = [&](int delta) {
        const core::LocalDate d = core::localDate(core::localTime(year_, month_ + delta, 1, 12));
        year_ = d.year;
        month_ = d.month;
    };
    if (prev_.contains(g.pos)) return shift(-1);
    if (next_.contains(g.pos)) return shift(1);
    if (minus_.contains(g.pos)) {
        allDay_ = false;
        minutes_ = (minutes_ + 24 * 60 - 15) % (24 * 60);
        return;
    }
    if (plus_.contains(g.pos)) {
        allDay_ = false;
        minutes_ = (minutes_ + 15) % (24 * 60);
        return;
    }
    if (allDayBtn_.contains(g.pos)) {
        allDay_ = !allDay_;
        return;
    }
    // The end: 15 minutes at a time, at least 15 minutes after the start, at most a day.
    if (endMinus_.w > 0 && (endMinus_.contains(g.pos) || endPlus_.contains(g.pos))) {
        allDay_ = false;
        const core::TimeMs step = 15 * core::kMinuteMs;
        const core::TimeMs length = duration_ > 0 ? duration_ : core::kHourMs;
        duration_ = std::clamp(length + (endPlus_.contains(g.pos) ? step : -step), step, 24 * core::kHourMs);
        return;
    }
    for (const auto& [day, rect] : days_) {
        if (!rect.contains(g.pos)) continue;
        day_ = day;
        const core::LocalDate d = core::localDate(day);
        if (d.month != month_ || d.year != year_) {
            year_ = d.year;
            month_ = d.month;
        }
        return;
    }
    if (cancelBtn_.contains(g.pos) || !card_.contains(g.pos)) {
        close();
        return;
    }
    if (saveBtn_.contains(g.pos)) {
        core::Schedule s;
        if (allDay_) {
            s = {day_, day_ + 24 * core::kHourMs, true};
        } else {
            s.startMs = day_ + static_cast<core::TimeMs>(minutes_) * core::kMinuteMs;
            s.endMs = s.startMs + (duration_ > 0 ? duration_ : core::kHourMs);
        }
        close();
        auto pick = onPick_;
        if (pick) pick(s);
    }
}

}  // namespace drugie::app
