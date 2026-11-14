#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

struct StereoSample {
    float left = 0.0f;
    float right = 0.0f;
};

// Lock-free single-producer snapshot buffer. The writer runs on PipeWire's
// realtime thread; the reader runs on the UI thread. Each stereo frame is
// stored as one atomic word, so even a wraparound during a snapshot cannot
// cause a C++ data race or tear the L/R pair.
class AudioSampleRing {
public:
    static constexpr std::size_t kCapacity = 16384;

    static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
                  "AudioSampleRing needs lock-free 64-bit atomics");

    void push(float left, float right) noexcept {
        const auto l = static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(left));
        const auto r = static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(right));
        const auto index = writeCount_.load(std::memory_order_relaxed);
        samples_[index % kCapacity].store(l | (r << 32), std::memory_order_relaxed);
        writeCount_.store(index + 1, std::memory_order_release);
    }

    // Copies the most recent samples, left-padded with silence on startup.
    std::size_t readLatest(std::span<StereoSample> destination) const noexcept {
        std::fill(destination.begin(), destination.end(), StereoSample{});
        const auto published = writeCount_.load(std::memory_order_acquire);
        const auto count = static_cast<std::size_t>(
            std::min<std::uint64_t>(published,
                std::min<std::size_t>(destination.size(), kCapacity)));
        const auto first = published - count;
        const auto destinationStart = destination.size() - count;

        for (std::size_t i = 0; i < count; ++i) {
            const auto packed = samples_[(first + i) % kCapacity].load(
                std::memory_order_acquire);
            destination[destinationStart + i].left =
                std::bit_cast<float>(static_cast<std::uint32_t>(packed));
            destination[destinationStart + i].right =
                std::bit_cast<float>(static_cast<std::uint32_t>(packed >> 32));
        }
        return count;
    }

    std::uint64_t totalFrames() const noexcept {
        return writeCount_.load(std::memory_order_acquire);
    }

private:
    std::array<std::atomic<std::uint64_t>, kCapacity> samples_{};
    std::atomic<std::uint64_t> writeCount_{0};
};
