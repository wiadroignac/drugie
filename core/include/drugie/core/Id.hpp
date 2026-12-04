#pragma once

#include <string>

namespace drugie::core {

// Globally unique object identifier (32 lowercase hex chars, 128 random bits).
// Random ids let mobile and desktop create objects offline without collisions.
using ObjectId = std::string;

// The root ("zadanie ogólne") has a fixed id so every device agrees on it.
inline const ObjectId kRootId = "root";

ObjectId generateId();
bool isValidId(const ObjectId& id);

}  // namespace drugie::core
