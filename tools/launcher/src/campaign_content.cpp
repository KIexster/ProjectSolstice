#include "campaign_content.h"

#include <Windows.h>

namespace solstice::launcher::campaigns {

std::size_t import_missing(const std::filesystem::path& root, const std::filesystem::path& source) {
    std::size_t copied = 0;
    // Resolved once, so every file goes to the same folder even when the first one creates it.
    const auto folder = scripts(root).lexically_relative(root);
    for (const auto& file : files) {
        const auto from = source / file.path;
        if (inspect(from, file.digest) != Status::verified) {
            continue;
        }
        const auto relative = folder / file.path;
        auto directory = root;
        bool safe = true;
        for (const auto& segment : relative.parent_path()) {
            directory /= segment;
            std::error_code ec;
            std::filesystem::create_directory(directory, ec);
            const auto flags = GetFileAttributesW(directory.c_str());
            if (ec || flags == INVALID_FILE_ATTRIBUTES || (flags & FILE_ATTRIBUTE_REPARSE_POINT)) {
                safe = false;
                break;
            }
        }
        if (!safe) {
            continue;
        }
        const auto target = root / relative;
        const auto staging = target.wstring() + L".solstice-part";
        if (CopyFileW(from.c_str(), staging.c_str(), TRUE)) {
            if (inspect(staging, file.digest) == Status::verified && MoveFileW(staging.c_str(), target.c_str())) {
                ++copied;
            } else {
                DeleteFileW(staging.c_str());
            }
        }
    }
    return copied;
}

} // namespace solstice::launcher::campaigns
