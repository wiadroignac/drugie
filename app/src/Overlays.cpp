#include "drugie/app/Overlays.hpp"

#include <algorithm>
#include <cmath>

#include "drugie/app/App.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Links.hpp"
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
    const auto kinds = core::allowedChildren(app_.doc().find(parent_) ? app_.doc().find(parent_)->kind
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
        const Rect glyph{row.x + 12.f, row.center().y - 18.f, 36.f, 36.f};
        r.fillRoundedRect(glyph, 18.f, th::kindColor(k));
        widgets::centeredText(r, glyph, th::kindGlyph(k), TextStyle::BodyBold, th::kSurface);
        const float tx = glyph.right() + 12.f;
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

// ---- TextEditor --------------------------------------------------------------------------

TextEditor::TextEditor(App& app, Options options, std::function<void(std::string)> onCommit)
    : Overlay(app), opt_(std::move(options)), onCommit_(std::move(onCommit)) {}

void TextEditor::render(ui::Renderer& r, const Rect& vp, const ui::Insets& safe) {
    r.fillRect(vp, th::kScrim);
    const float x = vp.x + safe.left + th::kPad;
    const float w = vp.w - safe.left - safe.right - 2 * th::kPad;
    const TextStyle style = opt_.multiline ? TextStyle::Body : TextStyle::Title;

    // Build display runs: links show their target's current title.
    std::vector<ui::TextRun> runs;
    if (opt_.text.empty()) {
        runs.push_back({opt_.placeholder, th::kTextMuted});
    } else {
        int linkIndex = 0;
        for (const core::TextSegment& seg : core::splitLinks(opt_.text)) {
            if (!seg.link) {
                runs.push_back({seg.text, th::kText});
                continue;
            }
            const Object* t = app_.doc().find(*seg.link);
            const bool selected = selectedLink_ && *selectedLink_ == static_cast<std::size_t>(linkIndex);
            runs.push_back({t ? t->title : (seg.text.empty() ? "usunięty obiekt" : seg.text),
                            selected ? th::kDanger : th::kLink, linkIndex++, true});
        }
    }
    const float fieldW = w - 32.f;
    auto block = ui::layoutRuns(r, runs, style, fieldW - 16.f);
    const float lh = r.lineHeight(style);
    const float minH = opt_.multiline ? 5 * lh + 16.f : lh + 20.f;
    const float maxH = std::max(minH, vp.h * 0.4f);
    const float fieldH = std::clamp(block.height + 20.f, minH, maxH);

    const float capH = r.lineHeight(TextStyle::Caption);
    const float btnH = 44.f;
    const float cardH = 16.f + capH + 8.f + fieldH + 14.f + btnH + 16.f;
    card_ = {x, vp.y + safe.top + 24.f, w, cardH};
    r.fillRoundedRect(card_, 18.f, th::kSurface);
    r.drawText(opt_.label, {card_.x + 16.f, card_.y + 16.f}, TextStyle::Caption, th::kTextMuted);

    field_ = {card_.x + 16.f, card_.y + 24.f + capH, fieldW, fieldH};
    r.fillRoundedRect(field_, 10.f, th::kBackground);
    r.pushClip(field_);
    // Keep the end of the text (where the caret is) visible.
    const float scroll = std::max(0.f, block.height + 20.f - fieldH);
    const Vec2 origin{field_.x + 8.f, field_.y + 10.f - scroll};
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
    if (caretOn_) {
        const Vec2 c = opt_.text.empty() ? origin : origin + block.caret;
        r.fillRect({c.x + 1.f, c.y + 2.f, 2.f, lh - 4.f}, th::kAccent);
    }
    r.popClip();

    const float by = field_.bottom() + 14.f;
    // Buttons are as wide as their labels, so "Usuń link" fits on narrow phones.
    const auto btnWidth = [&](std::string_view label, float minW) {
        return std::max(minW, std::ceil(r.measureText(label, TextStyle::BodyBold).x) + 36.f);
    };
    const float saveW = btnWidth("Zapisz", 88.f), cancelW = btnWidth("Anuluj", 80.f);
    saveBtn_ = {card_.right() - 16.f - saveW, by, saveW, btnH};
    cancelBtn_ = {saveBtn_.x - 8.f - cancelW, by, cancelW, btnH};
    widgets::button(r, saveBtn_, "Zapisz", true);
    widgets::button(r, cancelBtn_, "Anuluj", false);
    if (opt_.allowLinks) {
        const float room = cancelBtn_.x - 8.f - (card_.x + 16.f);
        std::string_view label = selectedLink_ ? "Usuń link" : "+ Link";
        if (btnWidth(label, 0.f) > room) label = selectedLink_ ? "Usuń" : "+";
        linkBtn_ = {card_.x + 16.f, by, std::min(btnWidth(label, 72.f), room), btnH};
        if (selectedLink_) {
            r.fillRoundedRect(linkBtn_, btnH / 2, th::kDanger);
            widgets::centeredText(r, linkBtn_, label, TextStyle::BodyBold, th::kSurface);
        } else {
            widgets::button(r, linkBtn_, label, false);
        }
    } else {
        linkBtn_ = {};
    }
}

void TextEditor::commit() {
    close();
    onCommit_(opt_.text);
}

void TextEditor::backspace() {
    selectedLink_.reset();
    if (opt_.text.empty()) return;
    auto links = core::findLinks(opt_.text);
    if (!links.empty() && links.back().end == opt_.text.size()) {
        opt_.text.erase(links.back().begin);
        return;
    }
    ui::utf8::popBack(opt_.text);
}

void TextEditor::onGesture(const Gesture& g) {
    if (g.type != Gesture::Type::Tap) return;
    if (saveBtn_.contains(g.pos)) {
        commit();
    } else if (cancelBtn_.contains(g.pos)) {
        close();
    } else if (opt_.allowLinks && selectedLink_ && linkBtn_.contains(g.pos)) {
        // The title the link was showing stays as plain text.
        std::string title;
        if (const auto links = core::findLinks(opt_.text); *selectedLink_ < links.size()) {
            if (const Object* t = app_.doc().find(links[*selectedLink_].target)) title = t->title;
        }
        opt_.text = core::unlinkAt(opt_.text, *selectedLink_, title);
        selectedLink_.reset();
    } else if (opt_.allowLinks && linkBtn_.contains(g.pos)) {
        app_.pickObject(opt_.linkExclude, "Wstaw link do…", [this](const ObjectId& target) {
            const Object* t = app_.doc().find(target);
            if (!opt_.text.empty() && opt_.text.back() != ' ' && opt_.text.back() != '\n') opt_.text += ' ';
            opt_.text += core::makeLink(target, t ? t->title : std::string());
            opt_.text += ' ';
        });
    } else if (!card_.contains(g.pos)) {
        commit();  // tapping outside keeps the edit, like most mobile editors
    } else {
        std::optional<std::size_t> hit;
        for (const auto& [index, rect] : linkRects_) {
            if (rect.contains(g.pos)) hit = index;
        }
        selectedLink_ = hit && hit != selectedLink_ ? hit : std::nullopt;
    }
}

bool TextEditor::onKey(const ui::KeyEvent& e) {
    switch (e.key) {
        case ui::Key::Backspace: backspace(); return true;
        case ui::Key::Enter:
            if (opt_.multiline && !e.shift) opt_.text += '\n';
            else commit();
            return true;
        case ui::Key::Back: close(); return true;
        default: return false;
    }
}

void TextEditor::onText(const ui::TextInputEvent& e) {
    selectedLink_.reset();
    for (char c : e.text) {
        if (c == '\n' && !opt_.multiline) continue;
        opt_.text += c;
    }
    caretOn_ = true;
    caretTimer_ = 0.f;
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
                           std::function<void(const ObjectId&)> onPick)
    : Overlay(app), exclude_(std::move(exclude)), title_(std::move(title)), onPick_(std::move(onPick)) {}

void ObjectPicker::render(ui::Renderer& r, const Rect& vp, const ui::Insets& safe) {
    r.fillRect(vp, th::kScrim);
    const float x = vp.x + safe.left + th::kPad;
    const float w = vp.w - safe.left - safe.right - 2 * th::kPad;
    card_ = {x, vp.y + safe.top + 40.f, w, vp.h - safe.top - safe.bottom - 80.f};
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
        if (o->id == exclude_) continue;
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

}  // namespace drugie::app
