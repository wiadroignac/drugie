#include "drugie/app/App.hpp"

#include <algorithm>
#include <typeinfo>

#include "drugie/app/CalendarScreen.hpp"
#include "drugie/app/CanvasScreen.hpp"
#include "drugie/app/DeadlinesScreen.hpp"
#include "drugie/app/ObjectScreen.hpp"
#include "drugie/app/Overlays.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/TimelineScreen.hpp"
#include "drugie/app/TimetableScreen.hpp"
#include "drugie/core/Views.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/ui/TextLayout.hpp"

namespace drugie::app {

using core::ObjectId;
using core::ObjectKind;

App::App(core::Document& doc, ui::TextInputService& textInput, ui::DeviceCalendarService* calendar)
    : doc_(doc), textInput_(textInput), calendar_(calendar) {
    auto timeline = doc_.ensureTimeline();
    // The former general task becomes an ordinary task on the timeline (once).
    (void)doc_.retireRootTask();
    history_.push_back(makeScreen(timeline ? timeline.value() : core::kRootId, false));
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
        case ObjectKind::MindNode: return std::make_unique<CanvasScreen>(*this, id);
        case ObjectKind::Timeline: return std::make_unique<TimelineScreen>(*this, id);
        case ObjectKind::Timetable: return std::make_unique<TimetableScreen>(*this, id);
        case ObjectKind::Day:
        case ObjectKind::TaskList:
        case ObjectKind::Note:
        case ObjectKind::Agenda:
        case ObjectKind::Event: break;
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

const std::vector<ui::DeviceEvent>& App::deviceEvents(core::TimeMs from, core::TimeMs to) {
    // Only what really overlaps (an all-day event matched in UTC may fall on the day before).
    const auto fetch = [&] {
        std::vector<ui::DeviceEvent> out = calendar_ ? calendar_->events(from, to) : std::vector<ui::DeviceEvent>{};
        std::erase_if(out, [&](const ui::DeviceEvent& e) {
            return e.startMs >= to || std::max(e.endMs, e.startMs + 1) <= from;
        });
        return out;
    };
    for (DeviceCache& c : deviceCache_) {
        if (c.from != from || c.to != to) continue;
        // Refreshed now and then (the phone's calendars change on their own;
        // empty: maybe access is being granted right now).
        if (calendar_ && now_ >= c.fetched + (c.events.empty() ? 3'000 : 30'000)) {
            c.events = fetch();
            c.fetched = now_;
        }
        return c.events;
    }
    if (deviceCache_.size() >= 16) deviceCache_.erase(deviceCache_.begin());
    DeviceCache c{from, to, now_, fetch()};
    deviceCache_.push_back(std::move(c));
    return deviceCache_.back().events;
}

void App::openDeadlines() {
    const core::Object* timeline = doc_.timeline();
    if (!timeline) return;
    pushScreen(std::make_unique<DeadlinesScreen>(*this, timeline->id));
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
    if (history_.back()->handleBack()) return true;
    if (history_.size() <= 1) return false;
    retire(std::move(history_.back()));
    history_.pop_back();
    return true;
}

void App::validateHistory() {
    std::vector<std::unique_ptr<Screen>> kept;
    for (auto& s : history_) {
        const bool dup = !kept.empty() && kept.back()->objectId() == s->objectId() &&
                         kept.back()->isDetails() == s->isDetails() && typeid(*kept.back()) == typeid(*s);
        if (doc_.find(s->objectId()) && !dup) kept.push_back(std::move(s));
        else retire(std::move(s));
    }
    // The bottom of the history is the timeline.
    const core::Object* home = kept.empty() ? nullptr : doc_.find(kept.front()->objectId());
    if (!home || home->kind != ObjectKind::Timeline || kept.front()->isDetails()) {
        auto timeline = doc_.ensureTimeline();
        kept.insert(kept.begin(), makeScreen(timeline ? timeline.value() : core::kRootId, false));
    }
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
    const auto kinds = core::creatableChildren(p->kind);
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
    const core::Object* p = doc_.find(parent);
    if (!p || !core::canContain(p->kind, kind)) return;
    // Nothing is created until the name is confirmed: "Anuluj" leaves the document untouched.
    TextEditor::Options opt;
    opt.label = "Nazwa: " + std::string(core::kindDisplayName(kind));
    opt.placeholder = std::string(theme::defaultTitle(kind));
    pushOverlay(std::make_unique<TextEditor>(*this, std::move(opt), [this, parent, kind](std::string text) {
        if (text.empty()) text = std::string(theme::defaultTitle(kind));
        // On a list a new task comes first, at the top.
        const core::Object* p = doc_.find(parent);
        const std::optional<std::size_t> at =
            p && p->kind == ObjectKind::TaskList ? std::optional<std::size_t>(0) : std::nullopt;
        auto created = doc_.create(parent, kind, std::move(text), at);
        if (!created) showMessage(created.error().message);
    }));
}

void App::createEvent(const ObjectId& calendar, core::TimeMs dayStart) {
    const core::Object* c = doc_.find(calendar);
    if (!c || c->kind != ObjectKind::Calendar) return;
    const core::LocalDate d = core::localDate(dayStart);
    TextEditor::Options opt;
    opt.label = "Wydarzenie: " + std::to_string(d.day) + " " + std::string(theme::monthGenitive(d.month));
    opt.placeholder = "Nazwa wydarzenia";
    pushOverlay(std::make_unique<TextEditor>(*this, std::move(opt), [this, calendar, dayStart](std::string text) {
        if (text.empty()) text = std::string(theme::defaultTitle(ObjectKind::Task));
        auto created = doc_.create(calendar, ObjectKind::Task, std::move(text));
        if (!created) {
            showMessage(created.error().message);
            return;
        }
        const core::TimeMs start = dayStart + 9 * core::kHourMs;
        (void)doc_.setSchedule(created.value(), core::Schedule{start, start + core::kHourMs, false});
    }));
}

void App::createTimelineEvent(core::TimeMs start) {
    auto timeline = doc_.ensureTimeline();
    auto created = timeline ? doc_.create(timeline.value(), ObjectKind::Event, std::string()) : timeline;
    if (!created) {
        showMessage(created.error().message);
        return;
    }
    (void)doc_.setSchedule(created.value(), core::Schedule{start, start + core::kHourMs, false});
    openNewEvent(created.value());
}

void App::openNewEvent(const ObjectId& id) {
    // Its whole details page at once, the name ready to be typed in place.
    openDetails(id);
    if (auto* page = dynamic_cast<ObjectScreen*>(&currentScreen())) page->editTitleWhenShown();
}

void App::createOnTimeline(ObjectKind kind, core::TimeMs anchor, float x, float y) {
    TextEditor::Options opt;
    opt.label = "Nazwa: " + std::string(core::kindDisplayName(kind));
    opt.placeholder = std::string(theme::defaultTitle(kind));
    pushOverlay(std::make_unique<TextEditor>(*this, std::move(opt), [this, kind, anchor, x, y](std::string text) {
        if (text.empty()) text = std::string(theme::defaultTitle(kind));
        auto timeline = doc_.ensureTimeline();
        auto created = timeline ? doc_.create(timeline.value(), kind, std::move(text)) : timeline;
        if (!created) {
            showMessage(created.error().message);
            return;
        }
        (void)doc_.setAnchor(created.value(), anchor);
        (void)doc_.setPosition(created.value(), {x, y});  // its place on today's canvas
    }));
}

void App::createTimetableItem(const ObjectId& timetable, ObjectKind kind, core::TimeMs relative) {
    const core::Object* tt = doc_.find(timetable);
    if (!tt || tt->kind != ObjectKind::Timetable) return;
    if (kind == ObjectKind::Event) {  // an event: straight to its details page
        auto created = doc_.create(timetable, kind, std::string());
        if (!created) {
            showMessage(created.error().message);
            return;
        }
        const core::TimeMs cycle = static_cast<core::TimeMs>(core::cycleDaysOf(*doc_.find(timetable))) * core::kDayMs;
        (void)doc_.setSchedule(created.value(), core::Schedule{relative, std::min(relative + core::kHourMs, cycle - 1), false});
        openNewEvent(created.value());
        return;
    }
    TextEditor::Options opt;
    opt.label = std::string(core::kindDisplayName(kind)) + ": " + widgets::cycleLabel(relative);
    opt.placeholder = std::string(theme::defaultTitle(kind));
    pushOverlay(std::make_unique<TextEditor>(*this, std::move(opt), [this, timetable, kind, relative](std::string text) {
        if (text.empty()) text = std::string(theme::defaultTitle(kind));
        auto created = doc_.create(timetable, kind, std::move(text));
        if (!created) {
            showMessage(created.error().message);
            return;
        }
        const core::Object* tt = doc_.find(timetable);
        const core::TimeMs cycle = static_cast<core::TimeMs>(tt ? core::cycleDaysOf(*tt) : 7) * core::kDayMs;
        (void)doc_.setSchedule(created.value(),
                               core::Schedule{relative, std::min(relative + core::kHourMs, cycle - 1), false});
    }));
}

void App::pickTimetableStart(const ObjectId& timetable) {
    const core::Object* tt = doc_.find(timetable);
    if (!tt) return;
    const core::TimeMs start = core::timetableStart(*tt);
    pushOverlay(std::make_unique<DatePicker>(*this, "Rozkład od: " + widgets::titleOf(*tt),
                                             core::Schedule{start, start, true}, [this, timetable](core::Schedule s) {
        (void)doc_.setAnchor(timetable, core::startOfLocalDay(s.startMs));
        showMessage("Od " + widgets::whenLabel(core::Schedule{s.startMs, s.startMs, true}, doc_.now()));
    }));
}

void App::pickDisplayStart(const ObjectId& task) {
    const core::Object* t = doc_.find(task);
    if (!t) return;
    const core::TimeMs initial = t->anchorMs ? t->anchorMs : core::startOfLocalDay(doc_.now());
    pushOverlay(std::make_unique<DatePicker>(*this, "Pokazuj od: " + widgets::titleOf(*t),
                                             core::Schedule{initial, initial, true}, [this, task](core::Schedule s) {
        (void)doc_.setAnchor(task, core::startOfLocalDay(s.startMs));
    }));
}

void App::pickTimetablePause(const ObjectId& timetable) {
    const core::Object* tt = doc_.find(timetable);
    if (!tt) return;
    // A month: days the timetable runs, days it is called off (crossed out).
    // Tap the first and the last day of a stretch: called off (or back on, if all were off).
    auto first = std::make_shared<core::TimeMs>(0);
    const auto cancelled = [this, timetable](core::TimeMs day) {
        const core::Object* t = doc_.find(timetable);
        const core::TimeMs mid = day + 12 * core::kHourMs;
        return t && std::any_of(t->pauses.begin(), t->pauses.end(),
                                [mid](const auto& p) { return mid >= p.first && mid < p.second; });
    };
    auto look = [this, timetable, first, cancelled](core::TimeMs day) {
        MonthSheet::DayLook l;
        const core::Object* t = doc_.find(timetable);
        if (!t) return l;
        if (*first == day) {
            l.fill = theme::kPresent;
            l.text = theme::kSurface;
        } else if (day < core::timetableStart(*t)) {
            l.text = theme::kTextMuted;  // before it starts
        } else if (cancelled(day)) {
            l.fill = theme::kDanger.withAlpha(36);
            l.text = theme::kDanger;
            l.strike = true;
        } else {
            l.fill = theme::kindColor(ObjectKind::Timetable).withAlpha(50);
        }
        return l;
    };
    auto page = std::make_shared<MonthSheet*>(nullptr);  // the sheet, once made (its hint changes)
    auto onDay = [this, timetable, first, cancelled, page](core::TimeMs day) {
        if (!*first) {
            *first = day;
            if (*page) (*page)->setHint("Teraz ostatni dzień okresu");
            return false;
        }
        const core::TimeMs a = std::min(*first, day), b = std::max(*first, day);
        *first = 0;
        if (*page) (*page)->setHint("Dotknij pierwszego i ostatniego dnia okresu");
        const core::Object* t = doc_.find(timetable);
        if (!t) return true;
        bool allOff = true;
        for (core::TimeMs d = a; d <= b; d = core::nextMidnight(d)) allOff = allOff && cancelled(d);
        const core::TimeMs end = core::nextMidnight(b);
        std::vector<std::pair<core::TimeMs, core::TimeMs>> pauses;
        if (allOff) {  // back on: cut the stretch out
            for (const auto& [from, to] : t->pauses) {
                if (to <= a || from >= end) {
                    pauses.emplace_back(from, to);
                    continue;
                }
                if (from < a) pauses.emplace_back(from, a);
                if (to > end) pauses.emplace_back(end, to);
            }
        } else {
            pauses = t->pauses;
            pauses.emplace_back(a, end);
        }
        (void)doc_.setPauses(timetable, std::move(pauses));
        return false;
    };
    auto sheet = std::make_unique<MonthSheet>(*this, "Odwołania: " + widgets::titleOf(*tt), doc_.now(), onDay, look,
                                              "Dotknij pierwszego i ostatniego dnia okresu");
    *page = sheet.get();
    pushOverlay(std::move(sheet));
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

void App::toggleDone(const ObjectId& id) {
    const core::Object* o = doc_.find(id);
    if (!o) return;
    if (o->done || core::undoneTasksInside(doc_, id).empty()) {
        if (auto s = doc_.setDone(id, !o->done); !s) showMessage(s.error().message);
        return;
    }
    pushOverlay(std::make_unique<DoneCheckSheet>(*this, id));
}

void App::confirmRemove(const ObjectId& id) {
    const core::Object* o = doc_.find(id);
    if (!o) return;
    std::size_t inside = 0;
    std::vector<ObjectId> stack(o->children.begin(), o->children.end());
    while (!stack.empty()) {
        const core::Object* k = doc_.find(stack.back());
        stack.pop_back();
        if (!k) continue;
        ++inside;
        stack.insert(stack.end(), k->children.begin(), k->children.end());
    }
    std::string question = "Usunąć „" + widgets::titleOf(*o) + "”";
    if (inside) question += " razem z zawartością (" + theme::elementCount(inside) + ")";
    question += "?";
    showActions(std::move(question), {Action{"Usuń", [this, id] { removeObject(id); }, true}, Action{"Anuluj", {}}});
}

void App::showActions(std::string title, std::vector<Action> actions) {
    pushOverlay(std::make_unique<ActionSheet>(*this, std::move(title), std::move(actions)));
}

void App::editTitle(const ObjectId& id, std::optional<ui::Rect> area) {
    const core::Object* o = doc_.find(id);
    if (!o) return;
    TextEditor::Options opt;
    opt.inlineArea = area;
    opt.inlineStyle = ui::TextStyle::BodyBold;
    opt.label = "Nazwa";
    opt.text = o->title;
    opt.placeholder = std::string(theme::defaultTitle(o->kind));
    pushOverlay(std::make_unique<TextEditor>(*this, std::move(opt), [this, id](std::string text) {
        if (!text.empty()) (void)doc_.setTitle(id, std::move(text));
    }));
}

void App::editBody(const ObjectId& id, std::optional<ui::Rect> area) {
    const core::Object* o = doc_.find(id);
    if (!o) return;
    TextEditor::Options opt;
    opt.inlineArea = area;
    opt.inlineStyle = ui::TextStyle::Body;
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

void App::pickObject(const ObjectId& exclude, std::string title, std::function<void(const ObjectId&)> onPick,
                     std::function<bool(const core::Object&)> filter) {
    pushOverlay(std::make_unique<ObjectPicker>(*this, exclude, std::move(title), std::move(onPick), std::move(filter)));
}

namespace {
std::string dayLabel(core::TimeMs t) {
    const core::LocalDate d = core::localDate(t);
    return std::to_string(d.day) + " " + std::string(theme::monthGenitive(d.month));
}

// Nearest task or the timeline containing `id` (where a detached map or a new calendar goes).
ObjectId taskAbove(const core::Document& doc, const ObjectId& id) {
    const core::Object* o = doc.find(id);
    while (o && !o->parent.empty()) {
        o = doc.find(o->parent);
        if (o && (o->kind == ObjectKind::Task || o->kind == ObjectKind::Timeline) && o->id != core::kRootId) return o->id;
    }
    const core::Object* timeline = doc.timeline();
    return timeline ? timeline->id : core::kRootId;
}

bool isMind(ObjectKind k) { return k == ObjectKind::MindMap || k == ObjectKind::MindNode; }
}  // namespace

void App::setDeadline(const ObjectId& task) {
    const core::Object* t = doc_.find(task);
    if (!t || (t->kind != ObjectKind::Task && t->kind != ObjectKind::Event)) return;
    core::Schedule initial = t->schedule.value_or(core::Schedule{});
    if (const core::Object* p = doc_.find(t->parent); p && p->kind == ObjectKind::Timetable && t->schedule) {
        const core::TimeMs base = core::timetableStart(*p);
        initial = {core::timetableTime(base, t->schedule->startMs), core::timetableTime(base, t->schedule->endMs), false};
    }
    const bool event = t->kind == ObjectKind::Event;
    pushOverlay(std::make_unique<DatePicker>(*this, (event ? "Czas: " : "Termin: ") + widgets::titleOf(*t), initial,
                                             [this, task](core::Schedule s) {
        const core::Object* t = doc_.find(task);
        if (!t) return;
        const core::Object* parent = doc_.find(t->parent);
        if (parent && parent->kind == ObjectKind::Timetable) {  // a time within the cycle
            const core::TimeMs base = core::timetableStart(*parent);
            const int n = core::cycleDaysOf(*parent);
            const core::TimeMs day = core::startOfLocalDay(s.startMs);
            const int index = std::clamp(static_cast<int>(std::llround(static_cast<double>(day - base) / core::kDayMs)), 0, n - 1);
            const core::TimeMs rel = index * core::kDayMs + (s.startMs - day);
            const core::TimeMs length = std::max<core::TimeMs>(0, s.endMs - s.startMs);
            (void)doc_.setSchedule(task, core::Schedule{rel, std::min(rel + length, n * core::kDayMs - 1), false});
            showMessage(widgets::cycleLabel(rel));
            return;
        }
        const bool inPlace = t->kind == ObjectKind::Event ||
                             (parent && (parent->kind == ObjectKind::Calendar || parent->kind == ObjectKind::Timeline));
        if (inPlace) {
            (void)doc_.setSchedule(task, s);
            showMessage("Termin: " + dayLabel(s.startMs));
            return;
        }
        auto moveInto = [this, task, s](const ObjectId& cal) {
            if (auto st = doc_.move(task, cal, doc_.children(cal).size()); !st) {
                showMessage(st.error().message);
                return;
            }
            (void)doc_.setSchedule(task, s);
            const core::Object* c = doc_.find(cal);
            showMessage("W kalendarzu „" + (c ? widgets::titleOf(*c) : std::string()) + "”, " + dayLabel(s.startMs));
        };
        std::vector<ObjectId> calendars;
        for (const core::Object* o : doc_.liveObjects())
            if (o->kind == ObjectKind::Calendar) calendars.push_back(o->id);
        if (calendars.size() == 1) {
            moveInto(calendars.front());
        } else if (calendars.empty()) {
            auto cal = doc_.create(taskAbove(doc_, task), ObjectKind::Calendar,
                                   std::string(theme::defaultTitle(ObjectKind::Calendar)));
            if (!cal) showMessage(cal.error().message);
            else moveInto(cal.value());
        } else {
            pickObject(task, "Do którego kalendarza?", moveInto,
                       [](const core::Object& o) { return o.kind == ObjectKind::Calendar; });
        }
    }, event));  // an event also gets its end
}

void App::addSuperTask(const ObjectId& task) {
    const core::Object* t = doc_.find(task);
    if (!t || t->kind != ObjectKind::Task) return;
    TextEditor::Options opt;
    opt.label = "Nadzadanie dla: " + widgets::titleOf(*t);
    opt.placeholder = "Nazwa nadzadania";
    pushOverlay(std::make_unique<TextEditor>(*this, std::move(opt), [this, task](std::string text) {
        if (text.empty()) text = "Nadzadanie";
        const std::string title = text;
        if (auto r = doc_.wrapInTask(task, std::move(text)); !r) showMessage(r.error().message);
        else showMessage("Dodano nadzadanie „" + title + "”");
    }));
}

void App::moveThoughtUp(const ObjectId& id) {
    const core::Object* o = doc_.find(id);
    const core::Object* p = o ? doc_.find(o->parent) : nullptr;
    const core::Object* gp = p ? doc_.find(p->parent) : nullptr;
    if (!o || !p || p->kind != ObjectKind::MindNode || !gp || !isMind(gp->kind)) {
        showMessage("Ta myśl nie ma nadmyśli");
        return;
    }
    const auto& siblings = gp->children;
    const auto it = std::find(siblings.begin(), siblings.end(), p->id);
    const std::size_t index = it == siblings.end() ? siblings.size() : static_cast<std::size_t>(it - siblings.begin()) + 1;
    if (auto s = doc_.moveAs(id, gp->id, index, ObjectKind::MindNode); !s) showMessage(s.error().message);
    else showMessage("Przeniesiono do „" + widgets::titleOf(*gp) + "”");
}

void App::moveThoughtTo(const ObjectId& id) {
    const core::Object* o = doc_.find(id);
    if (!o || !isMind(o->kind)) return;
    const ObjectId self = id, parent = o->parent;
    pickObject(id, "Przenieś do myśli lub mapy…",
               [this, self](const ObjectId& target) {
                   if (auto s = doc_.moveAs(self, target, doc_.children(target).size(), ObjectKind::MindNode); !s) {
                       showMessage(s.error().message);
                   } else if (const core::Object* t = doc_.find(target)) {
                       showMessage("Przeniesiono do „" + widgets::titleOf(*t) + "”");
                   }
               },
               [this, self, parent](const core::Object& t) {
                   if (!isMind(t.kind) || t.id == parent) return false;
                   for (const ObjectId& a : doc_.pathTo(t.id))
                       if (a == self) return false;  // not into its own branches
                   return true;
               });
}

std::optional<ObjectKind> kindInside(ObjectKind self, ObjectKind parent) {
    if (core::canContain(parent, self)) return self;
    if (isMind(self)) {
        const ObjectKind other = self == ObjectKind::MindMap ? ObjectKind::MindNode : ObjectKind::MindMap;
        if (core::canContain(parent, other)) return other;
    }
    return std::nullopt;
}

std::optional<App::Home> App::outerHome(const ObjectId& id, const ObjectId& from) const {
    const core::Object* o = doc_.find(id);
    const core::Object* below = doc_.find(from);
    if (!o || !below || id == core::kRootId) return std::nullopt;
    for (const core::Object* p = doc_.find(below->parent); p; below = p, p = doc_.find(p->parent)) {
        if (p->id == core::kRootId) break;  // it only holds the timeline
        const auto kind = kindInside(o->kind, p->kind);
        if (!kind) continue;
        for (const core::Object* k : doc_.children(id))  // its content must fit the new kind
            if (!core::canContain(*kind, k->kind)) return std::nullopt;
        // Right after the element it came out of, when that is a direct child.
        const auto it = std::find(p->children.begin(), p->children.end(), below->id);
        const std::size_t index =
            it == p->children.end() ? p->children.size() : static_cast<std::size_t>(it - p->children.begin()) + 1;
        return Home{p->id, *kind, index};
    }
    return std::nullopt;
}

std::string App::pullOutLabel(const ObjectId& id, const ObjectId& from) const {
    const auto home = outerHome(id, from);
    const core::Object* p = home ? doc_.find(home->parent) : nullptr;
    return p ? "Wyjmij do: " + widgets::titleOf(*p) : std::string();
}

bool App::pullOut(const ObjectId& id, const ObjectId& from) {
    const auto home = outerHome(id, from);
    if (!home) {
        showMessage("Nie ma gdzie wyjąć");
        return false;
    }
    if (auto s = doc_.moveAs(id, home->parent, home->index, home->kind); !s) {
        showMessage(s.error().message);
        return false;
    }
    if (const core::Object* p = doc_.find(home->parent)) showMessage("Wyjęto do „" + widgets::titleOf(*p) + "”");
    return true;
}

bool App::moveInto(const ObjectId& id, const ObjectId& container, std::size_t index) {
    const core::Object* o = doc_.find(id);
    const core::Object* c = doc_.find(container);
    if (!o || !c || o->parent == container) return false;
    const auto kind = kindInside(o->kind, c->kind);
    if (!kind) {
        showMessage(std::string(core::kindDisplayName(c->kind)) + " nie może zawierać: " +
                    std::string(core::kindDisplayName(o->kind)));
        return false;
    }
    if (auto s = doc_.moveAs(id, container, std::min(index, c->children.size()), *kind); !s) {
        showMessage(s.error().message);
        return false;
    }
    showMessage("Przeniesiono do „" + widgets::titleOf(*c) + "”");
    return true;
}

void App::detachThought(const ObjectId& id) {
    const core::Object* o = doc_.find(id);
    if (!o || o->kind != ObjectKind::MindNode) return;
    const ObjectId task = taskAbove(doc_, id);
    if (auto s = doc_.moveAs(id, task, doc_.children(task).size(), ObjectKind::MindMap); !s) {
        showMessage(s.error().message);
    } else if (const core::Object* t = doc_.find(task)) {
        showMessage("Osobna mapa na kanwie „" + widgets::titleOf(*t) + "”");
    }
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
