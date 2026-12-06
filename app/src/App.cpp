#include "drugie/app/App.hpp"

#include <algorithm>

#include "drugie/app/CalendarScreen.hpp"
#include "drugie/app/CanvasScreen.hpp"
#include "drugie/app/FractalScreen.hpp"
#include "drugie/app/ObjectScreen.hpp"
#include "drugie/app/Overlays.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/ui/TextLayout.hpp"

namespace drugie::app {

using core::ObjectId;
using core::ObjectKind;

App::App(core::Document& doc, ui::TextInputService& textInput) : doc_(doc), textInput_(textInput) {
    history_.push_back(makeScreen(core::kRootId, false));
    // Objects can disappear (deleted here, or later by a sync); keep history valid.
    docListener_ = doc_.addListener([this](const core::Change& c) {
        if (c.type == core::Change::Type::Deleted) validateHistory();
    });
}

App::~App() { doc_.removeListener(docListener_); }

// ---- navigation --------------------------------------------------------------------

std::unique_ptr<Screen> App::makeScreen(const ObjectId& id, bool details) {
    const core::Object* o = doc_.find(id);
    if (details || !o) return std::make_unique<ObjectScreen>(*this, id, details);
    switch (o->kind) {
        case ObjectKind::Task: return std::make_unique<CanvasScreen>(*this, id);
        case ObjectKind::Calendar: return std::make_unique<CalendarScreen>(*this, id);
        case ObjectKind::MindMap:
        case ObjectKind::MindNode: return std::make_unique<FractalScreen>(*this, id);
        case ObjectKind::TaskList:
        case ObjectKind::Note: break;
    }
    return std::make_unique<ObjectScreen>(*this, id, false);
}

void App::pushScreen(std::unique_ptr<Screen> screen) {
    history_.back()->cancelDrag();
    history_.push_back(std::move(screen));
}

void App::retire(std::unique_ptr<Screen> screen) { retired_.push_back(std::move(screen)); }

void App::navigateTo(const ObjectId& id) {
    if (!doc_.find(id)) return;
    if (id == currentId() && !history_.back()->isDetails()) return;
    pushScreen(makeScreen(id, false));
}

void App::openDetails(const ObjectId& id) {
    if (!doc_.find(id)) return;
    if (id == currentId() && history_.back()->isDetails()) return;
    pushScreen(makeScreen(id, true));
}

bool App::back() {
    if (Overlay* top = topOverlay()) {
        if (!top->onKey({ui::Key::Back})) top->close();
        pruneOverlays();
        return true;
    }
    if (history_.back()->cancelDrag()) return true;
    if (history_.size() <= 1) return false;
    retire(std::move(history_.back()));
    history_.pop_back();
    return true;
}

void App::validateHistory() {
    std::vector<std::unique_ptr<Screen>> kept;
    for (auto& s : history_) {
        const bool dup = !kept.empty() && kept.back()->objectId() == s->objectId() &&
                         kept.back()->isDetails() == s->isDetails();
        if (doc_.find(s->objectId()) && !dup) kept.push_back(std::move(s));
        else retire(std::move(s));
    }
    if (kept.empty() || kept.front()->objectId() != core::kRootId) kept.insert(kept.begin(), makeScreen(core::kRootId, false));
    history_ = std::move(kept);
}

// ---- overlays ----------------------------------------------------------------------

Overlay* App::topOverlay() {
    for (auto it = overlays_.rbegin(); it != overlays_.rend(); ++it) {
        if (!(*it)->isClosed()) return it->get();
    }
    return nullptr;
}

void App::pushOverlay(std::unique_ptr<Overlay> overlay) {
    history_.back()->cancelDrag();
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

void App::createEvent(const ObjectId& calendar, core::TimeMs dayStart) {
    auto created = doc_.create(calendar, ObjectKind::Task, std::string(theme::defaultTitle(ObjectKind::Task)));
    if (!created) {
        showMessage(created.error().message);
        return;
    }
    const ObjectId id = created.value();
    const core::TimeMs start = dayStart + 9 * core::kHourMs;
    (void)doc_.setSchedule(id, core::Schedule{start, start + core::kHourMs, false});
    const core::LocalDate d = core::localDate(dayStart);
    TextEditor::Options opt;
    opt.label = "Wydarzenie: " + std::to_string(d.day) + " " + std::string(theme::monthGenitive(d.month));
    opt.placeholder = "Nazwa wydarzenia";
    pushOverlay(std::make_unique<TextEditor>(*this, std::move(opt), [this, id](std::string text) {
        if (!text.empty()) (void)doc_.setTitle(id, std::move(text));
    }));
}

void App::removeLink(const ObjectId& source, const ObjectId& target) {
    if (doc_.removeLink(source, target)) showMessage("Usunięto powiązanie");
}

void App::removeObject(const ObjectId& id) {
    const core::Object* o = doc_.find(id);
    if (!o) return;
    const std::string title = widgets::titleOf(*o);
    if (doc_.remove(id)) showMessage("Usunięto „" + title + "”");
}

void App::showActions(std::string title, std::vector<Action> actions) {
    pushOverlay(std::make_unique<ActionSheet>(*this, std::move(title), std::move(actions)));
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
        history_.back()->onGesture(g);
    }
    pruneOverlays();
}

void App::onPointer(const ui::PointerEvent& e) {
    retired_.clear();
    pending_.clear();
    gestures_.onPointer(e, pending_);
    for (const ui::Gesture& g : pending_) dispatchGesture(g);
}

void App::onScroll(const ui::ScrollEvent& e) {
    if (Overlay* top = topOverlay()) top->onScroll(e);
    else history_.back()->onScroll(e);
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
    retired_.clear();
    pending_.clear();
    gestures_.update(now, pending_);
    for (const ui::Gesture& g : pending_) dispatchGesture(g);
    history_.back()->update(dt);
    for (auto& o : overlays_) o->update(now, dt);
}

bool App::isAnimating() const {
    return history_.back()->isAnimating() || !overlays_.empty() || gestures_.isPressed() || now_ < messageUntil_;
}

void App::render(ui::Renderer& r) {
    history_.back()->render(r, viewport_, safe_);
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
