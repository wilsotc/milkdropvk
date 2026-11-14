#include "platform/pipewire_audio_capture.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/pod/builder.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <thread>

struct PipeWireAudioCapture::Impl {
    pw_main_loop* loop = nullptr;
    pw_stream* stream = nullptr;
    pw_stream_events events{};
    std::thread worker;
    AudioSampleRing* ring = nullptr;
    std::atomic<int> state{PW_STREAM_STATE_UNCONNECTED};
    std::atomic<std::uint32_t> sampleRate{48000};
    std::atomic<std::uint32_t> channels{2};
    std::atomic<bool> isFloat32{true};
    bool initializedPipeWire = false;

    static void stateChanged(void* userdata, pw_stream_state /*oldState*/,
                             pw_stream_state newState, const char* /*error*/) {
        auto& impl = *static_cast<Impl*>(userdata);
        impl.state.store(static_cast<int>(newState), std::memory_order_release);
    }

    static void formatChanged(void* userdata, std::uint32_t id,
                              const spa_pod* param) {
        if (id != SPA_PARAM_Format || param == nullptr) return;
        spa_audio_info_raw format{};
        if (spa_format_audio_raw_parse(param, &format) < 0) return;
        auto& impl = *static_cast<Impl*>(userdata);
        impl.sampleRate.store(format.rate, std::memory_order_relaxed);
        impl.channels.store(format.channels, std::memory_order_relaxed);
        impl.isFloat32.store(format.format == SPA_AUDIO_FORMAT_F32,
                             std::memory_order_relaxed);
    }

    static void process(void* userdata) {
        // Realtime thread: no allocations, mutexes, syscalls, FFT, or logging.
        auto& impl = *static_cast<Impl*>(userdata);
        pw_buffer* borrowed = pw_stream_dequeue_buffer(impl.stream);
        if (!borrowed) return;

        const auto* buffer = borrowed->buffer;
        if (impl.ring && buffer && buffer->n_datas == 1 &&
            impl.isFloat32.load(std::memory_order_relaxed)) {
            const auto& data = buffer->datas[0];
            if (data.data != nullptr && data.chunk != nullptr && data.maxsize != 0) {
                const std::uint32_t channels = impl.channels.load(std::memory_order_relaxed);
                if (channels >= 1 && channels <= 8) {
                    const std::size_t frameBytes = channels * sizeof(float);
                    const std::size_t stride = data.chunk->stride > 0
                        ? static_cast<std::size_t>(data.chunk->stride) : frameBytes;
                    const std::size_t offset = data.chunk->offset % data.maxsize;
                    const std::size_t length = std::min<std::size_t>(
                        data.chunk->size, data.maxsize - offset);
                    if (stride >= frameBytes && length >= frameBytes) {
                        const auto* bytes = static_cast<const std::uint8_t*>(data.data) + offset;
                        const std::size_t count = 1 + (length - frameBytes) / stride;
                        for (std::size_t i = 0; i < count; ++i) {
                            float left = 0.0f;
                            float right = 0.0f;
                            std::memcpy(&left, bytes + i * stride, sizeof(float));
                            std::memcpy(&right,
                                        bytes + i * stride + (channels > 1 ? sizeof(float) : 0),
                                        sizeof(float));
                            impl.ring->push(left, right);
                        }
                    }
                }
            }
        }
        pw_stream_queue_buffer(impl.stream, borrowed);
    }
};

PipeWireAudioCapture::PipeWireAudioCapture() = default;

PipeWireAudioCapture::~PipeWireAudioCapture() {
    shutdown();
}

bool PipeWireAudioCapture::initialize() {
    if (impl_) return true;
    impl_ = std::make_unique<Impl>();
    reportedFirstSamples_ = false;
    lastReportedState_ = -1;
    analysisSchedule_.reset();
    analyzer_.reset();
    soundInfo_ = {};
    impl_->ring = &ring_;
    pw_init(nullptr, nullptr);
    impl_->initializedPipeWire = true;

    impl_->loop = pw_main_loop_new(nullptr);
    if (!impl_->loop) {
        std::cerr << "[pipewire] could not create event loop\n";
        shutdown();
        return false;
    }

    impl_->events.version = PW_VERSION_STREAM_EVENTS;
    impl_->events.state_changed = &Impl::stateChanged;
    impl_->events.param_changed = &Impl::formatChanged;
    impl_->events.process = &Impl::process;

    pw_properties* props = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio",
        PW_KEY_MEDIA_CATEGORY, "Capture",
        PW_KEY_MEDIA_ROLE, "Music",
        PW_KEY_STREAM_CAPTURE_SINK, "true",
        NULL);
    if (!props) {
        shutdown();
        return false;
    }

    if (const char* target = std::getenv("MILKDROPVK_AUDIO_TARGET"); target && *target) {
        // Set to a specific sink node name or object serial, not a microphone.
        pw_properties_set(props, PW_KEY_TARGET_OBJECT, target);
        std::cerr << "[pipewire] requested sink: " << target << '\n';
    }

    // pw_stream_new_simple() takes ownership of props even on failure.
    impl_->stream = pw_stream_new_simple(
        pw_main_loop_get_loop(impl_->loop), "MilkDropVK monitor",
        props, &impl_->events, impl_.get());
    if (!impl_->stream) {
        std::cerr << "[pipewire] could not create capture stream\n";
        shutdown();
        return false;
    }

    spa_audio_info_raw format{};
    format.format = SPA_AUDIO_FORMAT_F32;
    format.rate = 48000;
    format.channels = 2;
    format.position[0] = SPA_AUDIO_CHANNEL_FL;
    format.position[1] = SPA_AUDIO_CHANNEL_FR;

    alignas(8) std::uint8_t builderStorage[1024]{};
    spa_pod_builder builder = SPA_POD_BUILDER_INIT(builderStorage, sizeof(builderStorage));
    const spa_pod* params[] = {
        spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &format)
    };
    if (pw_stream_connect(impl_->stream, PW_DIRECTION_INPUT, PW_ID_ANY,
                          static_cast<pw_stream_flags>(
                              PW_STREAM_FLAG_AUTOCONNECT |
                              PW_STREAM_FLAG_MAP_BUFFERS |
                              PW_STREAM_FLAG_RT_PROCESS),
                          params, 1) < 0) {
        std::cerr << "[pipewire] could not connect capture stream\n";
        shutdown();
        return false;
    }

    try {
        impl_->worker = std::thread([this] { pw_main_loop_run(impl_->loop); });
    } catch (...) {
        std::cerr << "[pipewire] could not start capture thread\n";
        shutdown();
        return false;
    }
    std::cerr << "[pipewire] starting desktop playback monitor capture\n";
    return true;
}

void PipeWireAudioCapture::shutdown() {
    if (!impl_) return;
    if (impl_->loop && impl_->worker.joinable()) {
        pw_main_loop_quit(impl_->loop);
        impl_->worker.join();
    }
    if (impl_->stream) {
        pw_stream_destroy(impl_->stream);
        impl_->stream = nullptr;
    }
    if (impl_->loop) {
        pw_main_loop_destroy(impl_->loop);
        impl_->loop = nullptr;
    }
    if (impl_->initializedPipeWire) pw_deinit();
    impl_.reset();
    analysisSchedule_.reset();
    analyzer_.reset();
    soundInfo_ = {};
}

void PipeWireAudioCapture::update() {
    if (!impl_) {
        soundInfo_ = {};
        return;
    }
    const int state = impl_->state.load(std::memory_order_acquire);
    if (state != lastReportedState_) {
        lastReportedState_ = state;
        std::cerr << "[pipewire] stream state: "
                  << pw_stream_state_as_string(static_cast<pw_stream_state>(state)) << '\n';
        if (state == PW_STREAM_STATE_ERROR) {
            std::cerr << "[pipewire] check that PipeWire/WirePlumber are running and a sink exists\n";
        }
    }
    if (!reportedFirstSamples_ && ring_.totalFrames() > 0) {
        reportedFirstSamples_ = true;
        std::cerr << "[pipewire] PCM samples received ("
                  << impl_->sampleRate.load(std::memory_order_relaxed)
                  << " Hz, " << impl_->channels.load(std::memory_order_relaxed)
                  << " channels)\n";
    }
    switch (analysisSchedule_.poll(AudioAnalysisScheduler::Clock::now(),
                                   ring_.totalFrames())) {
        case AudioAnalysisAction::Analyze:
            analyzer_.update(ring_, impl_->sampleRate.load(std::memory_order_relaxed),
                             soundInfo_);
            break;
        case AudioAnalysisAction::Silence:
            // When playback stops, do not hold the last waveform forever.
            soundInfo_ = {};
            analyzer_.reset();
            break;
        case AudioAnalysisAction::None:
            // Reuse the last analyzed audio for intermediate render frames.
            break;
    }
}
