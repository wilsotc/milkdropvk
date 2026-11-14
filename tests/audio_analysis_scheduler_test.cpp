#include "milkdrop/audio_analysis_scheduler.h"

#include <chrono>
#include <iostream>

namespace {
bool require(bool condition, const char* message) {
    if (!condition) std::cerr << "audio scheduler failed: " << message << '\n';
    return condition;
}
} // namespace

int main() {
    using namespace std::chrono;
    using Action = AudioAnalysisAction;
    AudioAnalysisScheduler scheduler;
    const auto start = AudioAnalysisScheduler::TimePoint{} + seconds(1);

    if (!require(scheduler.poll(start, 0) == Action::None, "empty source")) return 1;
    if (!require(scheduler.poll(start, 100) == Action::Analyze, "first samples")) return 1;
    if (!require(scheduler.poll(start + milliseconds(5), 200) == Action::None,
                 "rate limit 5ms")) return 1;
    if (!require(scheduler.poll(start + milliseconds(15), 300) == Action::None,
                 "rate limit 15ms")) return 1;
    if (!require(scheduler.poll(start + milliseconds(17), 400) == Action::Analyze,
                 "next analysis interval")) return 1;
    if (!require(scheduler.poll(start + milliseconds(18), 400) == Action::None,
                 "no new audio")) return 1;
    if (!require(scheduler.poll(start + milliseconds(266), 400) == Action::None,
                 "not stale yet")) return 1;
    if (!require(scheduler.poll(start + milliseconds(268), 400) == Action::Silence,
                 "stale audio clears")) return 1;
    if (!require(scheduler.poll(start + milliseconds(300), 400) == Action::None,
                 "silence only once")) return 1;
    if (!require(scheduler.poll(start + milliseconds(301), 500) == Action::Analyze,
                 "capture resumes")) return 1;
    scheduler.reset();
    if (!require(scheduler.poll(start + seconds(3), 0) == Action::None,
                 "reset empty")) return 1;
    if (!require(scheduler.poll(start + seconds(3), 8) == Action::Analyze,
                 "reset restart")) return 1;
    std::cout << "audio scheduler test passed\n";
}
