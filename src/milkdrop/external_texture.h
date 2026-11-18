#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace milkdrop_shader {
inline constexpr unsigned kExternalTextureSlots = 12;
struct ExternalTexture {
    std::string sampler;
    std::string name;
    bool point = false;
    bool clamp = false;
    bool volume = false;
    bool operator==(const ExternalTexture&) const = default;
};
inline std::string lowerTextureName(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
inline ExternalTexture externalTexture(std::string sampler) {
    ExternalTexture t;
    t.sampler = std::move(sampler);
    t.name = t.sampler.substr(8); // caller validates sampler_ prefix
    if (t.name.starts_with("fw_") || t.name.starts_with("fc_") ||
        t.name.starts_with("pw_") || t.name.starts_with("pc_")) {
        t.point = t.name[0] == 'p'; t.clamp = t.name[1] == 'c';
        t.name.erase(0, 3);
    }
    return t;
}
inline bool randomTextureName(const std::string& name) {
    return name.size() >= 6 && name.starts_with("rand") &&
        (name[4] == '0' || (name[4] == '1' && name[5] <= '5')) &&
        name[5] >= '0' && name[5] <= '9' && (name.size() == 6 || name[6] == '_');
}
inline std::string textureSizeName(const ExternalTexture& t) {
    return "texsize_" + (randomTextureName(t.name) ? t.name.substr(0,6) : t.name);
}
// Windows-style case-insensitive lookup; extension ordering follows Geiss.
inline constexpr std::array<const char*,6> textureExtensions{".jpg", ".dds", ".png", ".tga", ".bmp", ".dib"};
inline std::vector<std::filesystem::path> textureFiles(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> files;
    if (directory.empty()) return files;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fileError;
        if (!it->is_regular_file(fileError)) continue;
        const auto ext = lowerTextureName(it->path().extension().string());
        if (std::find(textureExtensions.begin(), textureExtensions.end(), ext) != textureExtensions.end())
            files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    return files;
}
inline std::vector<std::filesystem::path> namedTextureCandidates(
    const std::string& name, const std::vector<std::filesystem::path>& global,
    const std::vector<std::filesystem::path>& local) {
    std::vector<std::filesystem::path> result;
    for (const auto* files : {&global, &local})
        for (const auto* ext : textureExtensions)
            for (const auto& p : *files)
                if (lowerTextureName(p.stem().string()) == lowerTextureName(name) &&
                    lowerTextureName(p.extension().string()) == ext)
                    result.push_back(p);
    return result;
}
inline std::vector<std::filesystem::path> randomTextureCandidates(
    const std::string& name, const std::vector<std::filesystem::path>& global) {
    std::vector<std::filesystem::path> result;
    const auto prefix = name.size() > 7 ? lowerTextureName(name.substr(7)) : std::string{};
    for (const auto& p : global)
        if (lowerTextureName(p.stem().string()).starts_with(prefix)) result.push_back(p);
    return result;
}
} // namespace milkdrop_shader
