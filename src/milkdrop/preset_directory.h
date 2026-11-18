#pragma once

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace milkdropvk {

// The directory playlist is deliberately independent of PresetPlayer's
// previously-loaded history. Only immediate .milk files are navigable.
class PresetDirectory {
public:
    using Path = std::filesystem::path;

    bool open(const Path& directory, std::error_code* failure = nullptr) {
        std::error_code ec;
        const Path absolute = normalized(directory);
        if (absolute.empty() || !std::filesystem::is_directory(absolute, ec)) {
            if (failure) *failure = ec ? ec : std::make_error_code(std::errc::not_a_directory);
            return false;
        }
        if (failure) failure->clear();
        directory_ = absolute;
        current_.clear();
        return true;
    }

    // Call only after PluginHost::loadPreset succeeds. Failed loads must not
    // change the selected preset or the directory being browsed.
    void selectLoaded(const Path& preset) {
        const Path absolute = normalized(preset);
        if (!absolute.empty()) {
            directory_ = absolute.parent_path();
            current_ = absolute;
        }
    }

    bool active() const { return !directory_.empty(); }
    const Path& directory() const { return directory_; }
    const Path& current() const { return current_; }

    // Rescan at each keypress so additions and deletions are immediately
    // visible; neither hidden subdirectories nor .milk2 files are included.
    std::vector<Path> files() const {
        std::vector<Path> found;
        if (!active()) return found;

        std::error_code ec;
        std::filesystem::directory_iterator it(
            directory_, std::filesystem::directory_options::skip_permission_denied, ec);
        const std::filesystem::directory_iterator end;
        while (!ec && it != end) {
            std::error_code fileError;
            const auto& entry = *it;
            if (entry.is_regular_file(fileError) && isMilk(entry.path()))
                found.push_back(entry.path().lexically_normal());
            it.increment(ec);
        }
        std::sort(found.begin(), found.end(), lessByName);
        return found;
    }

    // Candidates in desired traversal order, including wraparound. Keep the
    // current preset out of the list: pressing an arrow must not reload it.
    // If the current file disappeared, continue from its sorted insertion point.
    std::vector<Path> candidates(int direction) const {
        std::vector<Path> entries = files();
        if (direction == 0 || entries.empty()) return {};

        const auto found = std::find(entries.begin(), entries.end(), current_);
        const std::size_t count = entries.size();
        std::size_t start = 0;
        if (current_.empty()) {
            start = direction > 0 ? 0 : count - 1;
        } else if (found != entries.end()) {
            const std::size_t index = static_cast<std::size_t>(found - entries.begin());
            start = direction > 0 ? (index + 1) % count : (index + count - 1) % count;
        } else {
            const auto insertion = std::lower_bound(entries.begin(), entries.end(), current_, lessByName);
            const std::size_t index = static_cast<std::size_t>(insertion - entries.begin());
            start = direction > 0 ? index % count : (index + count - 1) % count;
        }

        std::vector<Path> result;
        result.reserve(count);
        for (std::size_t offset = 0; offset < count; ++offset) {
            const std::size_t index = direction > 0
                ? (start + offset) % count
                : (start + count - offset) % count;
            if (entries[index] != current_) result.push_back(entries[index]);
        }
        return result;
    }

private:
    static Path normalized(const Path& path) {
        if (path.empty()) return {};
        std::error_code ec;
        const Path absolute = std::filesystem::absolute(path, ec);
        return ec ? Path{} : absolute.lexically_normal();
    }

    static std::string folded(const Path& path) {
        std::string value = path.filename().string();
        for (char& c : value) {
            const auto byte = static_cast<unsigned char>(c);
            if (byte >= 'A' && byte <= 'Z') c = static_cast<char>(byte + ('a' - 'A'));
        }
        return value;
    }

    static bool lessByName(const Path& a, const Path& b) {
        const std::string af = folded(a), bf = folded(b);
        return af == bf ? a.filename().native() < b.filename().native() : af < bf;
    }

    static bool isMilk(const Path& path) {
        std::string suffix = path.extension().string();
        for (char& c : suffix) {
            const auto byte = static_cast<unsigned char>(c);
            if (byte >= 'A' && byte <= 'Z') c = static_cast<char>(byte + ('a' - 'A'));
        }
        return suffix == ".milk";
    }

    Path directory_;
    Path current_;
};

} // namespace milkdropvk
