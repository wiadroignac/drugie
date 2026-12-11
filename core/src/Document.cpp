#include "drugie/core/Document.hpp"

#include <algorithm>
#include <deque>
#include <unordered_set>

#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"

namespace drugie::core {

namespace {

Object makeRoot(TimeMs now, const std::string& device) {
    Object root;
    root.id = kRootId;
    root.kind = kRootKind;
    root.title = "Korzeń";  // never shown: it only holds the timeline
    root.createdMs = now;
    root.updatedMs = now;
    root.rev = 1;
    root.updatedBy = device;
    return root;
}

Error notFound(const ObjectId& id) { return makeError(ErrorCode::NotFound, "object not found: " + id); }

Error nestingError(ObjectKind parent, ObjectKind child) {
    return makeError(ErrorCode::NestingViolation, std::string(kindDisplayName(parent)) + " nie może zawierać: " +
                                                      std::string(kindDisplayName(child)));
}

}  // namespace

Document::Document(std::string deviceId, Clock clock) : deviceId_(std::move(deviceId)), clock_(std::move(clock)) {
    if (!clock_) clock_ = systemNowMs;
    objects_.emplace(kRootId, makeRoot(clock_(), deviceId_));
}

// ---- queries -----------------------------------------------------------------

const Object& Document::root() const { return objects_.at(kRootId); }

const Object* Document::find(const ObjectId& id) const {
    auto it = objects_.find(id);
    if (it == objects_.end() || it->second.deleted) return nullptr;
    return &it->second;
}

const Object* Document::findIncludingDeleted(const ObjectId& id) const {
    auto it = objects_.find(id);
    return it == objects_.end() ? nullptr : &it->second;
}

std::vector<const Object*> Document::children(const ObjectId& id) const {
    std::vector<const Object*> out;
    if (const Object* o = find(id)) {
        out.reserve(o->children.size());
        for (const ObjectId& c : o->children) {
            if (const Object* child = find(c)) out.push_back(child);
        }
    }
    return out;
}

std::vector<const Object*> Document::liveObjects() const {
    std::vector<const Object*> out;
    // Depth-first from the root gives a stable, human-friendly order.
    std::vector<const Object*> stack{&root()};
    while (!stack.empty()) {
        const Object* o = stack.back();
        stack.pop_back();
        out.push_back(o);
        auto kids = children(o->id);
        for (auto it = kids.rbegin(); it != kids.rend(); ++it) stack.push_back(*it);
    }
    return out;
}

std::size_t Document::liveCount() const {
    return static_cast<std::size_t>(
        std::count_if(objects_.begin(), objects_.end(), [](const auto& kv) { return !kv.second.deleted; }));
}

std::vector<ObjectId> Document::pathTo(const ObjectId& id) const {
    std::vector<ObjectId> path;
    const Object* o = find(id);
    std::size_t guard = objects_.size() + 1;
    while (o && guard-- > 0) {
        path.push_back(o->id);
        if (o->parent.empty()) break;
        o = find(o->parent);
    }
    std::reverse(path.begin(), path.end());
    if (path.empty() || path.front() != kRootId) return {};
    return path;
}

bool Document::isInSubtree(const ObjectId& id, const ObjectId& ancestor) const {
    const Object* o = find(id);
    std::size_t guard = objects_.size() + 1;
    while (o && guard-- > 0) {
        if (o->id == ancestor) return true;
        if (o->parent.empty()) return false;
        o = find(o->parent);
    }
    return false;
}

std::vector<ObjectId> Document::backlinks(const ObjectId& id) const {
    std::vector<ObjectId> out;
    for (const Object* o : liveObjects()) {
        if (o->id == id) continue;
        bool hit = std::find(o->refs.begin(), o->refs.end(), id) != o->refs.end();
        if (!hit) {
            for (const LinkSpan& l : findLinks(o->body)) {
                if (l.target == id) {
                    hit = true;
                    break;
                }
            }
        }
        if (hit) out.push_back(o->id);
    }
    return out;
}

std::vector<ObjectId> Document::outgoingLinks(const ObjectId& id) const {
    std::vector<ObjectId> out;
    const Object* o = find(id);
    if (!o) return out;
    auto add = [&](const ObjectId& t) {
        if (t != id && find(t) && std::find(out.begin(), out.end(), t) == out.end()) out.push_back(t);
    };
    for (const ObjectId& r : o->refs) add(r);
    for (const LinkSpan& l : findLinks(o->body)) add(l.target);
    return out;
}

// ---- helpers -------------------------------------------------------------------

Object* Document::mut(const ObjectId& id) {
    auto it = objects_.find(id);
    if (it == objects_.end() || it->second.deleted) return nullptr;
    return &it->second;
}

Status Document::checkLive(const ObjectId& id, Object** out) {
    *out = mut(id);
    if (!*out) return notFound(id);
    return Ok{};
}

void Document::touch(Object& o) {
    o.updatedMs = std::max(clock_(), o.updatedMs);
    ++o.rev;
    o.updatedBy = deviceId_;
}

void Document::emit(Change::Type type, const ObjectId& id) {
    auto snapshot = listeners_;  // listeners may unsubscribe while being called
    for (auto& [token, fn] : snapshot) fn(Change{type, id});
}

TimeMs Document::defaultScheduleStart() const { return startOfLocalDay(clock_()) + 9 * kHourMs; }

void Document::applyContainerRules(Object& child, const Object& parent) {
    if (parent.kind == ObjectKind::Timetable) {  // within its cycle: day 1, 9:00 unless set
        if (!child.schedule) child.schedule = Schedule{9 * kHourMs, 10 * kHourMs, false};
        return;
    }
    if (child.kind == ObjectKind::Event && !child.schedule) {  // the next full hour
        const TimeMs now = clock_();
        const TimeMs start = startOfLocalDay(now) + ((now - startOfLocalDay(now)) / kHourMs + 1) * kHourMs;
        child.schedule = Schedule{start, start + kHourMs, false};
    }
    if (child.kind != ObjectKind::Task) return;
    if (parent.kind == ObjectKind::Calendar && !child.schedule) {
        const TimeMs start = defaultScheduleStart();
        child.schedule = Schedule{start, start + kHourMs, false};
    } else if (parent.kind == ObjectKind::TaskList) {
        child.schedule.reset();  // lists hold undated ("bezterminowe") tasks
    }
}

// ---- mutations -------------------------------------------------------------------

Result<ObjectId> Document::create(const ObjectId& parentId, ObjectKind kind, std::string title,
                                  std::optional<std::size_t> index) {
    Object* parent = mut(parentId);
    if (!parent) return notFound(parentId);
    if (!canContain(parent->kind, kind)) return nestingError(parent->kind, kind);
    if (!isCreatable(kind))
        return makeError(ErrorCode::InvalidArgument, std::string(kindDisplayName(kind)) + " powstaje sam");
    return insert(parent, kind, std::move(title), index);
}

const Object* Document::timeline() const {
    for (const Object* k : children(kRootId))
        if (k->kind == ObjectKind::Timeline) return k;
    return nullptr;
}

Result<ObjectId> Document::ensureTimeline() {
    if (const Object* t = timeline()) return t->id;
    return insert(mut(kRootId), ObjectKind::Timeline, std::string(kindDisplayName(ObjectKind::Timeline)), std::nullopt);
}

std::optional<ObjectId> Document::retireRootTask() {
    auto timeline = ensureTimeline();
    if (!timeline) return std::nullopt;
    const Object& r = objects_.at(kRootId);
    bool content = !r.body.empty() || !r.refs.empty() || r.schedule.has_value();
    for (const Object* k : children(kRootId)) content = content || k->kind != ObjectKind::Timeline;
    if (!content) return std::nullopt;
    const std::optional<Schedule> schedule = r.schedule;
    // The root's content moves into a new task under it (links follow), which then goes onto the timeline.
    auto task = wrapInTask(kRootId, "Korzeń");
    if (!task) return std::nullopt;
    const ObjectId id = task.value();
    if (!move(id, timeline.value(), 0)) return std::nullopt;
    Object* root = mut(kRootId);
    root->schedule.reset();
    root->done = false;
    root->doneMs = 0;
    Object* t = mut(id);
    t->schedule = schedule;
    t->anchorMs = clock_();  // from the day this version took over
    touch(*root);
    touch(*t);
    emit(Change::Type::Updated, kRootId);
    emit(Change::Type::Updated, id);
    return id;
}

Result<ObjectId> Document::insert(Object* parent, ObjectKind kind, std::string title, std::optional<std::size_t> index) {
    const ObjectId parentId = parent->id;
    Object o;
    o.id = generateId();
    o.kind = kind;
    o.parent = parentId;
    o.title = std::move(title);
    o.createdMs = clock_();
    o.updatedMs = o.createdMs;
    o.rev = 1;
    o.updatedBy = deviceId_;
    applyContainerRules(o, *parent);

    const std::size_t at = std::min(index.value_or(parent->children.size()), parent->children.size());
    parent->children.insert(parent->children.begin() + static_cast<std::ptrdiff_t>(at), o.id);
    touch(*parent);

    ObjectId id = o.id;
    objects_.emplace(id, std::move(o));
    emit(Change::Type::Created, id);
    return id;
}

Status Document::move(const ObjectId& id, const ObjectId& newParentId, std::size_t index) {
    if (id == kRootId) return makeError(ErrorCode::RootImmutable, "root cannot be moved");
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (!isCreatable(o->kind) && o->parent != newParentId)
        return makeError(ErrorCode::InvalidArgument, std::string(kindDisplayName(o->kind)) + " zostaje na miejscu");
    Object* np = mut(newParentId);
    if (!np) return notFound(newParentId);
    if (!canContain(np->kind, o->kind)) return nestingError(np->kind, o->kind);
    if (isInSubtree(newParentId, id)) return makeError(ErrorCode::CycleDetected, "cannot move into own subtree");

    if (o->parent == newParentId) return reorder(id, index);

    bool leavesCalendar = false;
    if (Object* old = mut(o->parent)) {
        leavesCalendar = old->kind == ObjectKind::Calendar && np->kind != ObjectKind::Calendar;
        std::erase(old->children, id);
        if (old->kind == ObjectKind::MindMap) {
            std::erase_if(old->connections, [&](const Connection& c) { return c.from == id || c.to == id; });
        }
        touch(*old);
    }
    const std::size_t at = std::min(index, np->children.size());
    np->children.insert(np->children.begin() + static_cast<std::ptrdiff_t>(at), id);
    o->parent = newParentId;
    o->position.reset();  // positions are relative to the old parent's canvas
    if (leavesCalendar) o->schedule.reset();  // its date belonged to the calendar
    applyContainerRules(*o, *np);
    touch(*np);
    touch(*o);
    emit(Change::Type::Moved, id);
    return Ok{};
}

Status Document::moveAs(const ObjectId& id, const ObjectId& newParentId, std::size_t index, ObjectKind kind) {
    if (id == kRootId) return makeError(ErrorCode::RootImmutable, "root cannot be moved");
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (o->kind == kind) return move(id, newParentId, index);
    if (!canChangeKind(o->kind, kind))
        return makeError(ErrorCode::InvalidArgument, std::string(kindDisplayName(o->kind)) + " nie może stać się: " +
                                                         std::string(kindDisplayName(kind)));
    const Object* np = find(newParentId);
    if (!np) return notFound(newParentId);
    if (!canContain(np->kind, kind)) return nestingError(np->kind, kind);
    if (newParentId == id || isInSubtree(newParentId, id))
        return makeError(ErrorCode::CycleDetected, "cannot move into own subtree");
    for (const Object* k : children(id)) {
        if (!canContain(kind, k->kind)) return nestingError(kind, k->kind);
    }
    // Change the kind first (every check passed), then move with the new rules.
    o->kind = kind;
    if (!supportsPosition(kind)) o->position.reset();
    if (!supportsConnections(kind)) o->connections.clear();
    touch(*o);
    if (o->parent == newParentId) {
        emit(Change::Type::Updated, id);
        return reorder(id, index);
    }
    return move(id, newParentId, index);
}

Result<ObjectId> Document::wrapInTask(const ObjectId& id, std::string title) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s.error();
    if (o->kind != ObjectKind::Task) return makeError(ErrorCode::InvalidArgument, "only tasks get a super-task");
    if (id == kRootId) {
        // The root stays the root: its content moves into a new task under it.
        auto created = create(kRootId, ObjectKind::Task, o->title, 0);
        if (!created) return created.error();
        const ObjectId inner = created.value();
        const std::vector<ObjectId> kids = mut(kRootId)->children;
        std::size_t at = 0;
        for (const ObjectId& k : kids) {
            if (k == inner || !find(k)) continue;
            if (auto s = move(k, inner, at); s) ++at;
        }
        Object* r = mut(kRootId);
        Object* n = mut(inner);
        n->body = std::move(r->body);
        n->refs = std::move(r->refs);
        n->descPosition = r->descPosition;
        r->body.clear();
        r->refs.clear();
        r->descPosition.reset();
        r->title = std::move(title);
        touch(*r);
        touch(*n);
        // Links meant the content, which now lives in `inner`.
        for (auto& [oid, other] : objects_) {
            if (other.deleted || oid == inner) continue;
            bool changed = false;
            for (ObjectId& ref : other.refs) {
                if (ref == kRootId) {
                    ref = inner;
                    changed = true;
                }
            }
            if (std::string b = retarget(other.body, kRootId, inner); b != other.body) {
                other.body = std::move(b);
                changed = true;
            }
            if (changed) {
                touch(other);
                emit(Change::Type::Updated, oid);
            }
        }
        emit(Change::Type::Updated, kRootId);
        emit(Change::Type::Updated, inner);
        return inner;
    }
    Object* parent = mut(o->parent);
    if (!parent) return notFound(o->parent);
    if (!canContain(parent->kind, ObjectKind::Task)) return nestingError(parent->kind, ObjectKind::Task);
    const auto it = std::find(parent->children.begin(), parent->children.end(), id);
    const std::size_t index = static_cast<std::size_t>(it - parent->children.begin());
    const std::optional<Schedule> schedule = o->schedule;
    const std::optional<Position> position = o->position;
    const TimeMs anchor = o->anchorMs;
    auto created = create(o->parent, ObjectKind::Task, std::move(title), index);
    if (!created) return created.error();
    const ObjectId wrapper = created.value();
    Object* w = mut(wrapper);
    if (schedule && parent->kind == ObjectKind::Calendar) w->schedule = schedule;
    w->position = position;
    w->anchorMs = anchor;  // on the timeline: where the wrapped one stood
    if (auto s = move(id, wrapper, 0); !s) return s.error();
    mut(id)->position.reset();  // placed anew on the super-task's canvas
    return id;
}

Status Document::reorder(const ObjectId& id, std::size_t newIndex) {
    if (id == kRootId) return makeError(ErrorCode::RootImmutable, "root cannot be reordered");
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    Object* parent = mut(o->parent);
    if (!parent) return notFound(o->parent);

    auto& kids = parent->children;
    auto it = std::find(kids.begin(), kids.end(), id);
    if (it == kids.end()) return makeError(ErrorCode::InvalidArgument, "child missing from parent");
    const std::size_t from = static_cast<std::size_t>(it - kids.begin());
    const std::size_t to = std::min(newIndex, kids.size() - 1);
    if (from == to) return Ok{};
    kids.erase(it);
    kids.insert(kids.begin() + static_cast<std::ptrdiff_t>(to), id);
    touch(*parent);
    emit(Change::Type::Moved, id);
    return Ok{};
}

Status Document::remove(const ObjectId& id) {
    if (id == kRootId) return makeError(ErrorCode::RootImmutable, "root cannot be deleted");
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;

    if (Object* parent = mut(o->parent)) {
        std::erase(parent->children, id);
        if (parent->kind == ObjectKind::MindMap) {
            std::erase_if(parent->connections, [&](const Connection& c) { return c.from == id || c.to == id; });
        }
        touch(*parent);
    }
    // Tombstone the whole subtree (children lists are kept so the structure
    // could be restored / merged later).
    std::vector<ObjectId> stack{id};
    while (!stack.empty()) {
        ObjectId cur = std::move(stack.back());
        stack.pop_back();
        Object* c = mut(cur);
        if (!c) continue;
        c->deleted = true;
        touch(*c);
        for (const ObjectId& k : c->children) stack.push_back(k);
    }
    emit(Change::Type::Deleted, id);
    return Ok{};
}

Status Document::setTitle(const ObjectId& id, std::string title) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (o->title == title) return Ok{};
    o->title = std::move(title);
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setBody(const ObjectId& id, std::string body) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (o->body == body) return Ok{};
    o->body = std::move(body);
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setDone(const ObjectId& id, bool done) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (!supportsDone(o->kind)) return makeError(ErrorCode::InvalidField, "this element is not ticked off");
    if (o->done == done) return Ok{};
    o->done = done;
    o->doneMs = done ? clock_() : 0;
    // On a list a task just ticked off goes right under the undone ones
    // (and one unticked back to the end of them).
    if (Object* parent = mut(o->parent); parent && parent->kind == ObjectKind::TaskList) {
        auto& kids = parent->children;
        std::erase(kids, id);
        std::size_t at = 0;  // right after the last undone sibling
        for (std::size_t i = 0; i < kids.size(); ++i)
            if (const Object* t = find(kids[i]); t && !t->done) at = i + 1;
        kids.insert(kids.begin() + static_cast<std::ptrdiff_t>(at), id);
        touch(*parent);
        emit(Change::Type::Updated, parent->id);
    }
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setSchedule(const ObjectId& id, std::optional<Schedule> schedule) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (!supportsSchedule(o->kind)) return makeError(ErrorCode::InvalidField, "schedule applies to tasks only");
    if (schedule && schedule->endMs < schedule->startMs)
        return makeError(ErrorCode::InvalidArgument, "schedule ends before it starts");
    const Object* parent = find(o->parent);
    if (parent && parent->kind == ObjectKind::Calendar && !schedule)
        return makeError(ErrorCode::InvalidField, "tasks in a calendar must have a date");
    if (parent && parent->kind == ObjectKind::TaskList && schedule)
        return makeError(ErrorCode::InvalidField, "tasks on a list are undated");
    if (parent && parent->kind == ObjectKind::Timetable) {
        if (!schedule) return makeError(ErrorCode::InvalidField, "a timetable's entries have a time");
        const TimeMs cycle = static_cast<TimeMs>(parent->cycleDays > 0 ? parent->cycleDays : 7) * kDayMs;
        if (schedule->startMs < 0 || schedule->startMs >= cycle)
            return makeError(ErrorCode::InvalidArgument, "outside the timetable's cycle");
    }
    o->schedule = schedule;
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setPosition(const ObjectId& id, Position position) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (!supportsPosition(o->kind)) return makeError(ErrorCode::InvalidField, "position applies to canvas widgets only");
    o->position = position;
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setDescPosition(const ObjectId& id, Position position) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (!hasCanvas(o->kind)) return makeError(ErrorCode::InvalidField, "only canvases have a description card");
    if (o->descPosition == position) return Ok{};
    o->descPosition = position;
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setRowLimit(const ObjectId& id, int rows) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (o->kind != ObjectKind::TaskList && o->kind != ObjectKind::Agenda)
        return makeError(ErrorCode::InvalidField, "row limit applies to lists");
    rows = std::clamp(rows, 0, 50);
    if (o->rowLimit == rows) return Ok{};
    o->rowLimit = rows;
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setSize(const ObjectId& id, std::optional<Size> size) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (o->kind != ObjectKind::Note) return makeError(ErrorCode::InvalidField, "size applies to notes");
    if (size && (!(size->w > 0.f) || !(size->h > 0.f))) return makeError(ErrorCode::InvalidArgument, "size must be positive");
    if (o->size == size) return Ok{};
    o->size = size;
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setSelection(const ObjectId& id, std::vector<ObjectId> selection) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (!supportsSelection(o->kind)) return makeError(ErrorCode::InvalidField, "selection applies to agendas and calendars");
    std::vector<ObjectId> unique;
    for (ObjectId& s : selection)
        if (s != id && std::find(unique.begin(), unique.end(), s) == unique.end()) unique.push_back(std::move(s));
    if (o->selection == unique) return Ok{};
    o->selection = std::move(unique);
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setFadeHours(const ObjectId& id, int hours) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (o->kind != ObjectKind::Timeline) return makeError(ErrorCode::InvalidField, "fade applies to the timeline");
    hours = std::clamp(hours, 0, 24);
    if (hours == 24) hours = 0;  // the default
    if (o->fadeHours == hours) return Ok{};
    o->fadeHours = hours;
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setDayStartHour(const ObjectId& id, int hour) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (o->kind != ObjectKind::Timeline) return makeError(ErrorCode::InvalidField, "day start applies to the timeline");
    hour = ((hour % 24) + 24) % 24;
    if (o->dayStartHour == hour) return Ok{};
    o->dayStartHour = hour;
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setCycleDays(const ObjectId& id, int days) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (o->kind != ObjectKind::Timetable) return makeError(ErrorCode::InvalidField, "the cycle applies to timetables");
    days = std::clamp(days, 1, 366);
    if (days == 7) days = 0;  // the default
    if (o->cycleDays == days) return Ok{};
    o->cycleDays = days;
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setPauses(const ObjectId& id, std::vector<std::pair<TimeMs, TimeMs>> pauses) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (o->kind != ObjectKind::Timetable) return makeError(ErrorCode::InvalidField, "only a timetable is called off");
    std::erase_if(pauses, [](const auto& p) { return p.second <= p.first; });
    std::sort(pauses.begin(), pauses.end());
    std::vector<std::pair<TimeMs, TimeMs>> merged;
    for (const auto& p : pauses) {
        if (!merged.empty() && p.first <= merged.back().second) merged.back().second = std::max(merged.back().second, p.second);
        else merged.push_back(p);
    }
    if (o->pauses == merged) return Ok{};
    o->pauses = std::move(merged);
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setOccurrenceDone(const ObjectId& id, TimeMs start, bool done) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    const Object* parent = find(o->parent);
    if (o->kind != ObjectKind::Task || !parent || parent->kind != ObjectKind::Timetable)
        return makeError(ErrorCode::InvalidField, "occurrences belong to a timetable's tasks");
    auto& list = o->doneOccurrences;
    const bool has = std::find(list.begin(), list.end(), start) != list.end();
    if (has == done) return Ok{};
    if (done) list.push_back(start);
    else std::erase(list, start);
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setAnchor(const ObjectId& id, TimeMs anchor) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (!supportsAnchor(o->kind)) return makeError(ErrorCode::InvalidField, "this element has no start on the timeline");
    anchor = std::max<TimeMs>(0, anchor);
    if (o->anchorMs == anchor) return Ok{};
    o->anchorMs = anchor;
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::setWeeks(const ObjectId& id, int weeks) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (o->kind != ObjectKind::Calendar) return makeError(ErrorCode::InvalidField, "weeks apply to calendars");
    weeks = std::clamp(weeks, 0, 12);
    if (o->weeks == weeks) return Ok{};
    o->weeks = weeks;
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::addReference(const ObjectId& id, const ObjectId& target) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    const Object* t = find(target);
    if (!t) return notFound(target);
    if (id == target) return makeError(ErrorCode::InvalidArgument, "object cannot reference itself");
    if (!canReference(o->kind, t->kind)) return makeError(ErrorCode::NestingViolation, "reference not allowed");
    if (std::find(o->refs.begin(), o->refs.end(), target) != o->refs.end()) return Ok{};
    o->refs.push_back(target);
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::removeReference(const ObjectId& id, const ObjectId& target) {
    Object* o = nullptr;
    if (auto s = checkLive(id, &o); !s) return s;
    if (std::erase(o->refs, target) == 0) return Ok{};
    touch(*o);
    emit(Change::Type::Updated, id);
    return Ok{};
}

Status Document::removeLink(const ObjectId& source, const ObjectId& target) {
    Object* o = nullptr;
    if (auto s = checkLive(source, &o); !s) return s;
    const bool hadRef = std::erase(o->refs, target) > 0;
    // The link showed the target's title, so that is the text left behind.
    std::string title;
    if (const Object* t = find(target)) title = t->title.empty() ? std::string(kindDisplayName(t->kind)) : t->title;
    std::string body = unlink(o->body, target, title);
    const bool hadBodyLink = body != o->body;
    if (!hadRef && !hadBodyLink) return Ok{};
    o->body = std::move(body);
    touch(*o);
    emit(Change::Type::Updated, source);
    return Ok{};
}

Status Document::connect(const ObjectId& mapId, const ObjectId& from, const ObjectId& to) {
    Object* map = nullptr;
    if (auto s = checkLive(mapId, &map); !s) return s;
    if (!supportsConnections(map->kind)) return makeError(ErrorCode::InvalidField, "connections need a mind map");
    const Object* a = find(from);
    const Object* b = find(to);
    if (!a || !b || a->parent != mapId || b->parent != mapId || from == to)
        return makeError(ErrorCode::InvalidArgument, "both ends must be distinct nodes of this map");
    Connection c{from, to};
    if (std::find(map->connections.begin(), map->connections.end(), c) != map->connections.end()) return Ok{};
    map->connections.push_back(std::move(c));
    touch(*map);
    emit(Change::Type::Updated, mapId);
    return Ok{};
}

Status Document::disconnect(const ObjectId& mapId, const ObjectId& from, const ObjectId& to) {
    Object* map = nullptr;
    if (auto s = checkLive(mapId, &map); !s) return s;
    if (std::erase(map->connections, Connection{from, to}) == 0) return Ok{};
    touch(*map);
    emit(Change::Type::Updated, mapId);
    return Ok{};
}

// ---- observation ---------------------------------------------------------------

int Document::addListener(ChangeListener listener) {
    const int token = nextListener_++;
    listeners_.emplace_back(token, std::move(listener));
    return token;
}

void Document::removeListener(int token) {
    std::erase_if(listeners_, [&](const auto& p) { return p.first == token; });
}

// ---- persistence -----------------------------------------------------------------

Document Document::fromObjects(std::vector<Object> objects, std::string deviceId, Clock clock,
                               std::vector<std::string>* repairs) {
    Document doc(std::move(deviceId), std::move(clock));
    auto report = [&](std::string msg) {
        if (repairs) repairs->push_back(std::move(msg));
    };

    doc.objects_.clear();
    for (Object& o : objects) {
        if (!isValidId(o.id)) {
            report("dropped object with invalid id '" + o.id + "'");
            continue;
        }
        ObjectId id = o.id;
        doc.objects_.insert_or_assign(std::move(id), std::move(o));
    }

    // 1. The root must exist, be live and be a Task.
    auto rootIt = doc.objects_.find(kRootId);
    if (rootIt == doc.objects_.end()) {
        report("root missing - recreated");
        doc.objects_.emplace(kRootId, makeRoot(doc.clock_(), doc.deviceId_));
    } else {
        Object& r = rootIt->second;
        if (r.kind != kRootKind || r.deleted || !r.parent.empty()) report("root normalised");
        r.kind = kRootKind;
        r.deleted = false;
        r.parent.clear();
    }

    // 1b. 0.5 kept events and things placed on a day in days of the week
    //     calendar. Days are gone: what they held goes to the timeline (from
    //     the day it was on), anything else to the root.
    for (const ObjectId& dayId : [&] {
             std::vector<ObjectId> days;
             for (const auto& [id, o] : doc.objects_)
                 if (!o.deleted && o.kind == ObjectKind::Day) days.push_back(id);
             std::sort(days.begin(), days.end());
             return days;
         }()) {
        Object& day = doc.objects_.at(dayId);
        const TimeMs dayStart = day.schedule ? day.schedule->startMs : 0;
        Object* timeline = doc.mut(day.parent);
        if (timeline && timeline->kind != ObjectKind::Timeline) timeline = nullptr;
        for (const ObjectId& c : day.children) {
            auto it = doc.objects_.find(c);
            if (it == doc.objects_.end() || it->second.deleted || it->second.parent != dayId) continue;
            Object& child = it->second;
            Object& to = timeline && canContain(ObjectKind::Timeline, child.kind) ? *timeline : doc.objects_.at(kRootId);
            if (!canContain(to.kind, child.kind)) continue;  // tombstoned as unreachable below
            child.parent = to.id;
            child.position.reset();
            if (to.kind == ObjectKind::Timeline && supportsAnchor(child.kind) && !child.anchorMs)
                child.anchorMs = dayStart;
            to.children.push_back(c);
        }
        day.children.clear();
        day.deleted = true;
        report("moved the content of day " + dayId + " to the timeline");
    }

    // 2. Each children list keeps only live, rule-abiding, back-pointing, unique entries.
    for (auto& [id, o] : doc.objects_) {
        if (o.deleted) continue;
        std::unordered_set<ObjectId> seen;
        std::vector<ObjectId> kept;
        for (const ObjectId& c : o.children) {
            auto it = doc.objects_.find(c);
            if (it == doc.objects_.end()) continue;
            const Object& child = it->second;
            if (child.deleted || child.parent != id || !canContain(o.kind, child.kind) || !seen.insert(c).second)
                continue;
            kept.push_back(c);
        }
        if (kept.size() != o.children.size()) {
            // Tombstoned children are expected to be filtered; only report real problems.
            o.children = std::move(kept);
        }
        if (!supportsSchedule(o.kind)) o.schedule.reset();
        if (!supportsPosition(o.kind)) o.position.reset();
        if (!hasCanvas(o.kind)) o.descPosition.reset();
        if (o.kind != ObjectKind::TaskList && o.kind != ObjectKind::Agenda) o.rowLimit = 0;
        if (o.kind != ObjectKind::Note) o.size.reset();
        if (o.kind != ObjectKind::Calendar) o.weeks = 0;
        if (!supportsSelection(o.kind)) o.selection.clear();
        if (o.kind != ObjectKind::Timeline) {
            o.fadeHours = 0;
            o.dayStartHour = kDefaultDayStartHour;
        }
        if (!supportsAnchor(o.kind)) o.anchorMs = 0;
        if (o.kind != ObjectKind::Timetable) {
            o.cycleDays = 0;
            o.pauses.clear();
        }
        if (o.kind != ObjectKind::Task) o.doneOccurrences.clear();
        if (!supportsDone(o.kind)) o.done = false;
        if (!o.done) o.doneMs = 0;
        if (!supportsConnections(o.kind)) o.connections.clear();
    }

    // 3. Live objects missing from their parent's list get appended there if allowed.
    std::vector<ObjectId> ids;
    ids.reserve(doc.objects_.size());
    for (auto& [id, o] : doc.objects_) ids.push_back(id);
    std::sort(ids.begin(), ids.end());  // deterministic repair order
    for (const ObjectId& id : ids) {
        Object& o = doc.objects_.at(id);
        if (o.deleted || id == kRootId) continue;
        Object* parent = doc.mut(o.parent);
        if (parent && canContain(parent->kind, o.kind) &&
            std::find(parent->children.begin(), parent->children.end(), id) == parent->children.end()) {
            parent->children.push_back(id);
            report("re-attached " + id + " to its parent");
        }
    }

    // 4. Everything not reachable from the root (cycles, orphans) is rescued
    //    into the root when allowed, otherwise tombstoned.
    std::unordered_set<ObjectId> reached;
    std::deque<ObjectId> queue{kRootId};
    while (!queue.empty()) {
        ObjectId cur = queue.front();
        queue.pop_front();
        if (!reached.insert(cur).second) continue;
        for (const ObjectId& c : doc.objects_.at(cur).children) queue.push_back(c);
    }
    for (const ObjectId& id : ids) {
        Object& o = doc.objects_.at(id);
        if (o.deleted || reached.count(id)) continue;
        if (canContain(kRootKind, o.kind)) {
            if (Object* old = doc.mut(o.parent)) std::erase(old->children, id);
            o.parent = kRootId;
            doc.objects_.at(kRootId).children.push_back(id);
            report("rescued orphan " + id + " into root");
            // Its own subtree becomes reachable through it.
            std::deque<ObjectId> q{id};
            while (!q.empty()) {
                ObjectId cur = q.front();
                q.pop_front();
                if (!reached.insert(cur).second) continue;
                for (const ObjectId& c : doc.objects_.at(cur).children) q.push_back(c);
            }
        } else {
            o.deleted = true;
            report("tombstoned unreachable " + id);
        }
    }

    // 5. Calendar / list date rules and map connections.
    for (auto& [id, o] : doc.objects_) {
        if (o.deleted) continue;
        if (const Object* p = doc.find(o.parent)) {
            Object parentCopy = *p;
            doc.applyContainerRules(o, parentCopy);
        }
        if (o.kind == ObjectKind::MindMap) {
            std::erase_if(o.connections, [&](const Connection& c) {
                const Object* a = doc.find(c.from);
                const Object* b = doc.find(c.to);
                return !a || !b || a->parent != id || b->parent != id;
            });
        }
    }
    return doc;
}

std::vector<std::string> Document::validate() const {
    std::vector<std::string> problems;
    const Object* r = find(kRootId);
    if (!r || r->kind != kRootKind) problems.push_back("root missing or not a task");

    std::unordered_set<ObjectId> reached;
    std::deque<ObjectId> queue{kRootId};
    while (!queue.empty()) {
        ObjectId cur = queue.front();
        queue.pop_front();
        if (!reached.insert(cur).second) {
            problems.push_back("object reachable twice: " + cur);
            continue;
        }
        const Object* o = find(cur);
        if (!o) continue;
        for (const ObjectId& c : o->children) {
            const Object* child = find(c);
            if (!child) {
                problems.push_back("dangling child " + c + " in " + cur);
                continue;
            }
            if (child->parent != cur) problems.push_back("parent mismatch for " + c);
            if (!canContain(o->kind, child->kind)) problems.push_back("nesting violation at " + c);
            queue.push_back(c);
        }
        if (o->schedule && !supportsSchedule(o->kind)) problems.push_back("schedule on non-task " + cur);
        if (const Object* p = find(o->parent); p && p->kind == ObjectKind::Calendar && !o->schedule)
            problems.push_back("undated task in calendar " + cur);
    }
    for (const auto& [id, o] : objects_) {
        if (!o.deleted && !reached.count(id)) problems.push_back("unreachable live object " + id);
    }
    return problems;
}

}  // namespace drugie::core
