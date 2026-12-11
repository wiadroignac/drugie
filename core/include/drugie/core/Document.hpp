#pragma once

#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "drugie/core/NestingRules.hpp"
#include "drugie/core/Object.hpp"
#include "drugie/core/Result.hpp"

namespace drugie::core {

struct Change {
    enum class Type { Created, Updated, Moved, Deleted };
    Type type;
    ObjectId id;
};
using ChangeListener = std::function<void(const Change&)>;

// Owns every object and is the only place where objects are mutated, so the
// nesting rules hold at all times. Has no dependency on rendering or platform.
class Document {
public:
    using Clock = std::function<TimeMs()>;

    explicit Document(std::string deviceId = "local", Clock clock = {});

    // ---- queries -----------------------------------------------------------
    const std::string& deviceId() const { return deviceId_; }
    const Object& root() const;
    // nullptr if the object does not exist or is deleted.
    const Object* find(const ObjectId& id) const;
    const Object* findIncludingDeleted(const ObjectId& id) const;
    std::vector<const Object*> children(const ObjectId& id) const;
    std::vector<const Object*> liveObjects() const;
    // Ids from root to `id` inclusive (empty if not found).
    std::vector<ObjectId> pathTo(const ObjectId& id) const;
    bool isInSubtree(const ObjectId& id, const ObjectId& ancestor) const;
    // Live objects whose body links to `id` or whose refs contain `id`.
    std::vector<ObjectId> backlinks(const ObjectId& id) const;
    // Live, existing targets of `id`'s refs and body links (deduplicated, in order).
    std::vector<ObjectId> outgoingLinks(const ObjectId& id) const;
    std::size_t liveCount() const;
    // The timeline (a child of the root), nullptr until ensureTimeline.
    const Object* timeline() const;

    // ---- mutations (all validate against NestingRules) ---------------------
    // Not for the timeline: it comes from ensureTimeline.
    Result<ObjectId> create(const ObjectId& parent, ObjectKind kind, std::string title,
                            std::optional<std::size_t> index = std::nullopt);
    // The only timeline, created under the root the first time.
    Result<ObjectId> ensureTimeline();
    // There is no single general task any more: the root only holds the
    // timeline. Until 0.6 it was "zadanie ogólne" with content of its own;
    // that content (title, description, links, children, deadline) becomes an
    // ordinary task on the timeline, without a deadline, starting now (links
    // to the root follow it). Returns that task, or nothing when the root had
    // no content. Safe to call any time.
    std::optional<ObjectId> retireRootTask();
    Status move(const ObjectId& id, const ObjectId& newParent, std::size_t index);
    // Moves and changes the kind in one step (see canChangeKind): a mind map
    // attached to another map becomes a thought, a thought detached onto a
    // canvas becomes a map. Links and children are kept.
    Status moveAs(const ObjectId& id, const ObjectId& newParent, std::size_t index, ObjectKind kind);
    // Puts a new task (the "super-task", titled `title`) in place of task `id`
    // and moves `id` into it, so tasks next to it can be created. For the root
    // the root itself becomes the super-task: its content moves into a new
    // task, and links to the root follow that content. Returns the id of the
    // task now holding `id`'s content (`id` itself, or the new one for root).
    Result<ObjectId> wrapInTask(const ObjectId& id, std::string title);
    Status reorder(const ObjectId& id, std::size_t newIndex);
    Status remove(const ObjectId& id);  // tombstones the whole subtree

    Status setTitle(const ObjectId& id, std::string title);
    Status setBody(const ObjectId& id, std::string body);
    Status setDone(const ObjectId& id, bool done);  // Task, Note; remembers when (doneMs)
    Status setSchedule(const ObjectId& id, std::optional<Schedule> schedule);
    Status setPosition(const ObjectId& id, Position position);
    Status setDescPosition(const ObjectId& id, Position position);
    Status setRowLimit(const ObjectId& id, int rows);   // TaskList, 0 = default
    Status setSize(const ObjectId& id, std::optional<Size> size);  // Note
    Status setWeeks(const ObjectId& id, int weeks);     // Calendar, 0 = default
    Status setSelection(const ObjectId& id, std::vector<ObjectId> selection);  // Agenda, Calendar
    Status setFadeHours(const ObjectId& id, int hours);  // Timeline, 0 = default (24)
    Status setDayStartHour(const ObjectId& id, int hour);  // Timeline, 0-23
    Status setAnchor(const ObjectId& id, TimeMs anchor);  // timeline elements (0: since created); timetable: start day
    Status setCycleDays(const ObjectId& id, int days);    // Timetable, 1-366 (7: default)
    // Timetable: the stretches it is called off, each [from, to) (merged and sorted here).
    Status setPauses(const ObjectId& id, std::vector<std::pair<TimeMs, TimeMs>> pauses);
    // A timetable's task: one occurrence (at its real start) ticked off or not.
    Status setOccurrenceDone(const ObjectId& id, TimeMs start, bool done);
    Status addReference(const ObjectId& id, const ObjectId& target);
    Status removeReference(const ObjectId& id, const ObjectId& target);
    // Removes every link from `source` to `target`: the explicit reference and
    // inline body links (their text stays as plain text).
    Status removeLink(const ObjectId& source, const ObjectId& target);
    Status connect(const ObjectId& mapId, const ObjectId& from, const ObjectId& to);
    Status disconnect(const ObjectId& mapId, const ObjectId& from, const ObjectId& to);

    // ---- observation --------------------------------------------------------
    int addListener(ChangeListener listener);
    void removeListener(int token);

    // ---- persistence / sync support -----------------------------------------
    const std::unordered_map<ObjectId, Object>& allObjects() const { return objects_; }
    // Rebuilds a document from stored objects, repairing anything that breaks
    // the rules (orphans, cycles, forbidden nesting). Repairs are reported in `repairs`.
    static Document fromObjects(std::vector<Object> objects, std::string deviceId, Clock clock,
                                std::vector<std::string>* repairs = nullptr);
    // Empty when the document is consistent; used by tests and after loading.
    std::vector<std::string> validate() const;

    TimeMs now() const { return clock_(); }

private:
    Object* mut(const ObjectId& id);
    Result<ObjectId> insert(Object* parent, ObjectKind kind, std::string title, std::optional<std::size_t> index);
    Status checkLive(const ObjectId& id, Object** out);
    void touch(Object& o);
    void emit(Change::Type type, const ObjectId& id);
    void applyContainerRules(Object& child, const Object& parent);
    TimeMs defaultScheduleStart() const;

    std::string deviceId_;
    Clock clock_;
    std::unordered_map<ObjectId, Object> objects_;
    std::vector<std::pair<int, ChangeListener>> listeners_;
    int nextListener_ = 1;
};

}  // namespace drugie::core
