#include "drugie/app/App.hpp"

#include <algorithm>

#include "drugie/app/Overlays.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/ui/TextLayout.hpp"

namespace drugie::app {

using core::ObjectId;
using core::ObjectKind;

App::App(core::Document& doc, ui::TextInputService& textInput)
    : doc_(doc), textInput_(textInput), screen_(std::make_unique<ObjectScreen>(*this)) {
    history_.push_back({core::kRootId, 0.f});
    screen_->show(core::kRootId, 0.f);
    // Objects can disappear (deleted here, or later by a sync); keep history valid.
    docListener_ = doc_.addListener([this](const core::Change& c) {
        if (c.type == core::Change::Type::Deleted) validateHistory();
    });
}

App::~App() { doc_.removeListener(docListener_); }

// ---- navigation --------------------------------------------------------------------

void App::navigateTo(const ObjectId& id) {
    if (!doc_.find(id) || id == currentId()) return;
    history_.back().scroll = screen_->scrollOffset();
    history_.push_back({id, 0.f});
    screen_->show(id, 0.f);
}

bool App::back() {
    if (Overlay* top = topOverlay()) {
        if (!top->onKey({ui::Key::Back})) top->close();
        pruneOverlays();
        return true;
    }
    if (screen_->cancelDrag()) return true;
    if (history_.size() <= 1) return false;
    history_.pop_back();
    screen_->show(history_.back().id, history_.back().scroll);
    return true;
}

void App::validateHistory() {
    std::erase_if(history_, [&](const HistoryEntry& e) { return !doc_.find(e.id); });
    if (history_.empty() || history_.front().id != core::kRootId) history_.insert(history_.begin(), {core::kRootId, 0.f});
    // Collapse consecutive duplicates left behind by removals.
    history_.erase(std::unique(history_.begin(), history_.end(),
                               [](const HistoryEntry& a, const HistoryEntry& b) { return a.id == b.id; }),
                   history_.end());
    if (history_.back().id != screen_->objectId()) {
        screen_->show(history_.back().id, history_.back().scroll);
    }
}

// ---- overlays ----------------------------------------------------------------------

Overlay* App::topOverlay() {
    for (auto it = overlays_.rbegin(); it != overlays_.rend(); ++it) {
        if (!(*it)->isClosed()) return it->get();
    }
    return nullptr;
}

void App::pushOverlay(std::unique_ptr<Overlay> overlay) {
    screen_->cancelDrag();
    overlays_.push_back(std::move(overlay));
    syncTextInput();
}

void App::pruneOverlays() {
    std::erase_if(overlays_, [](const std::unique_ptr<Overlay>& o) { return o->isClosed(); });
    syncTextInput();
}

void App::syncTextInput() {
    Overlay* top = topOverlay();
    const bool want = top && top->wantsTextInput();
    if (want && !textInputActive_) textInput_.startTextInput(top->textInputArea());
    if (!want && textInputActive_) textInput_.stopTextInput();
    textInputActive_ = want;
}

void App::beginCreate(const ObjectId& parent) {
    const core::Object* p = doc_.find(parent);
    if (!p) return;
    const auto kinds = core::allowedChildren(p->kind);
    if (kinds.empty()) return;
    if (kinds.size() == 1) {
        createAndName(parent, kinds.front());
        return;
    }
    pushOverlay(std::make_unique<CreateSheet>(*this, parent, [this, parent](ObjectKind kind) {
        createAndName(parent, kind);
    }));
}

void App::createAndName(const ObjectId& parent, ObjectKind kind) {
    auto created = doc_.create(parent, kind, std::string(theme::defaultTitle(kind)));
    if (!created) {
        showMessage(created.error().message);
        return;
    }
    const ObjectId id = created.value();
    TextEditor::Options opt;
    opt.label = "Nazwa: " + std::string(core::kindDisplayName(kind));
    opt.placeholder = std::string(theme::defaultTitle(kind));
    pushOverlay(std::make_unique<TextEditor>(*this, std::move(opt), [this, id, kind](std::string text) {
        if (text.empty()) text = std::string(theme::defaultTitle(kind));
        (void)doc_.setTitle(id, std::move(text));
    }));
}

void App::editTitle(const ObjectId& id) {
    const core::Object* o = doc_.find(id);
    if (!o) return;
    TextEditor::Options opt;
    opt.label = "Nazwa";
    opt.text = o->title;
    opt.placeholder = std::string(theme::defaultTitle(o->kind));
    pushOverlay(std::make_unique<TextEditor>(*this, std::move(opt), [this, id](std::string text) {
        if (!text.empty()) (void)doc_.setTitle(id, std::move(text));
    }));
}

void App::editBody(const ObjectId& id) {
    const core::Object* o = doc_.find(id);
    if (!o) return;
    TextEditor::Options opt;
    opt.label = o->kind == ObjectKind::Note ? "Treść notatki" : "Opis";
    opt.text = o->body;
    opt.placeholder = "Pisz… (+ Link wstawia odnośnik do dowolnego obiektu)";
    opt.multiline = true;
    opt.allowLinks = true;
    opt.linkExclude = id;
    pushOverlay(std::make_unique<TextEditor>(*this, std::move(opt), [this, id](std::string text) {
        (void)doc_.setBody(id, std::move(text));
    }));
}

void App::pickObject(const ObjectId& exclude, std::string title, std::function<void(const ObjectId&)> onPick) {
    pushOverlay(std::make_unique<ObjectPicker>(*this, exclude, std::move(title), std::move(onPick)));
}

void App::showMessage(std::string text) {
    message_ = std::move(text);
    messageUntil_ = now_ + 2500;
}

// ---- input -----------------------------------------------------------------------------

void App::setViewport(float width, float height, ui::Insets safe) {
    viewport_ = {0.f, 0.f, width, height};
    safe_ = safe;
}

void App::dispatchGesture(const ui::Gesture& g) {
    if (Overlay* top = topOverlay()) {
        top->onGesture(g);
    } else {
        screen_->onGesture(g);
    }
    pruneOverlays();
}

void App::onPointer(const ui::PointerEvent& e) {
    pending_.clear();
    gestures_.onPointer(e, pending_);
    for (const ui::Gesture& g : pending_) dispatchGesture(g);
}

void App::onScroll(const ui::ScrollEvent& e) {
    if (Overlay* top = topOverlay()) top->onScroll(e);
    else screen_->onScroll(e);
}

void App::onKey(const ui::KeyEvent& e) {
    if (e.key == ui::Key::Back) {
        back();
        return;
    }
    if (Overlay* top = topOverlay()) top->onKey(e);
    pruneOverlays();
}

void App::onText(const ui::TextInputEvent& e) {
    if (Overlay* top = topOverlay()) top->onText(e);
}

void App::update(ui::TimeMs now) {
    const float dt = lastUpdate_ == 0 ? 0.f : std::min(0.1f, static_cast<float>(now - lastUpdate_) / 1000.f);
    lastUpdate_ = now;
    now_ = now;
    pending_.clear();
    gestures_.update(now, pending_);
    for (const ui::Gesture& g : pending_) dispatchGesture(g);
    screen_->update(dt);
    for (auto& o : overlays_) o->update(now, dt);
}

bool App::isAnimating() const {
    return screen_->isAnimating() || !overlays_.empty() || gestures_.isPressed() || now_ < messageUntil_;
}

void App::render(ui::Renderer& r) {
    screen_->render(r, viewport_, safe_);
    for (auto& o : overlays_) {
        if (!o->isClosed()) o->render(r, viewport_, safe_);
    }
    if (now_ < messageUntil_ && !message_.empty()) {
        const float maxW = viewport_.w - 64.f;
        const std::string text = ui::ellipsize(r, message_, ui::TextStyle::Body, maxW - 32.f);
        const ui::Vec2 sz = r.measureText(text, ui::TextStyle::Body);
        const ui::Rect toast{viewport_.center().x - (sz.x + 32.f) / 2,
                             viewport_.bottom() - safe_.bottom - theme::kFabSize - 48.f - 16.f, sz.x + 32.f, 44.f};
        r.fillRoundedRect(toast, 22.f, theme::kText.withAlpha(230));
        r.drawText(text, {toast.x + 16.f, toast.center().y - r.lineHeight(ui::TextStyle::Body) / 2},
                   ui::TextStyle::Body, theme::kSurface);
    }
}

}  // namespace drugie::app
