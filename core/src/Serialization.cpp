#include "drugie/core/Serialization.hpp"

#include <algorithm>

namespace drugie::core {

namespace {

json::Array idsToJson(const std::vector<ObjectId>& ids) {
    json::Array a;
    a.reserve(ids.size());
    for (const ObjectId& id : ids) a.emplace_back(id);
    return a;
}

std::vector<ObjectId> idsFromJson(const json::Value& v) {
    std::vector<ObjectId> out;
    for (const json::Value& e : v.asArray()) {
        if (e.isString() && isValidId(e.asString())) out.push_back(e.asString());
    }
    return out;
}

}  // namespace

json::Value objectToJson(const Object& o) {
    json::Object j;
    j["id"] = o.id;
    j["kind"] = std::string(kindToString(o.kind));
    j["parent"] = o.parent;
    j["children"] = idsToJson(o.children);
    j["title"] = o.title;
    j["body"] = o.body;
    j["refs"] = idsToJson(o.refs);
    if (o.done) j["done"] = true;
    if (o.doneMs) j["doneMs"] = o.doneMs;
    if (o.anchorMs) j["anchorMs"] = o.anchorMs;
    if (o.schedule) {
        j["schedule"] = json::Object{{"startMs", o.schedule->startMs},
                                     {"endMs", o.schedule->endMs},
                                     {"allDay", o.schedule->allDay}};
    }
    if (o.position) {
        j["position"] = json::Object{{"x", static_cast<double>(o.position->x)},
                                     {"y", static_cast<double>(o.position->y)}};
    }
    if (o.descPosition) {
        j["descPosition"] = json::Object{{"x", static_cast<double>(o.descPosition->x)},
                                         {"y", static_cast<double>(o.descPosition->y)}};
    }
    if (o.size) {
        j["size"] = json::Object{{"w", static_cast<double>(o.size->w)}, {"h", static_cast<double>(o.size->h)}};
    }
    if (o.rowLimit > 0) j["rowLimit"] = static_cast<std::int64_t>(o.rowLimit);
    if (o.weeks > 0) j["weeks"] = static_cast<std::int64_t>(o.weeks);
    if (!o.selection.empty()) j["selection"] = idsToJson(o.selection);
    if (o.fadeHours > 0) j["fadeHours"] = static_cast<std::int64_t>(o.fadeHours);
    if (o.cycleDays > 0) j["cycleDays"] = static_cast<std::int64_t>(o.cycleDays);
    if (!o.pauses.empty()) {
        json::Array a;
        for (const auto& [from, to] : o.pauses) a.emplace_back(json::Array{from, to});
        j["pauses"] = std::move(a);
    }
    if (!o.doneOccurrences.empty()) {
        json::Array a;
        for (TimeMs t : o.doneOccurrences) a.emplace_back(t);
        j["doneOccurrences"] = std::move(a);
    }
    if (o.dayStartHour != kDefaultDayStartHour) j["dayStartHour"] = static_cast<std::int64_t>(o.dayStartHour);
    if (!o.connections.empty()) {
        json::Array conns;
        for (const Connection& c : o.connections) conns.emplace_back(json::Array{c.from, c.to});
        j["connections"] = std::move(conns);
    }
    j["createdMs"] = o.createdMs;
    j["updatedMs"] = o.updatedMs;
    j["rev"] = static_cast<std::int64_t>(o.rev);
    j["updatedBy"] = o.updatedBy;
    if (o.deleted) j["deleted"] = true;
    return j;
}

Result<Object> objectFromJson(const json::Value& v) {
    if (!v.isObject()) return makeError(ErrorCode::ParseError, "object entry is not a JSON object");
    Object o;
    o.id = v["id"].asString();
    if (!isValidId(o.id)) return makeError(ErrorCode::ParseError, "invalid object id '" + o.id + "'");
    auto kind = kindFromString(v["kind"].asString());
    if (!kind) return makeError(ErrorCode::ParseError, "unknown kind '" + v["kind"].asString() + "'");
    o.kind = *kind;
    o.parent = v["parent"].asString();
    o.children = idsFromJson(v["children"]);
    o.title = v["title"].asString();
    o.body = v["body"].asString();
    o.refs = idsFromJson(v["refs"]);
    o.done = v["done"].asBool();
    o.doneMs = std::max<std::int64_t>(0, v["doneMs"].asInt());
    o.anchorMs = std::max<std::int64_t>(0, v["anchorMs"].asInt());
    if (const json::Value& s = v["schedule"]; s.isObject()) {
        o.schedule = Schedule{s["startMs"].asInt(), s["endMs"].asInt(), s["allDay"].asBool()};
    }
    if (const json::Value& p = v["position"]; p.isObject()) {
        o.position = Position{static_cast<float>(p["x"].asDouble()), static_cast<float>(p["y"].asDouble())};
    }
    if (const json::Value& p = v["descPosition"]; p.isObject()) {
        o.descPosition = Position{static_cast<float>(p["x"].asDouble()), static_cast<float>(p["y"].asDouble())};
    }
    if (const json::Value& s = v["size"]; s.isObject()) {
        const auto w = static_cast<float>(s["w"].asDouble()), h = static_cast<float>(s["h"].asDouble());
        if (w > 0.f && h > 0.f) o.size = Size{w, h};
    }
    o.rowLimit = static_cast<int>(std::clamp<std::int64_t>(v["rowLimit"].asInt(), 0, 50));
    o.weeks = static_cast<int>(std::clamp<std::int64_t>(v["weeks"].asInt(), 0, 12));
    o.selection = idsFromJson(v["selection"]);
    o.fadeHours = static_cast<int>(std::clamp<std::int64_t>(v["fadeHours"].asInt(), 0, 23));
    o.cycleDays = static_cast<int>(std::clamp<std::int64_t>(v["cycleDays"].asInt(), 0, 366));
    for (const json::Value& p : v["pauses"].asArray()) {
        const json::Array& pair = p.asArray();
        if (pair.size() == 2 && pair[1].asInt() > pair[0].asInt()) o.pauses.emplace_back(pair[0].asInt(), pair[1].asInt());
    }
    if (v["pauseTo"].asInt() > v["pauseFrom"].asInt())  // 0.9: a single stretch
        o.pauses.emplace_back(v["pauseFrom"].asInt(), v["pauseTo"].asInt());
    for (const json::Value& t : v["doneOccurrences"].asArray()) o.doneOccurrences.push_back(t.asInt());
    o.dayStartHour = static_cast<int>(std::clamp<std::int64_t>(v["dayStartHour"].asInt(kDefaultDayStartHour), 0, 23));
    for (const json::Value& c : v["connections"].asArray()) {
        const json::Array& pair = c.asArray();
        if (pair.size() == 2 && isValidId(pair[0].asString()) && isValidId(pair[1].asString()))
            o.connections.push_back({pair[0].asString(), pair[1].asString()});
    }
    o.createdMs = v["createdMs"].asInt();
    o.updatedMs = v["updatedMs"].asInt();
    o.rev = static_cast<std::uint64_t>(std::max<std::int64_t>(0, v["rev"].asInt()));
    o.updatedBy = v["updatedBy"].asString();
    o.deleted = v["deleted"].asBool();
    return o;
}

std::string serializeDocument(const Document& doc, bool pretty) {
    std::vector<const Object*> sorted;
    sorted.reserve(doc.allObjects().size());
    for (const auto& [id, o] : doc.allObjects()) sorted.push_back(&o);
    std::sort(sorted.begin(), sorted.end(), [](const Object* a, const Object* b) {
        if ((a->id == kRootId) != (b->id == kRootId)) return a->id == kRootId;  // root first
        return a->id < b->id;
    });

    json::Array objects;
    objects.reserve(sorted.size());
    for (const Object* o : sorted) objects.push_back(objectToJson(*o));

    json::Object root{
        {"format", "drugie"},
        {"schemaVersion", kSchemaVersion},
        {"deviceId", doc.deviceId()},
        {"savedAtMs", doc.now()},
        {"objects", std::move(objects)},
    };
    return json::stringify(root, pretty);
}

Result<Document> deserializeDocument(std::string_view text, std::string deviceId, Document::Clock clock,
                                     std::vector<std::string>* repairs) {
    auto parsed = json::parse(text);
    if (!parsed) return parsed.error();
    const json::Value& root = parsed.value();
    if (root["format"].asString() != "drugie") return makeError(ErrorCode::ParseError, "not a drugie file");
    const std::int64_t version = root["schemaVersion"].asInt(-1);
    if (version < 1 || version > kSchemaVersion)
        return makeError(ErrorCode::UnsupportedVersion, "unsupported schema version " + std::to_string(version));

    std::vector<Object> objects;
    for (const json::Value& entry : root["objects"].asArray()) {
        auto o = objectFromJson(entry);
        if (!o) {
            if (repairs) repairs->push_back("skipped entry: " + o.error().message);
            continue;
        }
        objects.push_back(std::move(o).value());
    }
    return Document::fromObjects(std::move(objects), std::move(deviceId), std::move(clock), repairs);
}

}  // namespace drugie::core
