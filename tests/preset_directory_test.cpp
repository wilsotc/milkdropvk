#include "milkdrop/preset_directory.h"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace {
struct TestDirectory {
    fs::path path;
    TestDirectory() {
        path = fs::temp_directory_path() /
            ("milkdropvk-directory-test-" + std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
        assert(fs::create_directory(path));
    }
    ~TestDirectory() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void touch(const fs::path& p) {
    std::ofstream out(p);
    assert(out.good());
    out << "[preset00]\\n";
}

std::vector<std::string> names(const std::vector<fs::path>& paths) {
    std::vector<std::string> result;
    for (const auto& path : paths) result.push_back(path.filename().string());
    return result;
}
}

int main() {
    TestDirectory d;
    milkdropvk::PresetDirectory browser;
    assert(!browser.active());
    assert(browser.files().empty());
    assert(browser.candidates(1).empty());

    std::error_code ec;
    assert(!browser.open(d.path / "not-a-folder", &ec));
    assert(ec);
    assert(!browser.active());
    assert(browser.open(d.path, &ec));
    assert(!ec);
    assert(browser.files().empty());

    touch(d.path / "b.MILK");
    touch(d.path / "A.milk");
    touch(d.path / "c.milk");
    touch(d.path / "ignored.milk2");
    touch(d.path / "notes.txt");
    touch(d.path / "with spaces.Milk");
    fs::create_directory(d.path / "nested");
    touch(d.path / "nested" / "do-not-include.milk");
    fs::create_directory(d.path / "directory.milk");

    assert((names(browser.files()) == std::vector<std::string>{
        "A.milk", "b.MILK", "c.milk", "with spaces.Milk"}));
    assert((names(browser.candidates(1)) == names(browser.files())));
    assert((names(browser.candidates(-1)) == std::vector<std::string>{
        "with spaces.Milk", "c.milk", "b.MILK", "A.milk"}));

    browser.selectLoaded(d.path / "b.MILK");
    assert(browser.current() == d.path / "b.MILK");
    assert((names(browser.candidates(1)) == std::vector<std::string>{
        "c.milk", "with spaces.Milk", "A.milk"}));
    assert((names(browser.candidates(-1)) == std::vector<std::string>{
        "A.milk", "with spaces.Milk", "c.milk"}));
    assert(browser.candidates(0).empty());

    browser.selectLoaded(d.path / "with spaces.Milk");
    assert(browser.candidates(1).front().filename() == "A.milk");
    browser.selectLoaded(d.path / "A.milk");
    assert(browser.candidates(-1).front().filename() == "with spaces.Milk");

    // Changes on disk are visible immediately, including files deleted while
    // still selected. Sorting resumes at the missing file's insertion point.
    browser.selectLoaded(d.path / "b.MILK");
    assert(fs::remove(d.path / "b.MILK"));
    touch(d.path / "B2.milk");
    assert(browser.candidates(1).front().filename() == "B2.milk");
    assert(browser.candidates(-1).front().filename() == "A.milk");

    // Loading a preset from a different folder switches the browser.
    const fs::path another = d.path / "nested";
    browser.selectLoaded(another / "do-not-include.milk");
    assert(browser.directory() == another);
    assert(browser.files().size() == 1);
    assert(browser.candidates(1).empty());
    assert(browser.candidates(-1).empty());

    assert(browser.open(d.path));
    assert(browser.current().empty());
    assert(browser.candidates(1).front().filename() == "A.milk");
    assert(browser.candidates(-1).front().filename() == "with spaces.Milk");

    // Unreadable candidates are handled by the caller: it can attempt each
    // returned path and commit only after a successful host load.
    browser.selectLoaded(d.path / "A.milk");
    const auto candidates = browser.candidates(1);
    assert(candidates.size() == 3);
    assert(browser.current().filename() == "A.milk");
    browser.selectLoaded(candidates.back());
    assert(browser.current() == candidates.back());
}
