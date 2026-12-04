#pragma once
// JSON file format, shared by mobile and desktop.
//
// {
//   "format": "drugie", "schemaVersion": 1,
//   "deviceId": "...", "savedAtMs": 1764876000000,
//   "objects": [ { "id": "...", "kind": "task", "parent": "...", "children": [...], ... }, ... ]
// }
//
// Objects are stored flat (not as a nested tree) and include tombstones, so a
// future sync layer can exchange and merge individual objects (per-object
// last-writer-wins on updatedMs/rev) instead of whole documents.

#include <string>
#include <string_view>
#include <vector>

#include "drugie/core/Document.hpp"
#include "drugie/core/Json.hpp"

namespace drugie::core {

inline constexpr int kSchemaVersion = 1;

json::Value objectToJson(const Object& o);
Result<Object> objectFromJson(const json::Value& v);

std::string serializeDocument(const Document& doc, bool pretty = true);
Result<Document> deserializeDocument(std::string_view text, std::string deviceId, Document::Clock clock = {},
                                     std::vector<std::string>* repairs = nullptr);

}  // namespace drugie::core
