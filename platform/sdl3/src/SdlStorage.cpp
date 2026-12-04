#include "drugie/platform/SdlStorage.hpp"

#include <SDL3/SDL.h>

#include "drugie/core/Id.hpp"

namespace drugie::platform {

SdlStorage::SdlStorage(std::string directory) : dir_(std::move(directory)) {
    if (dir_.empty()) {
        if (char* pref = SDL_GetPrefPath("drugie", "drugie")) {
            dir_ = pref;
            SDL_free(pref);
        }
    } else {
        SDL_CreateDirectory(dir_.c_str());
        if (dir_.back() != '/' && dir_.back() != '\\') dir_ += '/';
    }
}

std::optional<std::string> SdlStorage::read(const std::string& name) const {
    const std::string path = dir_ + name;
    size_t size = 0;
    void* data = SDL_LoadFile(path.c_str(), &size);
    if (!data) return std::nullopt;
    std::string out(static_cast<const char*>(data), size);
    SDL_free(data);
    return out;
}

bool SdlStorage::writeAtomic(const std::string& name, const std::string& data) const {
    const std::string path = dir_ + name;
    const std::string tmp = path + ".tmp";
    if (!SDL_SaveFile(tmp.c_str(), data.data(), data.size())) {
        SDL_Log("drugie: cannot write %s: %s", tmp.c_str(), SDL_GetError());
        return false;
    }
    if (!SDL_RenamePath(tmp.c_str(), path.c_str())) {
        // Some filesystems refuse to rename over an existing file.
        SDL_RemovePath(path.c_str());
        if (!SDL_RenamePath(tmp.c_str(), path.c_str())) {
            SDL_Log("drugie: cannot replace %s: %s", path.c_str(), SDL_GetError());
            return false;
        }
    }
    return true;
}

std::string SdlStorage::deviceId() const {
    if (auto existing = read("device-id.txt"); existing && core::isValidId(*existing)) return *existing;
    std::string id = core::generateId();
    writeAtomic("device-id.txt", id);
    return id;
}

}  // namespace drugie::platform
