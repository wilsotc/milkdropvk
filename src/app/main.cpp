#include "app/app.h"
#include "app/fps_limit.h"

#include <charconv>
#include <exception>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

int main(int argc, char** argv) {
    try {
        std::cerr << "[main] starting\n";

        std::string presetPath;
        std::string presetDirectoryPath;
        std::string auditAudioPath;
        unsigned meshCols = 64, meshRows = 48;
        unsigned auditFrames = 0;
        std::optional<unsigned> fpsLimitOverride;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                std::cout << "Usage: milkdropvk [--preset path/to/file.milk | --preset-dir folder] [--mesh 64x48] [--fps 60]\n"
                          << "  --fps N   Frame-rate cap (0 = uncapped, 1..360 = FPS; default: 60).\n"
                          << "            Overrides MILKDROPVK_MAX_FPS when both are supplied.\n"
                          << "  --audit-frames N   Render N fixed-step frames with default silence, log pipelines, exit.\n"
                          << "  --audit-audio WAV  Replay a stereo PCM16 WAV during --audit-frames.\n"
                          << "  --preset-dir DIR   Start with the first .milk file in DIR.\n"
                          << "Left / PageUp = previous preset; Right / PageDown = next.\n"
                          << "Presets are ordered alphabetically within the selected directory, with wraparound.\n"
                          << "Drop a .milk file to change directories; R reloads the current preset.\n";
                return 0;
            }
            if (arg == "--fps" || arg.rfind("--fps=", 0) == 0) {
                std::string_view spec;
                if (arg == "--fps") {
                    if (++i >= argc) {
                        std::cerr << "--fps requires an integer in the range 0..360\n";
                        return 2;
                    }
                    spec = argv[i];
                } else {
                    spec = std::string_view(arg).substr(6);
                }

                unsigned fps = 0;
                if (!milkdropvk::parseFpsLimit(spec, fps)) {
                    std::cerr << "Invalid --fps value: " << spec
                              << " (expected 0..360; 0 is uncapped)\n";
                    return 2;
                }
                fpsLimitOverride = fps;
            } else if (arg == "--audit-frames") {
                if (++i >= argc) { std::cerr << "--audit-frames requires 1..10000\n"; return 2; }
                const std::string_view spec = argv[i];
                const auto [end, err] = std::from_chars(spec.data(), spec.data()+spec.size(), auditFrames);
                if (err != std::errc{} || end != spec.data()+spec.size() || auditFrames < 1 || auditFrames > 10000) {
                    std::cerr << "--audit-frames requires 1..10000\n"; return 2;
                }
            } else if (arg == "--audit-audio") {
                if (++i >= argc || argv[i][0] == '\0') {
                    std::cerr << "--audit-audio requires a WAV path\n";
                    return 2;
                }
                auditAudioPath = argv[i];
            } else if (arg == "--mesh") {
                if (++i >= argc) {
                    std::cerr << "--mesh requires COLSxROWS (2..128 x 2..96)\n";
                    return 2;
                }
                const std::string spec = argv[i];
                const auto pos = spec.find('x');
                if (pos == std::string::npos) {
                    std::cerr << "Invalid --mesh specification: " << spec << '\n';
                    return 2;
                }
                auto parse = [](std::string_view text, unsigned& output) {
                    const auto [end, err] = std::from_chars(text.data(), text.data() + text.size(), output);
                    return err == std::errc{} && end == text.data() + text.size();
                };
                if (!parse(std::string_view(spec).substr(0, pos), meshCols) ||
                    !parse(std::string_view(spec).substr(pos + 1), meshRows) ||
                    meshCols < 2 || meshCols > 128 || meshRows < 2 || meshRows > 96) {
                    std::cerr << "Invalid --mesh dimensions: " << spec << '\n';
                    return 2;
                }
            } else if (arg == "--preset-dir") {
                if (++i >= argc) {
                    std::cerr << "--preset-dir requires a directory path\n";
                    return 2;
                }
                presetDirectoryPath = argv[i];
            } else if (arg == "--preset") {
                if (++i >= argc) {
                    std::cerr << "--preset requires a file path\n";
                    return 2;
                }
                presetPath = argv[i];
            } else if (!arg.empty() && arg[0] == '-') {
                std::cerr << "Unknown argument: " << arg << '\n';
                return 2;
            } else {
                presetPath = arg;
            }
        }
        if (!presetPath.empty() && !presetDirectoryPath.empty()) {
            std::cerr << "--preset and --preset-dir cannot be used together\n";
            return 2;
        }
        if (auditFrames && presetPath.empty()) { std::cerr << "--audit-frames requires --preset\n"; return 2; }
        if (!auditAudioPath.empty() && !auditFrames) { std::cerr << "--audit-audio requires --audit-frames\n"; return 2; }
        App app;
        app.setAuditFrames(auditFrames);
        app.setAuditAudio(std::move(auditAudioPath));
        app.setInitialPreset(presetPath);
        app.setPresetDirectory(presetDirectoryPath);
        app.setMeshResolution(meshCols, meshRows);
        if (fpsLimitOverride) app.setFpsLimit(*fpsLimitOverride);
        std::cerr << "[main] created App\n";

        if (!app.initialize()) {
            std::cerr << "[main] App::initialize() failed\n";
            return 1;
        }

        std::cerr << "[main] entering run loop\n";
        app.run();
        std::cerr << "[main] run loop exited\n";

        app.shutdown();
        std::cerr << "[main] shutdown complete\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "[main] unhandled std::exception: " << ex.what() << '\n';
        return 2;
    } catch (...) {
        std::cerr << "[main] unhandled unknown exception\n";
        return 3;
    }
}
