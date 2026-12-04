#pragma once

#include <optional>
#include <string>

namespace drugie::platform {

// Files in the app's private data directory (SDL_GetPrefPath), e.g.
// /data/data/<package>/files on Android, %APPDATA%\drugie\drugie on Windows.
class SdlStorage {
public:
    explicit SdlStorage(std::string directory = {});  // empty = SDL pref path

    const std::string& directory() const { return dir_; }
    std::optional<std::string> read(const std::string& name) const;
    // Writes to "<name>.tmp" and renames it over the target, so a crash while
    // saving never leaves a half-written file behind.
    bool writeAtomic(const std::string& name, const std::string& data) const;

    // Stable random id of this installation (for sync metadata).
    std::string deviceId() const;

private:
    std::string dir_;
};

}  // namespace drugie::platform
