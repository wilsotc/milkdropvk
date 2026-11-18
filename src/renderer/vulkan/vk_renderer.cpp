#include "renderer/vulkan/vk_renderer.h"
#include "renderer/vulkan/blur_gpu_probe.h"
#include "renderer/vulkan/present_gpu_probe.h"
#include "renderer/wave_raster_passes.h"
#include "milkdrop/classic_composite_math.h"
#include "milkdrop/dds_texture.h"
#include "milkdrop/pixel_shader_noise_math.h"
#include "milkdrop/shader_beat_uniforms.h"
#include "milkdrop/pixel_shader_blur_math.h"
#include "renderer/wave_strip_plan.h"
#include "renderer/warp_uv_math.h"

#include <iostream>
#include <memory>
#ifdef MILKDROPVK_HAVE_SDL_IMAGE
#include <SDL_image.h>
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <charconv>
#include <cstdlib>
#include <cstdint>
#include <iomanip>
#include <fstream>
#include <filesystem>
#include <sys/wait.h>
#include <unistd.h>
#include <iterator>
#include <string>

namespace {

	std::vector<char> readBinaryFile(const char* path) {
		std::ifstream file(path, std::ios::binary);
		if (!file) {
			return {};
		}
		return std::vector<char>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	bool loadShaderWithFallbacks(VkDevice device, const char* a, const char* b, VkShaderModule& outModule) {
		auto tryLoad = [&](const char* path) -> bool {
			const auto bytes = readBinaryFile(path);
			if (bytes.empty()) {
				return false;
			}

            if (bytes.size() % sizeof(std::uint32_t) != 0) return false;
            std::vector<std::uint32_t> words(bytes.size() / sizeof(std::uint32_t));
            std::memcpy(words.data(), bytes.data(), bytes.size());
            VkShaderModuleCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
            info.codeSize = bytes.size();
            info.pCode = words.data();
            return vkCreateShaderModule(device, &info, nullptr, &outModule) == VK_SUCCESS;
		};

		return tryLoad(a) || tryLoad(b);
	}

} // namespace

bool VkRenderer::initialize(SDL_Window* window, std::uint32_t width, std::uint32_t height) {
    configureBlurProbe();
    configurePresentProbe();
    hdrRequested_ = std::getenv("MILKDROPVK_HDR") != nullptr &&
        std::strcmp(std::getenv("MILKDROPVK_HDR"), "1") == 0;
    hdrPaperWhiteNits_ = 200.0f;
    if (const char* setting = std::getenv("MILKDROPVK_HDR_PAPER_WHITE_NITS")) {
        char* end = nullptr;
        const float nits = std::strtof(setting, &end);
        if (end != setting && *end == '\0' && std::isfinite(nits) &&
            nits >= 80.0f && nits <= 400.0f)
            hdrPaperWhiteNits_ = nits;
        else
            std::cerr << "[hdr] invalid paper-white value (expected 80..400 nits); using 200\n";
    }
    context_.setHdrRequested(hdrRequested_);
    swapchain_.setHdrRequested(hdrRequested_);
	window_ = window;
	width_ = width;
	height_ = height;

	if (!context_.initialize(window_)) {
		return false;
	}

	if (!swapchain_.initialize(context_, width_, height_)) {
		context_.shutdown();
		return false;
	}

	if (!pipelineCache_.initialize(context_)) {
		swapchain_.shutdown(context_);
		context_.shutdown();
		return false;
	}

	if (!textureManager_.initialize()) {
		pipelineCache_.shutdown(context_);
		swapchain_.shutdown(context_);
		context_.shutdown();
		return false;
	}

	if (!framegraph_.initialize()) {
		textureManager_.shutdown();
		pipelineCache_.shutdown(context_);
		swapchain_.shutdown(context_);
		context_.shutdown();
		return false;
	}

	if (!textRenderer_.initialize()) {
		framegraph_.shutdown();
		textureManager_.shutdown();
		pipelineCache_.shutdown(context_);
		swapchain_.shutdown(context_);
		context_.shutdown();
		return false;
	}

	if (!createFrameResources()) {
		shutdown();
		return false;
	}

    // Optional; failure must never prevent the renderer from starting.
    initializeGpuTiming();

	if (!createUniformResources()) {
		shutdown();
		return false;
	}

	if (!createWaveResources()) {
		shutdown();
		return false;
	}

    if (!createWarpMeshResources() || !createGpuMeshResources()) {
        shutdown();
        return false;
    }

    if (!createShapeResources()) {
        shutdown();
        return false;
    }

    if (!createDescriptorSetLayout()) {
		shutdown();
		return false;
	}

	if (!createDescriptorPool()) {
		shutdown();
		return false;
	}

	if (!allocateDescriptorSets()) {
		shutdown();
		return false;
	}

	if (!createRenderPass() || !createFeedbackRenderPass()) {
		shutdown();
		return false;
	}

	if (!createFramebuffers() || !createFeedbackTargets() || !createBlurTargets() ||
        !createBlurComputeResources()) {
        shutdown();
        return false;
    }

    createBlurProbeResources();
    createPresentProbeResources();

    if (!createGraphicsPipeline()) {
		shutdown();
		return false;
	}

    if (!createWavePipeline()) {
        shutdown();
        return false;
    }

    if (!createShapePipeline() || !createCompositePipeline()) {
        shutdown();
        return false;
    }

    std::cerr << "[vk] ping-pong framebuffer feedback initialized\n";
    return true;
}

bool VkRenderer::createWarpMeshResources() {
    const VkDeviceSize size = sizeof(WarpMeshVertex) * kMaxWarpMeshVertices;
    for (auto& frame : frames_) {
        if (!createBuffer(size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          frame.warpMeshBuffer, frame.warpMeshMemory)) return false;
        if (vkMapMemory(context_.device(), frame.warpMeshMemory, 0, size, 0,
                        &frame.warpMeshMapped) != VK_SUCCESS) return false;
    }
    return true;
}

void VkRenderer::destroyWarpMeshResources() {
    if (context_.device() == VK_NULL_HANDLE) return;
    for (auto& frame : frames_) {
        if (frame.warpMeshMapped) {
            vkUnmapMemory(context_.device(), frame.warpMeshMemory);
            frame.warpMeshMapped = nullptr;
        }
        if (frame.warpMeshBuffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(context_.device(), frame.warpMeshBuffer, nullptr);
            frame.warpMeshBuffer = VK_NULL_HANDLE;
        }
        if (frame.warpMeshMemory != VK_NULL_HANDLE) {
            vkFreeMemory(context_.device(), frame.warpMeshMemory, nullptr);
            frame.warpMeshMemory = VK_NULL_HANDLE;
        }
        frame.warpMeshVertexCount = 0;
    }
}

bool VkRenderer::updateWarpMeshBuffer() {
    auto& frame = frames_[currentFrameSlot_];
    frame.warpMeshVertexCount = 0;
    if (gpuMeshActive_ || pendingWarpMesh_.empty()) return true;
    if (!frame.warpMeshMapped) return false;
    const auto count = std::min<std::size_t>(pendingWarpMesh_.size(), kMaxWarpMeshVertices);
    // Vertex format is tightly packed vec2 position + vec2 UV delta.
    static_assert(sizeof(WarpMeshVertex) == sizeof(float) * 4);
    std::memcpy(frame.warpMeshMapped, pendingWarpMesh_.data(), count * sizeof(WarpMeshVertex));
    frame.warpMeshVertexCount = static_cast<std::uint32_t>(count);
    return true;
}

bool VkRenderer::createShapeResources() {
	const VkDeviceSize size = sizeof(GpuShapeVertex) * kMaxShapeVertices;

	for (auto& frame : frames_) {
		if (!createBuffer(size,
					VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
					VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
					frame.shapeBuffer,
					frame.shapeBufferMemory)) {
			return false;
		}

		if (vkMapMemory(context_.device(),
					frame.shapeBufferMemory,
					0,
					size,
					0,
					&frame.shapeMapped) != VK_SUCCESS) {
			return false;
		}
        frame.shapeCapacity = kMaxShapeVertices;
	}

	return true;
}

void VkRenderer::destroyShapeResources() {
	if (context_.device() == VK_NULL_HANDLE) {
		return;
	}

	for (auto& frame : frames_) {
		if (frame.shapeMapped) {
			vkUnmapMemory(context_.device(), frame.shapeBufferMemory);
			frame.shapeMapped = nullptr;
		}

		if (frame.shapeBuffer != VK_NULL_HANDLE) {
			vkDestroyBuffer(context_.device(), frame.shapeBuffer, nullptr);
			frame.shapeBuffer = VK_NULL_HANDLE;
		}

		if (frame.shapeBufferMemory != VK_NULL_HANDLE) {
			vkFreeMemory(context_.device(), frame.shapeBufferMemory, nullptr);
			frame.shapeBufferMemory = VK_NULL_HANDLE;
		}

        frame.shapeCapacity = 0;
		frame.shapeVertexCount = 0;
	}
}

bool VkRenderer::updateShapeBuffer() {
    auto& fr = frames_[currentFrameSlot_];
    if (!fr.shapeMapped) return false;
    // Allocate contiguous ranges without duplicating the CPU geometry.
    std::size_t requested = 0;
    for (std::size_t layer = 0; layer < kShapeLayers; ++layer) {
        shapeLayerOffsets_[layer] = static_cast<std::uint32_t>(requested);
        const auto& batch = pendingShapeLayers_[layer];
        const auto remaining = (kShapeVertexHardLimit - requested) / 3u * 3u;
        requested += std::min(batch.size(), remaining);
    }
    shapeLayerOffsets_[kShapeLayers] = static_cast<std::uint32_t>(requested);
    // Resizing only this frame-slot buffer is safe: acquireImage() already
    // waited for the slot's in-flight fence. Never destroy an in-use buffer.
    if (requested > fr.shapeCapacity) {
        const auto capacity = static_cast<std::uint32_t>(std::min<std::size_t>(
            kShapeVertexHardLimit, std::max<std::size_t>(requested, fr.shapeCapacity * 2ull)));
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void* mapped = nullptr;
        const VkDeviceSize bytes = VkDeviceSize(capacity) * sizeof(GpuShapeVertex);
        if (createBuffer(bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         buffer, memory)) {
            if (vkMapMemory(context_.device(), memory, 0, bytes, 0, &mapped) == VK_SUCCESS) {
                vkUnmapMemory(context_.device(), fr.shapeBufferMemory);
                vkDestroyBuffer(context_.device(), fr.shapeBuffer, nullptr);
                vkFreeMemory(context_.device(), fr.shapeBufferMemory, nullptr);
                fr.shapeBuffer = buffer;
                fr.shapeBufferMemory = memory;
                fr.shapeMapped = mapped;
                fr.shapeCapacity = capacity;
            } else {
                vkDestroyBuffer(context_.device(), buffer, nullptr);
                vkFreeMemory(context_.device(), memory, nullptr);
            }
        }
    }
    const auto count = static_cast<std::uint32_t>(std::min<std::size_t>(
        requested, fr.shapeCapacity)) / 3u * 3u;
    auto* out = static_cast<GpuShapeVertex*>(fr.shapeMapped);
    for (std::size_t layer = 0; layer < kShapeLayers; ++layer) {
        const auto first = std::min(shapeLayerOffsets_[layer], count);
        const auto end = std::min(shapeLayerOffsets_[layer + 1], count);
        const auto& batch = pendingShapeLayers_[layer];
        if (end - first < batch.size())
            std::cerr << "[vk] shape vertex capacity exhausted; truncating whole triangles\n";
        for (auto i = first; i < end; ++i) {
            const auto& v = batch[i - first];
            out[i].pos[0] = v.x; out[i].pos[1] = v.y;
            out[i].color[0] = v.r; out[i].color[1] = v.g;
            out[i].color[2] = v.b; out[i].color[3] = v.a;
            out[i].uv[0] = v.u; out[i].uv[1] = v.v;
            out[i].textured = v.textured;
        }
    }
    fr.shapeVertexCount = count;
    return true;
}

void VkRenderer::shutdown() {
	if (context_.device() != VK_NULL_HANDLE) {
		vkDeviceWaitIdle(context_.device());
        for (auto& frame : frames_) {
            collectBlurProbe(frame);
            collectPresentProbe(frame);
        }
	}

    destroyPresetPixelPipelines();
    destroyExternalImages();
    destroyCompositePipeline();
	destroyShapePipeline();

	destroyWavePipeline();
	destroyGraphicsPipeline();
	destroyFramebuffers();
    destroyBlurProbeResources();
    destroyPresentProbeResources();
    destroyBlurComputeResources();
    destroyBlurTargets();
    destroyFeedbackTargets();
    destroyFeedbackRenderPass();
	destroyRenderPass();
	destroyDescriptorPool();
	destroyDescriptorSetLayout();
    destroyGpuTiming();
	destroyGpuMeshResources();
	destroyWarpMeshResources();
	destroyShapeResources();
	destroyWaveResources();
	destroyUniformResources();
	destroyFrameResources();

	textRenderer_.shutdown();
	framegraph_.shutdown();
	textureManager_.shutdown();
	pipelineCache_.shutdown(context_);
	swapchain_.shutdown(context_);
	context_.shutdown();

	resetPendingDraws();
	currentFrame_ = {};
	acquiredImageIndex_ = 0;
	currentFrameSlot_ = 0;
	frameActive_ = false;
    gpuTimingSums_ = {};
	width_ = 0;
	height_ = 0;
	window_ = nullptr;
}

bool VkRenderer::resize(std::uint32_t width, std::uint32_t height) {
	width_ = width;
	height_ = height;
	return recreateSwapchain(width_, height_);
}

bool VkRenderer::needsResize(std::uint32_t width, std::uint32_t height) const {
	return width != width_ || height != height_;
}

void VkRenderer::beginFrame(const FrameInfo& frame) {
	currentFrame_ = frame;
	width_ = frame.width;
	height_ = frame.height;
	resetPendingDraws();
	framegraph_.beginFrame();

	frameActive_ = acquireImage();
}

void VkRenderer::endFrame() {
    bool submitted = false, presented = false;
    auditWarp_ = auditComposite_ = false;
    auditMesh_ = "none";
	if (frameActive_) {
		updateUniforms(currentFrame_);
		updateWaveBuffer(currentFrame_);
		updateShapeBuffer();
        updateWarpMeshBuffer();
        updateGpuMeshUniforms();

        submitted = recordAndSubmitDraw();
        if (submitted) presented = presentImage();
	}

    if (runtimeAuditEnabled_) {
        const bool completed = submitted && presented &&
            vkDeviceWaitIdle(context_.device()) == VK_SUCCESS;
        std::cerr << "[runtime-audit] frame=" << currentFrame_.frameIndex
                  << " completed=" << completed << " warp=" << auditWarp_
                  << " composite=" << auditComposite_ << " mesh=" << auditMesh_ << '\n';
    }
	framegraph_.endFrame();
	frameActive_ = false;
	currentFrameSlot_ = (currentFrameSlot_ + 1) % kMaxFramesInFlight;
}

void VkRenderer::drawWaves(const std::vector<WaveVertex>& vertices) {
    pendingWaves_ = vertices;
    pendingWaveSecondStripStart_ = 0;
}

void VkRenderer::drawWaveStrips(const std::vector<WaveVertex>& vertices,
                                std::uint32_t secondStripStart) {
    pendingWaves_ = vertices;
    pendingWaveSecondStripStart_ = secondStripStart;
}

void VkRenderer::drawCustomWaves(const std::vector<CustomWaveDraw>& waves) {
    pendingCustomWaves_.insert(pendingCustomWaves_.end(), waves.begin(), waves.end());
}

void VkRenderer::drawShapes(const std::vector<ShapeVertex>& vertices, ShapeLayer layer) {
    auto& batch = pendingShapeLayers_[static_cast<std::size_t>(layer)];
    // Preserve whole triangles and order within a layer.
    batch.insert(batch.end(), vertices.begin(), vertices.begin() + vertices.size() / 3u * 3u);
}

void VkRenderer::drawWarpMesh(const std::vector<WarpMeshVertex>& vertices) {
    gpuMeshActive_ = false;
    pendingWarpMesh_ = vertices;
}

bool VkRenderer::drawGpuWarpMesh(const GpuWarpProgram& program) {
    if (program.vertexSource.empty() || program.columns < 2 || program.rows < 2 ||
        program.columns > 128 || program.rows > 96) return false;
    if (failedGpuMeshSource_ == program.vertexSource) return false;
    if (gpuMeshSource_ != program.vertexSource ||
        gpuMeshWarpPipeline_ == VK_NULL_HANDLE || gpuMeshUvPipeline_ == VK_NULL_HANDLE) {
        std::string spirv;
        if (!compilePresetGpuShader(program.vertexSource, spirv)) {
            failedGpuMeshSource_ = program.vertexSource;
            return false;
        }
        // The GPU still may be using the previous preset pipelines. This
        // synchronization occurs only when a preset changes, never per frame.
        vkDeviceWaitIdle(context_.device());
        destroyGpuMeshPipelines();
        if (!createGpuMeshPipelines(spirv)) {
            destroyGpuMeshPipelines();
            failedGpuMeshSource_ = program.vertexSource;
            std::cerr << "[mesh] GPU pipeline unavailable; falling back to CPU EEL\n";
            return false;
        }
        gpuMeshSource_ = program.vertexSource;
        gpuMeshSpirvPath_ = spirv;
        failedGpuMeshSource_.clear();
        std::cerr << "[mesh] GPU vertex grid active (shader compiled once)\n";
    }
    gpuFrameProgram_ = program;
    warpGridCols_ = program.columns;
    warpGridRows_ = program.rows;
    gpuMeshActive_ = true;
    return true;
}

void VkRenderer::drawText(const TextDraw& draw) {
	textRenderer_.drawText(draw);
}

void VkRenderer::setAudioLevels(float bass, float mids, float treble) {
    audioBass_ = std::clamp(bass, 0.0f, 1.0f);
    audioMids_ = std::clamp(mids, 0.0f, 1.0f);
    audioTreble_ = std::clamp(treble, 0.0f, 1.0f);
}

void VkRenderer::setShaderBeatLevels(const SoundInfo& sound) {
    const auto levels = milkdrop_shader::makeBeatUniforms(sound);
    for (int b = 0; b < 4; ++b) {
        shaderAudio_[b] = levels.immediate[b];
        shaderAudioAtt_[b] = levels.attenuated[b];
    }
}

void VkRenderer::setPresetFeedback(const PresetFeedback& params) {
    presetFeedback_ = params;
    presetFeedbackActive_ = true;
}

void VkRenderer::setPresetShaderQRegisters(const std::array<float, 32>& values) {
    shaderQRegisters_ = values;
}

void VkRenderer::setPresetPixelShaders(const PresetPixelShaders& shaders) {
    // Called every frame, but expensive work happens ONLY when the preset
    // changes. On failure each stage retains the fixed-function fallback.
    if (requestedPixelShaders_ == shaders) return;
    requestedPixelShaders_ = shaders;
    if (context_.device() == VK_NULL_HANDLE) return;
    vkDeviceWaitIdle(context_.device());
    destroyPresetPixelPipelines();
    compiledPresetWarp_.clear();
    compiledPresetMeshWarp_.clear();
    compiledPresetComposite_.clear();
    const auto texturesReady = loadExternalImages(shaders);
    if (shaders.blurWarp > 0 && !blurAvailable_)
        std::cerr << "[shader] warp GetBlur unavailable; using classic warp\n";
    if (texturesReady[0] && !shaders.warpFullscreen.empty() && !shaders.warpMesh.empty() &&
        (shaders.blurWarp == 0 || blurAvailable_)) {
        if (compilePresetFragment(shaders.warpFullscreen, "preset_warp_fs") &&
            compilePresetFragment(shaders.warpMesh, "preset_warp_mesh")) {
            compiledPresetWarp_ = "preset_warp_fs.frag.spv";
            compiledPresetMeshWarp_ = "preset_warp_mesh.frag.spv";
            if (!createFullscreenPipeline(compiledPresetWarp_.c_str(), feedbackRenderPass_,
                                          presetWarpFullscreen_) ||
                !createFullscreenPipeline(compiledPresetMeshWarp_.c_str(), feedbackRenderPass_,
                                          presetWarpMesh_, true)) {
                std::cerr << "[shader] warp GPU pipeline failed; using classic warp\n";
                if (presetWarpFullscreen_ != VK_NULL_HANDLE)
                    vkDestroyPipeline(context_.device(), presetWarpFullscreen_, nullptr);
                if (presetWarpMesh_ != VK_NULL_HANDLE)
                    vkDestroyPipeline(context_.device(), presetWarpMesh_, nullptr);
                presetWarpFullscreen_ = presetWarpMesh_ = VK_NULL_HANDLE;
                compiledPresetWarp_.clear();
                compiledPresetMeshWarp_.clear();
            } else {
                std::cerr << "[shader] programmable warp active\n";
                if (shaders.blurWarp > 0)
                    std::cerr << "[blur] warp feedback pyramid active (level "
                              << shaders.blurWarp << ")\n";
            }
            if (presetWarpMesh_ != VK_NULL_HANDLE && !gpuMeshSpirvPath_.empty()) {
                if (!createFullscreenPipeline(compiledPresetMeshWarp_.c_str(), feedbackRenderPass_,
                                              presetWarpGpuMesh_, true,
                                              gpuMeshSpirvPath_.c_str(), true))
                    std::cerr << "[shader] GPU EEL mesh + pixel shader unavailable; using classic GPU warp\n";
            }
        } else {
            std::cerr << "[shader] warp GLSL compilation failed; using classic warp\n";
        }
    }
    if (shaders.blurComposite > 0 && !blurAvailable_)
        std::cerr << "[shader] composite GetBlur unavailable; using classic presentation\n";
    if (texturesReady[1] && !shaders.composite.empty() && (shaders.blurComposite == 0 || blurAvailable_)) {
        if (compilePresetFragment(shaders.composite, "preset_composite")) {
            compiledPresetComposite_ = "preset_composite.frag.spv";
            if (!createFullscreenPipeline(compiledPresetComposite_.c_str(), renderPass_,
                                          presetComposite_)) {
                compiledPresetComposite_.clear();
                std::cerr << "[shader] composite GPU pipeline failed; using classic presentation\n";
            } else {
                std::cerr << "[shader] programmable composite active\n";
                if (shaders.blurComposite > 0)
                    std::cerr << "[blur] composite feedback pyramid active (level "
                              << shaders.blurComposite << ")\n";
            }
        } else {
            std::cerr << "[shader] composite GLSL compilation failed; using classic presentation\n";
        }
    }
}

void VkRenderer::setWarpGridDimensions(unsigned cols, unsigned rows) {
    warpGridCols_ = std::clamp(cols, 2u, 128u);
    warpGridRows_ = std::clamp(rows, 2u, 96u);
}

void VkRenderer::toggleWarpGridOverlay() {
    warpGridOverlay_ = !warpGridOverlay_;
    std::cerr << "[vk] warp grid " << (warpGridOverlay_ ? "on" : "off") << '\n';
}

void VkRenderer::cycleFeedbackAddressMode() {
    feedbackAddressMode_ = (feedbackAddressMode_ + 1) % 3;
    constexpr const char* names[] = {"black border", "clamp to edge", "repeat"};
    std::cerr << "[vk] UV address: " << names[feedbackAddressMode_] << '\n';
}

void VkRenderer::cycleUvDiagnosticMode() {
    static constexpr const char* modes[] = {
        "off (normal feedback)", "base UV", "global UV", "final UV",
        "mesh delta", "final out-of-range overlay"
    };
    uvDiagnosticMode_ = (uvDiagnosticMode_ + 1) % 6;
    std::cerr << "[warp-uv] view: " << modes[uvDiagnosticMode_] << '\n';
}

void VkRenderer::toggleUvCpuDiagnostics() {
    uvCpuDiagnostics_ = !uvCpuDiagnostics_;
    std::cerr << "[warp-uv] effective-uniform CPU diagnostics "
              << (uvCpuDiagnostics_ ? "enabled" : "disabled") << '\n';
}


void VkRenderer::adjustFeedback(float zoomDelta, float rotationDelta, float decayDelta) {
    feedbackZoom_ = std::clamp(feedbackZoom_ + zoomDelta, 0.985f, 1.035f);
    feedbackRotation_ = std::clamp(feedbackRotation_ + rotationDelta, -0.05f, 0.05f);
    feedbackDecay_ = std::clamp(feedbackDecay_ + decayDelta, 0.88f, 0.999f);
}

bool VkRenderer::initializeGpuTiming() {
    if (!gpuTimingRequested_ || context_.device() == VK_NULL_HANDLE) return false;

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(context_.physicalDevice(), &properties);
    std::uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(context_.physicalDevice(), &familyCount, nullptr);
    if (context_.graphicsQueueFamily() >= familyCount || properties.limits.timestampPeriod <= 0.0f)
        return false;
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(context_.physicalDevice(), &familyCount, families.data());
    gpuTimestampValidBits_ = families[context_.graphicsQueueFamily()].timestampValidBits;
    gpuTimestampPeriodNs_ = properties.limits.timestampPeriod;
    if (gpuTimestampValidBits_ == 0) {
        std::cerr << "[perf] GPU timestamps unavailable on this graphics queue\n";
        return false;
    }

    VkQueryPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = kGpuTimingQueryCount;
    for (auto& frame : frames_) {
        if (vkCreateQueryPool(context_.device(), &info, nullptr, &frame.gpuTimestampPool) != VK_SUCCESS) {
            std::cerr << "[perf] could not allocate timestamp queries; CPU FPS remains available\n";
            destroyGpuTiming();
            return false;
        }
    }
    gpuTimingReady_ = true;
    std::cerr << "[perf] GPU timestamps active: " << gpuTimestampValidBits_
              << " valid bits, " << gpuTimestampPeriodNs_ << " ns per tick\n";
    return true;
}

void VkRenderer::destroyGpuTiming() {
    if (context_.device() != VK_NULL_HANDLE) {
        for (auto& frame : frames_) {
            if (frame.gpuTimestampPool != VK_NULL_HANDLE)
                vkDestroyQueryPool(context_.device(), frame.gpuTimestampPool, nullptr);
            frame.gpuTimestampPool = VK_NULL_HANDLE;
            frame.gpuTimestampsPending = false;
        }
    }
    gpuTimingReady_ = false;
    gpuTimestampPeriodNs_ = 0.0f;
    gpuTimestampValidBits_ = 0;
}

void VkRenderer::collectGpuTiming(FrameResources& frame) {
    if (!gpuTimingReady_ || !frame.gpuTimestampsPending) return;
    frame.gpuTimestampsPending = false;
    std::array<std::uint64_t, kGpuTimingQueryCount> ticks{};
    // Fence has already signaled. No WAIT_BIT: this read must never stall rendering.
    if (vkGetQueryPoolResults(context_.device(), frame.gpuTimestampPool,
                              0, kGpuTimingQueryCount, sizeof(ticks), ticks.data(),
                              sizeof(std::uint64_t), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
    const auto times = gpuTimingIntervals(ticks, gpuTimestampValidBits_, gpuTimestampPeriodNs_);
    if (!times.valid) return;
    ++gpuTimingSums_.samples;
    gpuTimingSums_.warpMs += times.warpMs;
    gpuTimingSums_.geometryMs += times.geometryMs;
    gpuTimingSums_.barrierMs += times.barrierMs;
    gpuTimingSums_.compositeMs += times.compositeMs;
    gpuTimingSums_.totalMs += times.totalMs;
}

VkRenderer::GpuTimingAverages VkRenderer::takeGpuTimingAverages() {
    auto averages = gpuTimingSums_;
    gpuTimingSums_ = {};
    if (averages.samples != 0) {
        const double count = static_cast<double>(averages.samples);
        averages.warpMs /= count;
        averages.geometryMs /= count;
        averages.barrierMs /= count;
        averages.compositeMs /= count;
        averages.totalMs /= count;
    }
    return averages;
}

bool VkRenderer::createFrameResources() {
	for (auto& frame : frames_) {
		VkCommandPoolCreateInfo poolInfo{};
		poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
		poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
		poolInfo.queueFamilyIndex = context_.graphicsQueueFamily();

		if (vkCreateCommandPool(context_.device(), &poolInfo, nullptr, &frame.commandPool) != VK_SUCCESS) {
			return false;
		}

		VkCommandBufferAllocateInfo cmdInfo{};
		cmdInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		cmdInfo.commandPool = frame.commandPool;
		cmdInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		cmdInfo.commandBufferCount = 1;

		if (vkAllocateCommandBuffers(context_.device(), &cmdInfo, &frame.commandBuffer) != VK_SUCCESS) {
			return false;
		}

		VkSemaphoreCreateInfo semInfo{};
		semInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

		if (vkCreateSemaphore(context_.device(), &semInfo, nullptr, &frame.imageAvailable) != VK_SUCCESS) {
			return false;
		}

		if (vkCreateSemaphore(context_.device(), &semInfo, nullptr, &frame.renderFinished) != VK_SUCCESS) {
			return false;
		}

		VkFenceCreateInfo fenceInfo{};
		fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

		if (vkCreateFence(context_.device(), &fenceInfo, nullptr, &frame.inFlight) != VK_SUCCESS) {
			return false;
		}
	}

	return true;
}

bool VkRenderer::createShapePipeline() {
	VkShaderModule vertModule = VK_NULL_HANDLE;
	VkShaderModule fragModule = VK_NULL_HANDLE;

	if (!loadShaderWithFallbacks(context_.device(),
				(std::string(MILKDROPVK_SHADER_DIR) + "/shape.vert.spv").c_str(),
				"shaders/shape.vert.spv",
				vertModule)) {
		return false;
	}

	if (!loadShaderWithFallbacks(context_.device(),
				(std::string(MILKDROPVK_SHADER_DIR) + "/shape.frag.spv").c_str(),
				"shaders/shape.frag.spv",
				fragModule)) {
		vkDestroyShaderModule(context_.device(), vertModule, nullptr);
		return false;
	}

	VkPipelineShaderStageCreateInfo vertStage{};
	vertStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	vertStage.stage = VK_SHADER_STAGE_VERTEX_BIT;
	vertStage.module = vertModule;
	vertStage.pName = "main";

	VkPipelineShaderStageCreateInfo fragStage{};
	fragStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	fragStage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	fragStage.module = fragModule;
	fragStage.pName = "main";

	VkPipelineShaderStageCreateInfo stages[] = {vertStage, fragStage};

	VkVertexInputBindingDescription binding{};
	binding.binding = 0;
	binding.stride = sizeof(GpuShapeVertex);
	binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

	std::array<VkVertexInputAttributeDescription, 4> attrs{};
	attrs[0].location = 0;
	attrs[0].binding = 0;
	attrs[0].format = VK_FORMAT_R32G32_SFLOAT;
	attrs[0].offset = offsetof(GpuShapeVertex, pos);

	attrs[1].location = 1;
	attrs[1].binding = 0;
	attrs[1].format = VK_FORMAT_R32G32B32A32_SFLOAT;
	attrs[1].offset = offsetof(GpuShapeVertex, color);

    attrs[2] = {2, 0, VK_FORMAT_R32G32_SFLOAT,
                static_cast<std::uint32_t>(offsetof(GpuShapeVertex, uv))};
    attrs[3] = {3, 0, VK_FORMAT_R32_SFLOAT,
                static_cast<std::uint32_t>(offsetof(GpuShapeVertex, textured))};

	VkPipelineVertexInputStateCreateInfo vertexInput{};
	vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vertexInput.vertexBindingDescriptionCount = 1;
	vertexInput.pVertexBindingDescriptions = &binding;
	vertexInput.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(attrs.size());
	vertexInput.pVertexAttributeDescriptions = attrs.data();

	VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
	inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

	VkPipelineViewportStateCreateInfo viewportState{};
	viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewportState.viewportCount = 1;
	viewportState.scissorCount = 1;

	VkPipelineRasterizationStateCreateInfo raster{};
	raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	raster.polygonMode = VK_POLYGON_MODE_FILL;
	raster.lineWidth = 1.0f;
	raster.cullMode = VK_CULL_MODE_NONE;
	raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;

	VkPipelineMultisampleStateCreateInfo multisample{};
	multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	VkPipelineColorBlendAttachmentState colorBlendAttachment{};
	colorBlendAttachment.blendEnable = VK_TRUE;
	colorBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
	colorBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	colorBlendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
	colorBlendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
	colorBlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	colorBlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
	colorBlendAttachment.colorWriteMask =
		VK_COLOR_COMPONENT_R_BIT |
		VK_COLOR_COMPONENT_G_BIT |
		VK_COLOR_COMPONENT_B_BIT |
		VK_COLOR_COMPONENT_A_BIT;

	VkPipelineColorBlendStateCreateInfo colorBlend{};
	colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	colorBlend.attachmentCount = 1;
	colorBlend.pAttachments = &colorBlendAttachment;

	std::array<VkDynamicState, 2> dynamicStates = {
		VK_DYNAMIC_STATE_VIEWPORT,
		VK_DYNAMIC_STATE_SCISSOR
	};

	VkPipelineDynamicStateCreateInfo dynamicState{};
	dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dynamicState.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
	dynamicState.pDynamicStates = dynamicStates.data();

	VkGraphicsPipelineCreateInfo pipelineInfo{};
	pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	pipelineInfo.stageCount = 2;
	pipelineInfo.pStages = stages;
	pipelineInfo.pVertexInputState = &vertexInput;
	pipelineInfo.pInputAssemblyState = &inputAssembly;
	pipelineInfo.pViewportState = &viewportState;
	pipelineInfo.pRasterizationState = &raster;
	pipelineInfo.pMultisampleState = &multisample;
	pipelineInfo.pColorBlendState = &colorBlend;
	pipelineInfo.pDynamicState = &dynamicState;
	pipelineInfo.layout = pipelineLayout_;
	pipelineInfo.renderPass = feedbackRenderPass_;
	pipelineInfo.subpass = 0;

    const bool alphaOk = vkCreateGraphicsPipelines(
        context_.device(), pipelineCache_.handle(), 1,
        &pipelineInfo, nullptr, &shapePipeline_) == VK_SUCCESS;
    // Additive shapes preserve other drawing by adding source * alpha.
    colorBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    colorBlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    const bool addOk = alphaOk && vkCreateGraphicsPipelines(
        context_.device(), pipelineCache_.handle(), 1,
        &pipelineInfo, nullptr, &shapeAdditivePipeline_) == VK_SUCCESS;
    vkDestroyShaderModule(context_.device(), vertModule, nullptr);
    vkDestroyShaderModule(context_.device(), fragModule, nullptr);
    if (!alphaOk || !addOk) destroyShapePipeline();
    return alphaOk && addOk;
}

void VkRenderer::destroyShapePipeline() {
    if (shapeAdditivePipeline_ != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE) {
        vkDestroyPipeline(context_.device(), shapeAdditivePipeline_, nullptr);
        shapeAdditivePipeline_ = VK_NULL_HANDLE;
    }
	if (shapePipeline_ != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE) {
		vkDestroyPipeline(context_.device(), shapePipeline_, nullptr);
		shapePipeline_ = VK_NULL_HANDLE;
	}
}

void VkRenderer::destroyFrameResources() {
	if (context_.device() == VK_NULL_HANDLE) {
		for (auto& frame : frames_) {
			frame = {};
		}
		return;
	}

	for (auto& frame : frames_) {
		if (frame.commandBuffer != VK_NULL_HANDLE && frame.commandPool != VK_NULL_HANDLE) {
			vkFreeCommandBuffers(context_.device(), frame.commandPool, 1, &frame.commandBuffer);
			frame.commandBuffer = VK_NULL_HANDLE;
		}

		if (frame.commandPool != VK_NULL_HANDLE) {
			vkDestroyCommandPool(context_.device(), frame.commandPool, nullptr);
			frame.commandPool = VK_NULL_HANDLE;
		}

		if (frame.imageAvailable != VK_NULL_HANDLE) {
			vkDestroySemaphore(context_.device(), frame.imageAvailable, nullptr);
			frame.imageAvailable = VK_NULL_HANDLE;
		}

		if (frame.renderFinished != VK_NULL_HANDLE) {
			vkDestroySemaphore(context_.device(), frame.renderFinished, nullptr);
			frame.renderFinished = VK_NULL_HANDLE;
		}

		if (frame.inFlight != VK_NULL_HANDLE) {
			vkDestroyFence(context_.device(), frame.inFlight, nullptr);
			frame.inFlight = VK_NULL_HANDLE;
		}
	}
}

bool VkRenderer::createUniformResources() {
	for (auto& frame : frames_) {
		if (!createBuffer(sizeof(GlobalUniforms),
					VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
					VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
					frame.uniformBuffer,
					frame.uniformBufferMemory)) {
			return false;
		}

		if (vkMapMemory(context_.device(),
					frame.uniformBufferMemory,
					0,
					sizeof(GlobalUniforms),
					0,
					&frame.uniformMapped) != VK_SUCCESS) {
			return false;
		}
	}

	return true;
}

void VkRenderer::destroyUniformResources() {
	if (context_.device() == VK_NULL_HANDLE) {
		return;
	}

	for (auto& frame : frames_) {
		if (frame.uniformMapped) {
			vkUnmapMemory(context_.device(), frame.uniformBufferMemory);
			frame.uniformMapped = nullptr;
		}

		if (frame.uniformBuffer != VK_NULL_HANDLE) {
			vkDestroyBuffer(context_.device(), frame.uniformBuffer, nullptr);
			frame.uniformBuffer = VK_NULL_HANDLE;
		}

		if (frame.uniformBufferMemory != VK_NULL_HANDLE) {
			vkFreeMemory(context_.device(), frame.uniformBufferMemory, nullptr);
			frame.uniformBufferMemory = VK_NULL_HANDLE;
		}
	}
}

bool VkRenderer::updateUniforms(const FrameInfo& frame) {
	auto& fr = frames_[currentFrameSlot_];
	if (!fr.uniformMapped) {
		return false;
	}

	GlobalUniforms ubo{};
	ubo.time = static_cast<float>(frame.timeSeconds);
	ubo.resolution[0] = static_cast<float>(frame.width);
	ubo.resolution[1] = static_cast<float>(frame.height);
    ubo.audio[0] = std::clamp(audioBass_ * 5.0f, 0.0f, 1.0f);
    ubo.audio[1] = std::clamp(audioMids_ * 5.0f, 0.0f, 1.0f);
    ubo.audio[2] = std::clamp(audioTreble_ * 5.0f, 0.0f, 1.0f);
    ubo.audio[3] = (ubo.audio[0] + ubo.audio[1] + ubo.audio[2]) / 3.0f;
    ubo.shaderTiming[0] = frame.fps;
    ubo.shaderTiming[1] = static_cast<float>(frame.frameIndex);
    // Reserved UBO components: the optional final-display transfer function.
    // No shader input or recursive feedback color is changed by this setting.
    ubo.shaderTiming[2] = static_cast<float>(swapchain_.presentationColorMode());
    ubo.shaderTiming[3] = hdrPaperWhiteNits_;
    for (int b = 0; b < 4; ++b) {
        ubo.shaderAudio[b] = shaderAudio_[b];
        ubo.shaderAudioAtt[b] = shaderAudioAtt_[b];
    }
    for (std::size_t i = 0; i < shaderQRegisters_.size(); ++i)
        ubo.shaderQ[i / 4][i % 4] = shaderQRegisters_[i];
    ubo.shaderPreset[0] = shaderInputs_.time;
    ubo.shaderPreset[1] = shaderInputs_.progress;
    for (unsigned i=0; i<4; ++i) ubo.shaderRandPreset[i] = shaderInputs_.random[i];
    for (unsigned m=0; m<24; ++m)
        for (unsigned r=0; r<4; ++r)
            for (unsigned c=0; c<4; ++c)
                ubo.shaderRotations[m][r][c] = shaderInputs_.rotations[m][r][c];
    const auto hue = milkdrop_shader::hueCorners(frame.timeSeconds);
    for (unsigned i=0; i<4; ++i)
        for (unsigned c=0; c<4; ++c) ubo.shaderHueCorners[i][c] = hue[i][c];
    if (presetFeedbackActive_) {
        const auto ranges = milkdrop_shader::blur::nestedRanges(
            {presetFeedback_.blur1Min, presetFeedback_.blur1Max},
            {presetFeedback_.blur2Min, presetFeedback_.blur2Max},
            {presetFeedback_.blur3Min, presetFeedback_.blur3Max});
        ubo.blurRanges12[0] = ranges.level1.min;
        ubo.blurRanges12[1] = ranges.level1.max;
        ubo.blurRanges12[2] = ranges.level2.min;
        ubo.blurRanges12[3] = ranges.level2.max;
        ubo.blurRanges3Edge[0] = ranges.level3.min;
        ubo.blurRanges3Edge[1] = ranges.level3.max;
        ubo.blurRanges3Edge[2] = std::clamp(presetFeedback_.blur1EdgeDarken, 0.f, 1.f);
    }
    // Keep the encoder and programmable GetBlur decoder on the same values
    // even when per-frame EEL changes a range between successive frames.
    fr.blurRanges[0][0] = ubo.blurRanges12[0];
    fr.blurRanges[0][1] = ubo.blurRanges12[1];
    fr.blurRanges[1][0] = ubo.blurRanges12[2];
    fr.blurRanges[1][1] = ubo.blurRanges12[3];
    fr.blurRanges[2][0] = ubo.blurRanges3Edge[0];
    fr.blurRanges[2][1] = ubo.blurRanges3Edge[1];
    fr.blurEdgeDarken = ubo.blurRanges3Edge[2];
    // feedback.w selects the demo-only procedural seed. MilkDrop presets
    // must not have unrelated color injected into recursive feedback.
    ubo.feedback[3] = presetFeedbackActive_ ? 1.0f : 0.0f;
    // Keep Q/E, A/D and Z/X useful even when a preset is loaded: manual
    // adjustments are offsets from the original demo defaults.
    if (presetFeedbackActive_) {
        ubo.feedback[0] = std::clamp(presetFeedback_.zoom + feedbackZoom_ - 1.004f, 0.1f, 10.0f);
        ubo.feedback[1] = presetFeedback_.rot + feedbackRotation_ - 0.002f;
        ubo.feedback[2] = std::clamp(presetFeedback_.decay + feedbackDecay_ - 0.975f, 0.0f, 0.9999f);
        ubo.motion[0] = presetFeedback_.dx;
        ubo.motion[1] = presetFeedback_.dy;
        ubo.motion[2] = presetFeedback_.cx;
        ubo.motion[3] = presetFeedback_.cy;
        ubo.style[0] = presetFeedback_.sx;
        ubo.style[1] = presetFeedback_.sy;
        ubo.style[2] = presetFeedback_.warp;
        ubo.warpParams[0] = presetFeedback_.zoomExponent;
        ubo.warpParams[1] = presetFeedback_.warpScale;
        ubo.warpParams[2] = presetFeedback_.warpAnimSpeed;
    } else {
        ubo.feedback[0] = feedbackZoom_;
        ubo.feedback[1] = feedbackRotation_;
        ubo.feedback[2] = feedbackDecay_;
    }
    ubo.meshDebug[0] = static_cast<float>(warpGridCols_);
    ubo.meshDebug[1] = static_cast<float>(warpGridRows_);
    ubo.meshDebug[2] = warpGridOverlay_ && (gpuMeshActive_ || !pendingWarpMesh_.empty()) ? 1.0f : 0.0f;
    // A loaded .milk preset owns its texture-address mode; otherwise retain
    // the original interactive diagnostic setting (W cycles three modes).
    const unsigned addressMode = presetFeedbackActive_
        ? (presetFeedback_.texWrap ? 2u : 0u) : feedbackAddressMode_;
    ubo.meshDebug[3] = static_cast<float>(addressMode);
    ubo.uvDiagnostic[0] = static_cast<float>(uvDiagnosticMode_);
    // The final composite pass must not feed presentation effects back into
    // the next frame. uvDiagnostic.y is reserved for bInvert, not a UV mode.
    ubo.uvDiagnostic[1] = presetFeedbackActive_ && presetFeedback_.invert ? 1.0f : 0.0f;
    // fGammaAdj is a presentation-only additive brightness setting.
    // No preset means neutral display, preserving the original demo output.
    ubo.uvDiagnostic[2] = presetFeedbackActive_ ? presetFeedback_.gamma : 1.0f;
    // Three classic nonlinear composite operations use the last unused
    // std140 float slot as a lossless integer flag mask (values 0..7).
    ubo.uvDiagnostic[3] = presetFeedbackActive_
        ? static_cast<float>(classic_composite::flags(presetFeedback_)) : 0.0f;
    // Sample the completed current feedback image a second time during the
    // final composite; no extra FBO or texture copy is necessary.
    if (presetFeedbackActive_) {
        ubo.echoParams[0] = presetFeedback_.videoEchoAlpha;
        ubo.echoParams[1] = presetFeedback_.videoEchoZoom;
        ubo.echoParams[2] = static_cast<float>(presetFeedback_.videoEchoOrientation);
        ubo.echoParams[3] = presetFeedback_.classicHueAmount;
    }
    if (uvCpuDiagnostics_ && frame.frameIndex % 120 == 0) {
        reportEffectiveUvMapping(ubo);
    }

	std::memcpy(fr.uniformMapped, &ubo, sizeof(ubo));
	return true;
}

void VkRenderer::reportEffectiveUvMapping(const GlobalUniforms& ubo) const {
    if (gpuMeshActive_) {
        std::cerr << "[warp-uv] GPU vertex grid active; exact final mapping "
                  << "is evaluated on the GPU. Use N=5 for out-of-range UVs "
                  << "or enable CPU reference sampling with H.\n";
        return;
    }
    // Evaluate the actual uniform warp sent to the shader, NOT the unadjusted
    // preset-only baseline used by PresetScript::buildWarpMesh().
    const unsigned cols = std::clamp(warpGridCols_, 2u, 128u);
    const unsigned rows = std::clamp(warpGridRows_, 2u, 96u);
    const auto width = std::size_t(cols) + 1;
    const auto height = std::size_t(rows) + 1;
    const bool meshActive = pendingWarpMesh_.size() == std::size_t(cols) * rows * 6;
    std::vector<WarpUvPoint> offsets(width * height);
    if (meshActive) {
        for (unsigned j = 0; j < rows; ++j) {
            for (unsigned i = 0; i < cols; ++i) {
                const auto* v = &pendingWarpMesh_[(std::size_t(j)*cols + i)*6];
                offsets[std::size_t(j)*width+i] = {v[0].du, v[0].dv};
                offsets[std::size_t(j)*width+i+1] = {v[1].du, v[1].dv};
                offsets[std::size_t(j+1)*width+i] = {v[2].du, v[2].dv};
                offsets[std::size_t(j+1)*width+i+1] = {v[5].du, v[5].dv};
            }
        }
    }
    WarpUvParameters params{};
    params.time = ubo.time;
    params.zoom = ubo.feedback[0];
    params.rotation = ubo.feedback[1];
    params.dx = ubo.motion[0]; params.dy = ubo.motion[1];
    params.cx = ubo.motion[2]; params.cy = ubo.motion[3];
    params.sx = ubo.style[0]; params.sy = ubo.style[1];
    params.warp = ubo.style[2];
    params.preset = ubo.feedback[3] > 0.5f;
    params.zoomExponent = ubo.warpParams[0]; params.warpScale = ubo.warpParams[1];
    params.warpAnimSpeed = ubo.warpParams[2];
    const auto aspect = warpAspect(ubo.resolution[0],ubo.resolution[1]);
    params.aspectX = aspect.u; params.aspectY = aspect.v;
    params.audioBass = ubo.audio[0]; params.audioMid = ubo.audio[1];
    std::vector<WarpUvPoint> finalCoords(width * height);
    std::size_t outsideGlobal = 0, outsideFinal = 0;
    double maximumDelta = 0.0;
    for (unsigned j = 0; j <= rows; ++j) {
        for (unsigned i = 0; i <= cols; ++i) {
            const auto idx = std::size_t(j)*width+i;
            const auto stages = warpUvStages({double(i)/cols, double(j)/rows}, offsets[idx], params);
            if (warpUvOutside(stages.global)) ++outsideGlobal;
            if (warpUvOutside(stages.finalUv)) ++outsideFinal;
            maximumDelta = std::max(maximumDelta, std::hypot(offsets[idx].u, offsets[idx].v));
            finalCoords[idx] = stages.finalUv;
        }
    }
    std::size_t reversed = 0, degenerate = 0;
    const auto inspect = [&](WarpUvPoint a, WarpUvPoint b, WarpUvPoint c) {
        const double area = warpUvTriangleArea(a,b,c);
        if (!std::isfinite(area) || std::fabs(area) <= 1e-9) ++degenerate;
        else if (area < 0.0) ++reversed;
    };
    for (unsigned j = 0; j < rows; ++j) {
        for (unsigned i = 0; i < cols; ++i) {
            const auto a = finalCoords[std::size_t(j)*width+i];
            const auto b = finalCoords[std::size_t(j)*width+i+1];
            const auto c = finalCoords[std::size_t(j+1)*width+i];
            const auto d = finalCoords[std::size_t(j+1)*width+i+1];
            inspect(a,b,c);
            inspect(c,b,d);
        }
    }
    std::cerr << "[warp-uv] nodes=" << width*height << " mesh=" << (meshActive ? "on" : "off")
              << " globalOutside=" << outsideGlobal
              << " finalOutside=" << outsideFinal
              << " reversed=" << reversed << " degenerate=" << degenerate
              << " maxDelta=" << maximumDelta << '\n';
}

bool VkRenderer::createWaveResources() {
	const VkDeviceSize size = sizeof(GpuWaveVertex) * kMaxWaveVertexCount;

	for (auto& frame : frames_) {
		if (!createBuffer(size,
					VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
					VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
					frame.waveBuffer,
					frame.waveBufferMemory)) {
			return false;
		}

		if (vkMapMemory(context_.device(),
					frame.waveBufferMemory,
					0,
					size,
					0,
					&frame.waveMapped) != VK_SUCCESS) {
			return false;
		}
	}

	return true;
}

void VkRenderer::destroyWaveResources() {
	if (context_.device() == VK_NULL_HANDLE) {
		return;
	}

	for (auto& frame : frames_) {
		if (frame.waveMapped) {
			vkUnmapMemory(context_.device(), frame.waveBufferMemory);
			frame.waveMapped = nullptr;
		}

		if (frame.waveBuffer != VK_NULL_HANDLE) {
			vkDestroyBuffer(context_.device(), frame.waveBuffer, nullptr);
			frame.waveBuffer = VK_NULL_HANDLE;
		}

		if (frame.waveBufferMemory != VK_NULL_HANDLE) {
			vkFreeMemory(context_.device(), frame.waveBufferMemory, nullptr);
			frame.waveBufferMemory = VK_NULL_HANDLE;
		}

		frame.waveVertexCount = 0;
        frame.waveSecondStripStart = 0;
        frame.waveNativeCount = 0;
	}
}

bool VkRenderer::updateWaveBuffer(const FrameInfo& /*frame*/) {
    auto& fr = frames_[currentFrameSlot_];
    if (!fr.waveMapped) return false;
    auto* out = static_cast<GpuWaveVertex*>(fr.waveMapped);
    customWaveRanges_.clear();
    std::uint32_t count = 0;
    const auto upload = [&](const std::vector<WaveVertex>& vertices) {
        const std::uint32_t first = count;
        const std::uint32_t available = kMaxWaveVertexCount - count;
        const std::uint32_t n = static_cast<std::uint32_t>(
            std::min<std::size_t>(vertices.size(), available));
        for (std::uint32_t i = 0; i < n; ++i) {
            const auto& v = vertices[i];
            out[count+i].pos[0] = v.x; out[count+i].pos[1] = v.y;
            out[count+i].color[0] = v.r; out[count+i].color[1] = v.g;
            out[count+i].color[2] = v.b; out[count+i].color[3] = v.a;
        }
        count += n;
        return std::pair{first,n};
    };
    const auto native = upload(pendingWaves_);
    fr.waveNativeCount = native.second;
    fr.waveSecondStripStart = pendingWaveSecondStripStart_ < native.second ?
        pendingWaveSecondStripStart_ : 0;
    for (const auto& wave : pendingCustomWaves_) {
        const auto [first,n] = upload(wave.vertices);
        if (n > (wave.dots ? 0u : 1u))
            customWaveRanges_.push_back({first,n,wave.dots,wave.additive,wave.thick});
    }
    fr.waveVertexCount = count;
    return true;
}

bool VkRenderer::recreateSwapchain(std::uint32_t width, std::uint32_t height) {
    if (context_.device() == VK_NULL_HANDLE || width == 0 || height == 0) return false;
    vkDeviceWaitIdle(context_.device());
    for (auto& frame : frames_) {
        collectBlurProbe(frame);
        collectPresentProbe(frame);
    }

    destroyPresetPixelPipelines();
    destroyCompositePipeline();
    destroyShapePipeline();
    destroyWavePipeline();
    destroyGraphicsPipeline();
    destroyFramebuffers();
    destroyBlurProbeResources();
    destroyPresentProbeResources();
    destroyBlurComputeResources();
    destroyBlurTargets();
    destroyFeedbackTargets();
    destroyFeedbackRenderPass();
    destroyRenderPass();

    if (!swapchain_.recreate(context_, width, height)) return false;
    if (!createRenderPass() || !createFeedbackRenderPass()) return false;
    if (!createFramebuffers() || !createFeedbackTargets() || !createBlurTargets()) return false;
    if (blurComputePipeline_ == VK_NULL_HANDLE && blurAvailable_)
        if (!createBlurComputeResources()) return false;
    createBlurProbeResources();
    createPresentProbeResources();
    if (!createGraphicsPipeline() || !createWavePipeline() ||
        !createShapePipeline() || !createCompositePipeline()) return false;
    if (!gpuMeshSpirvPath_.empty() &&
        !createGpuMeshPipelines(gpuMeshSpirvPath_)) {
        std::cerr << "[mesh] GPU pipelines could not be recreated after resize\n";
        gpuMeshSource_.clear();
    }
    restorePresetPixelPipelines();
    feedbackReadIndex_ = 0;
    return true;
}

bool VkRenderer::createRenderPass() {
	VkAttachmentDescription colorAttachment{};
	colorAttachment.format = swapchain_.imageFormat();
	colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
	colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	colorAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

	VkAttachmentReference colorRef{};
	colorRef.attachment = 0;
	colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

	VkSubpassDescription subpass{};
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = 1;
	subpass.pColorAttachments = &colorRef;

	VkSubpassDependency dependency{};
	dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
	dependency.dstSubpass = 0;
	dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

	VkRenderPassCreateInfo rpInfo{};
	rpInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	rpInfo.attachmentCount = 1;
	rpInfo.pAttachments = &colorAttachment;
	rpInfo.subpassCount = 1;
	rpInfo.pSubpasses = &subpass;
	rpInfo.dependencyCount = 1;
	rpInfo.pDependencies = &dependency;

	return vkCreateRenderPass(context_.device(), &rpInfo, nullptr, &renderPass_) == VK_SUCCESS;
}

void VkRenderer::destroyRenderPass() {
	if (renderPass_ != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE) {
		vkDestroyRenderPass(context_.device(), renderPass_, nullptr);
		renderPass_ = VK_NULL_HANDLE;
	}
}

bool VkRenderer::createFeedbackRenderPass() {
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(context_.physicalDevice(), feedbackFormat_, &properties);
    const VkFormatFeatureFlags required = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if ((properties.optimalTilingFeatures & required) != required) {
        std::cerr << "[vk] feedback format cannot be sampled and blended\n";
        return false;
    }

    VkAttachmentDescription attachment{};
    attachment.format = feedbackFormat_;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    attachment.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &ref;

    std::array<VkSubpassDependency, 2> dependencies{};
    dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[0].dstSubpass = 0;
    // Neighboring submissions may sample either ping-pong image in graphics
    // or compute, or have written it earlier. LOAD also reads the attachment.
    // Full-image dependencies are required because warp samples arbitrary UVs.
    dependencies[0].srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    dependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[0].srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    dependencies[1].srcSubpass = 0;
    dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[1].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;

    VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    info.attachmentCount = 1;
    info.pAttachments = &attachment;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = static_cast<std::uint32_t>(dependencies.size());
    info.pDependencies = dependencies.data();
    if (vkCreateRenderPass(context_.device(), &info, nullptr, &feedbackRenderPass_) != VK_SUCCESS)
        return false;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    return vkCreateRenderPass(context_.device(), &info, nullptr, &motionRenderPass_) == VK_SUCCESS;
}

void VkRenderer::destroyFeedbackRenderPass() {
    if (context_.device() != VK_NULL_HANDLE && feedbackRenderPass_ != VK_NULL_HANDLE) {
        vkDestroyRenderPass(context_.device(), feedbackRenderPass_, nullptr);
    }
    feedbackRenderPass_ = VK_NULL_HANDLE;
    if (context_.device() != VK_NULL_HANDLE && motionRenderPass_ != VK_NULL_HANDLE)
        vkDestroyRenderPass(context_.device(), motionRenderPass_, nullptr);
    motionRenderPass_ = VK_NULL_HANDLE;
}

bool VkRenderer::createFeedbackTargets() {
    const VkExtent2D extent = swapchain_.extent();
    if (extent.width == 0 || extent.height == 0) return false;
    for (auto& target : feedbackTargets_) {
        VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = feedbackFormat_;
        imageInfo.extent = {extent.width, extent.height, 1};
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                          VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                          VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateImage(context_.device(), &imageInfo, nullptr, &target.image) != VK_SUCCESS)
            return false;
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(context_.device(), target.image, &requirements);
        const auto type = findMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (type == UINT32_MAX) return false;
        VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocate.allocationSize = requirements.size;
        allocate.memoryTypeIndex = type;
        if (vkAllocateMemory(context_.device(), &allocate, nullptr, &target.memory) != VK_SUCCESS)
            return false;
        if (vkBindImageMemory(context_.device(), target.image, target.memory, 0) != VK_SUCCESS)
            return false;

        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = target.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = feedbackFormat_;
        view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view.subresourceRange.levelCount = 1;
        view.subresourceRange.layerCount = 1;
        if (vkCreateImageView(context_.device(), &view, nullptr, &target.view) != VK_SUCCESS)
            return false;

        VkFramebufferCreateInfo framebuffer{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        framebuffer.renderPass = feedbackRenderPass_;
        framebuffer.attachmentCount = 1;
        framebuffer.pAttachments = &target.view;
        framebuffer.width = extent.width;
        framebuffer.height = extent.height;
        framebuffer.layers = 1;
        if (vkCreateFramebuffer(context_.device(), &framebuffer, nullptr,
                                &target.framebuffer) != VK_SUCCESS) return false;
    }

    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = VK_FILTER_LINEAR;
    sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    sampler.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
    sampler.maxLod = 0.0f;
    if (vkCreateSampler(context_.device(), &sampler, nullptr, &feedbackSampler_) != VK_SUCCESS)
        return false;
    sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    if (vkCreateSampler(context_.device(), &sampler, nullptr, &feedbackRepeatSampler_) != VK_SUCCESS)
        return false;

    feedbackReadIndex_ = 0;
    feedbackHasFrame_ = false;
    return initializeFeedbackImages();
}

void VkRenderer::destroyFeedbackTargets() {
    if (context_.device() == VK_NULL_HANDLE) {
        feedbackTargets_ = {};
        feedbackSampler_ = VK_NULL_HANDLE;
        feedbackRepeatSampler_ = VK_NULL_HANDLE;
        return;
    }
    if (feedbackRepeatSampler_ != VK_NULL_HANDLE)
        vkDestroySampler(context_.device(), feedbackRepeatSampler_, nullptr);
    feedbackRepeatSampler_ = VK_NULL_HANDLE;
    if (feedbackSampler_ != VK_NULL_HANDLE)
        vkDestroySampler(context_.device(), feedbackSampler_, nullptr);
    feedbackSampler_ = VK_NULL_HANDLE;
    for (auto& target : feedbackTargets_) {
        if (target.framebuffer != VK_NULL_HANDLE)
            vkDestroyFramebuffer(context_.device(), target.framebuffer, nullptr);
        if (target.view != VK_NULL_HANDLE)
            vkDestroyImageView(context_.device(), target.view, nullptr);
        if (target.image != VK_NULL_HANDLE)
            vkDestroyImage(context_.device(), target.image, nullptr);
        if (target.memory != VK_NULL_HANDLE)
            vkFreeMemory(context_.device(), target.memory, nullptr);
        target = {};
    }
}

// Stage 17: optional capture of the FINAL composite presentation image.
// This is separate from the packed blur probe and never modifies feedback.
void VkRenderer::configurePresentProbe() {
    presentProbeEnabled_ = false;
    presentProbeRecorded_ = false;
    const char* selection = std::getenv("MILKDROPVK_PRESENT_CAPTURE");
    if (!selection || !*selection) return;
    if (std::string_view(selection) != "1") {
        std::cerr << "[present-probe] MILKDROPVK_PRESENT_CAPTURE must equal 1\n";
        return;
    }
    presentProbeAtFrame_ = 60;
    if (const char* number = std::getenv("MILKDROPVK_PRESENT_CAPTURE_FRAME")) {
        const std::string_view value(number);
        std::uint64_t parsed = 0;
        const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), parsed);
        if (ec != std::errc{} || end != value.data() + value.size() ||
            parsed == 0 || parsed > 1000000) {
            std::cerr << "[present-probe] invalid MILKDROPVK_PRESENT_CAPTURE_FRAME; use 1..1000000\n";
            return;
        }
        presentProbeAtFrame_ = parsed;
    }
    if (const char* path = std::getenv("MILKDROPVK_PRESENT_CAPTURE_PATH"); path && *path)
        presentProbeOutputPath_ = path;
    else
        presentProbeOutputPath_ = "reports/fidelity/present.ppm";
    presentProbeEnabled_ = true;
    std::cerr << "[present-probe] armed frame=" << presentProbeAtFrame_
              << " path=" << presentProbeOutputPath_ << "\n";
}

namespace {
bool supportedPresentFormat(VkFormat format) {
    return format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_B8G8R8A8_SRGB ||
           format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_R8G8B8A8_SRGB;
}
} // namespace

void VkRenderer::createPresentProbeResources() {
    if (!presentProbeEnabled_ || presentProbeRecorded_) return;
    if (!swapchain_.supportsTransferSource() || !supportedPresentFormat(swapchain_.imageFormat())) {
        std::cerr << "[present-probe] swapchain lacks transfer-source or 8-bit RGBA/BGRA format; disabled\n";
        presentProbeEnabled_ = false;
        return;
    }
    const VkExtent2D extent = swapchain_.extent();
    const VkDeviceSize size = VkDeviceSize(extent.width) * extent.height * 4u;
    if (size == 0) { presentProbeEnabled_ = false; return; }
    for (auto& frame : frames_) {
        if (!createBuffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          frame.presentProbeBuffer, frame.presentProbeMemory) ||
            vkMapMemory(context_.device(), frame.presentProbeMemory, 0, size, 0,
                        &frame.presentProbeMapped) != VK_SUCCESS) {
            std::cerr << "[present-probe] staging allocation failed; disabled\n";
            presentProbeEnabled_ = false;
            destroyPresentProbeResources();
            return;
        }
    }
}

void VkRenderer::destroyPresentProbeResources() {
    if (context_.device() == VK_NULL_HANDLE) return;
    for (auto& frame : frames_) {
        if (frame.presentProbeMapped)
            vkUnmapMemory(context_.device(), frame.presentProbeMemory);
        if (frame.presentProbeBuffer != VK_NULL_HANDLE)
            vkDestroyBuffer(context_.device(), frame.presentProbeBuffer, nullptr);
        if (frame.presentProbeMemory != VK_NULL_HANDLE)
            vkFreeMemory(context_.device(), frame.presentProbeMemory, nullptr);
        frame.presentProbeMapped = nullptr;
        frame.presentProbeBuffer = VK_NULL_HANDLE;
        frame.presentProbeMemory = VK_NULL_HANDLE;
        frame.presentProbePending = false;
    }
}

void VkRenderer::recordPresentProbe(VkCommandBuffer cmd) {
    auto& frame = frames_[currentFrameSlot_];
    if (!presentProbeEnabled_ || presentProbeRecorded_ || !frame.presentProbeMapped ||
        framesSubmitted_ + 1 != presentProbeAtFrame_) return;
    const VkImage image = swapchain_.images()[acquiredImageIndex_];
    const VkExtent2D extent = swapchain_.extent();
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.layerCount = 1;
    barrier.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    VkBufferImageCopy region{};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent = {extent.width, extent.height, 1};
    vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           frame.presentProbeBuffer, 1, &region);
    VkBufferMemoryBarrier toHost{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
    toHost.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toHost.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    toHost.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toHost.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toHost.buffer = frame.presentProbeBuffer;
    toHost.size = VkDeviceSize(extent.width) * extent.height * 4u;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                         0, 0, nullptr, 1, &toHost, 0, nullptr);
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.dstAccessMask = 0;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    frame.presentProbeWidth = extent.width;
    frame.presentProbeHeight = extent.height;
    frame.presentProbeFrame = framesSubmitted_ + 1;
    frame.presentProbePending = true;
    presentProbeRecorded_ = true;
}

void VkRenderer::collectPresentProbe(FrameResources& frame) {
    if (!frame.presentProbePending) return;
    frame.presentProbePending = false;
    const auto w = frame.presentProbeWidth, h = frame.presentProbeHeight;
    const auto* source = static_cast<const std::uint8_t*>(frame.presentProbeMapped);
    const auto size = static_cast<std::size_t>(w) * h * 4u;
    const auto format = swapchain_.imageFormat();
    const auto order = (format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_B8G8R8A8_SRGB)
        ? present_gpu_probe::PixelOrder::Bgra : present_gpu_probe::PixelOrder::Rgba;
    std::vector<std::uint8_t> rgba;
    if (!present_gpu_probe::extractRgba(source, size, w, h, order, rgba)) {
        std::cerr << "[present-probe] invalid GPU readback\n";
        return;
    }
    const auto stats = blur_gpu_probe::summarize(rgba.data(), rgba.size(), w, h);
    if (!stats.valid) return;
    const std::filesystem::path path(presentProbeOutputPath_);
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        std::cerr << "[present-probe] cannot write " << path << "\n";
        return;
    }
    stream << "P6\n" << w << ' ' << h << "\n255\n";
    for (std::size_t i = 0; i < stats.pixels; ++i)
        stream.write(reinterpret_cast<const char*>(rgba.data() + i*4u), 3);
    stream.close();
    if (!stream) {
        std::cerr << "[present-probe] incomplete PPM write " << path << "\n";
        return;
    }
    std::cerr << "[present-probe] captured frame=" << frame.presentProbeFrame
              << " size=" << w << "x" << h
              << " RGB_mean_8bit=" << stats.mean[0] << ',' << stats.mean[1] << ',' << stats.mean[2]
              << " nonblack=" << stats.nonBlack << '/' << stats.pixels
              << " FNV64=0x" << std::hex << stats.fnv1a64 << std::dec
              << " path=" << path.string() << "\n";
}

// Stage 10: opt-in GPU readback of a packed blur image, disabled by default.
// Capture one requested frame after the compute pass.
void VkRenderer::configureBlurProbe() {
    blurProbeEnabled_ = false;
    blurProbeRecorded_ = false;
    framesSubmitted_ = 0;
    const char* selection = std::getenv("MILKDROPVK_BLUR_CAPTURE");
    if (!selection || !*selection) return;
    const auto parsed = blur_gpu_probe::parse(selection);
    if (!parsed.valid) {
        std::cerr << "[blur-probe] invalid MILKDROPVK_BLUR_CAPTURE; use warp:1..3 or comp:1..3\n";
        return;
    }
    blurProbeStage_ = parsed.stage;
    blurProbeLevel_ = parsed.level;
    blurProbeAtFrame_ = 60;
    if (const char* number = std::getenv("MILKDROPVK_BLUR_CAPTURE_FRAME")) {
        const std::string_view value(number);
        std::uint64_t candidate = 0;
        const auto [end, error] = std::from_chars(value.data(), value.data()+value.size(), candidate);
        if (error != std::errc{} || end != value.data()+value.size() ||
            candidate == 0 || candidate > 1000000) {
            std::cerr << "[blur-probe] invalid MILKDROPVK_BLUR_CAPTURE_FRAME; use 1..1000000\n";
            return;
        }
        blurProbeAtFrame_ = candidate;
    }
    if (const char* path = std::getenv("MILKDROPVK_BLUR_CAPTURE_PATH"); path && *path)
        blurProbeOutputPath_ = path;
    else
        blurProbeOutputPath_ = "reports/fidelity/blur-" +
            std::string(blurProbeStage_ == 0 ? "warp" : "comp") + "-L" +
            std::to_string(blurProbeLevel_+1) + ".ppm";
    blurProbeEnabled_ = true;
    std::cerr << "[blur-probe] armed " << selection << " frame=" << blurProbeAtFrame_
              << " path=" << blurProbeOutputPath_ << "\n";
}

void VkRenderer::createBlurProbeResources() {
    if (!blurProbeEnabled_ || blurProbeRecorded_ || !blurAvailable_ ||
        blurComputePipeline_ == VK_NULL_HANDLE) return;
    const auto& maxTarget = blurTargets_[0];
    const VkDeviceSize size = static_cast<VkDeviceSize>(maxTarget.extent.width) *
                              maxTarget.extent.height * 4u;
    if (size == 0) return;
    for (auto& frame : frames_) {
        if (!createBuffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          frame.blurProbeBuffer, frame.blurProbeMemory) ||
            vkMapMemory(context_.device(), frame.blurProbeMemory, 0, size, 0,
                        &frame.blurProbeMapped) != VK_SUCCESS) {
            std::cerr << "[blur-probe] CPU staging buffer unavailable; capture disabled\n";
            blurProbeEnabled_ = false;
            destroyBlurProbeResources();
            return;
        }
    }
}

void VkRenderer::destroyBlurProbeResources() {
    if (context_.device() == VK_NULL_HANDLE) return;
    for (auto& frame : frames_) {
        if (frame.blurProbeMapped)
            vkUnmapMemory(context_.device(), frame.blurProbeMemory);
        if (frame.blurProbeBuffer != VK_NULL_HANDLE)
            vkDestroyBuffer(context_.device(), frame.blurProbeBuffer, nullptr);
        if (frame.blurProbeMemory != VK_NULL_HANDLE)
            vkFreeMemory(context_.device(), frame.blurProbeMemory, nullptr);
        frame.blurProbeMapped = nullptr;
        frame.blurProbeBuffer = VK_NULL_HANDLE;
        frame.blurProbeMemory = VK_NULL_HANDLE;
        frame.blurProbePending = false;
    }
}

void VkRenderer::recordBlurProbe(VkCommandBuffer cmd, std::uint32_t stageIndex) {
    auto& frame = frames_[currentFrameSlot_];
    if (!blurProbeEnabled_ || blurProbeRecorded_ || !frame.blurProbeMapped ||
        stageIndex != blurProbeStage_ || framesSubmitted_+1 != blurProbeAtFrame_) return;
    const auto& target = blurTargets_[blurProbeLevel_];
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = target.image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.layerCount = 1;
    barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    VkBufferImageCopy region{};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent = {target.extent.width,target.extent.height,1};
    vkCmdCopyImageToBuffer(cmd, target.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           frame.blurProbeBuffer, 1, &region);
    // Make transfer writes available to the host after this slot's fence.
    VkBufferMemoryBarrier toHost{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
    toHost.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toHost.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    toHost.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toHost.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toHost.buffer = frame.blurProbeBuffer;
    toHost.size = static_cast<VkDeviceSize>(target.extent.width) * target.extent.height * 4u;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                         0, 0, nullptr, 1, &toHost, 0, nullptr);
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &barrier);
    frame.blurProbeWidth = target.extent.width;
    frame.blurProbeHeight = target.extent.height;
    frame.blurProbeFrame = framesSubmitted_+1;
    frame.blurProbePending = true;
    blurProbeRecorded_ = true;
}

void VkRenderer::collectBlurProbe(FrameResources& frame) {
    if (!frame.blurProbePending) return;
    frame.blurProbePending = false;
    const auto w = frame.blurProbeWidth, h = frame.blurProbeHeight;
    const auto size = static_cast<std::size_t>(w) * h * 4u;
    const auto* data = static_cast<const std::uint8_t*>(frame.blurProbeMapped);
    const auto stats = blur_gpu_probe::summarize(data, size, w, h);
    if (!stats.valid) {
        std::cerr << "[blur-probe] invalid GPU readback\n";
        return;
    }
    const std::filesystem::path path(blurProbeOutputPath_);
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        std::cerr << "[blur-probe] cannot write " << path << "\n";
        return;
    }
    stream << "P6\n" << w << ' ' << h << "\n255\n";
    for (std::size_t i = 0; i < stats.pixels; ++i)
        stream.write(reinterpret_cast<const char*>(data + i*4u), 3);
    stream.close();
    if (!stream) {
        std::cerr << "[blur-probe] incomplete PPM write: " << path << "\n";
        return;
    }
    std::cerr << "[blur-probe] captured " << (blurProbeStage_ == 0 ? "warp" : "comp")
              << ":" << (blurProbeLevel_+1) << " frame=" << frame.blurProbeFrame
              << " size=" << w << "x" << h
              << " RGB_mean_8bit=" << stats.mean[0] << "," << stats.mean[1] << "," << stats.mean[2]
              << " nonblack=" << stats.nonBlack << "/" << stats.pixels
              << " FNV64=0x" << std::hex << stats.fnv1a64 << std::dec
              << " path=" << path.string() << "\n";
}

// Stage 9: quarter/eighth/sixteenth RGBA8 range-packed blur images.
// Compute shaders apply edge darkening BEFORE encoding level 1, so the effect
// carries into levels 2 and 3. The images contain normalized/packed values,
// not unencoded feedback colors. Warp reads the retained chain; composite
// sees the once-per-frame refresh from the old feedback canvas.
bool VkRenderer::createBlurTargets() {
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(context_.physicalDevice(), feedbackFormat_, &properties);
    const VkFormatFeatureFlags required = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if ((properties.optimalTilingFeatures & required) != required) {
        std::cerr << "[vk] blur unavailable: RGBA8 storage/linear sampling unsupported; classic fallback\n";
        blurAvailable_ = false;
        return true;
    }
    const auto unavailable = [&]() {
        destroyBlurTargets();
        std::cerr << "[vk] blur image allocation failed; classic shader fallback\n";
        return true;
    };
    {
        auto width = swapchain_.extent().width;
        auto height = swapchain_.extent().height;
        for (std::size_t pass = 0; pass < 6; ++pass) {
            const auto level = pass / 2;
            auto& target = (pass % 2 == 0) ? blurScratch_[level] : blurTargets_[level];
            const auto divisor = (pass % 2 == 0 || pass == 1) ? 2u : 1u;
            width = std::max(1u, width / divisor);
            height = std::max(1u, height / divisor);
            target.extent = {width, height};
            VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            imageInfo.imageType = VK_IMAGE_TYPE_2D;
            imageInfo.format = feedbackFormat_;
            imageInfo.extent = {width,height,1};
            imageInfo.mipLevels = 1;
            imageInfo.arrayLayers = 1;
            imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
            imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
            imageInfo.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                              VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            if (vkCreateImage(context_.device(), &imageInfo, nullptr, &target.image) != VK_SUCCESS)
                return unavailable();
            VkMemoryRequirements requirements{};
            vkGetImageMemoryRequirements(context_.device(), target.image, &requirements);
            const auto type = findMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            if (type == UINT32_MAX) return unavailable();
            VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            alloc.allocationSize = requirements.size;
            alloc.memoryTypeIndex = type;
            if (vkAllocateMemory(context_.device(), &alloc, nullptr, &target.memory) != VK_SUCCESS)
                return unavailable();
            if (vkBindImageMemory(context_.device(), target.image, target.memory, 0) != VK_SUCCESS)
                return unavailable();
            VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            view.image = target.image;
            view.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view.format = feedbackFormat_;
            view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            view.subresourceRange.levelCount = 1;
            view.subresourceRange.layerCount = 1;
            if (vkCreateImageView(context_.device(), &view, nullptr, &target.view) != VK_SUCCESS)
                return unavailable();
        }
    }
    blurPyramidInitialized_ = false;
    blurAvailable_ = true;
    return true;
}

void VkRenderer::destroyBlurTargets() {
    if (context_.device() != VK_NULL_HANDLE) {
        for (auto* images : {&blurTargets_, &blurScratch_}) {
            for (auto& target : *images) {
                if (target.view != VK_NULL_HANDLE)
                    vkDestroyImageView(context_.device(), target.view, nullptr);
                if (target.image != VK_NULL_HANDLE)
                    vkDestroyImage(context_.device(), target.image, nullptr);
                if (target.memory != VK_NULL_HANDLE)
                    vkFreeMemory(context_.device(), target.memory, nullptr);
            }
        }
    }
    blurTargets_ = {};
    blurScratch_ = {};
    blurPyramidInitialized_ = false;
    blurAvailable_ = false;
}

// The two-pass compute shader packs the range before vertical filtering.
// Each level consumes the preceding packed level. Descriptor sets are unique
// per in-flight slot and pass, while image contents persist across slots.
bool VkRenderer::createBlurComputeResources() {
    if (!blurAvailable_) return true;
    const auto failure = [&]() {
        destroyBlurComputeResources();
        destroyBlurTargets();
        std::cerr << "[vk] blur compute unavailable; classic shader fallback\n";
        return true;
    };
    std::array<VkDescriptorSetLayoutBinding, 2> bindings{};
    bindings[0].binding = 0;
    bindings[0].descriptorCount = 1;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[0].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    bindings[1].binding = 1;
    bindings[1].descriptorCount = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    bindings[1].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    VkDescriptorSetLayoutCreateInfo setLayout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setLayout.bindingCount = static_cast<std::uint32_t>(bindings.size());
    setLayout.pBindings = bindings.data();
    if (vkCreateDescriptorSetLayout(context_.device(), &setLayout, nullptr,
                                    &blurComputeLayout_) != VK_SUCCESS) return failure();
    constexpr std::uint32_t setCount = kMaxFramesInFlight * 6;
    std::array<VkDescriptorPoolSize, 2> poolSizes{};
    poolSizes[0] = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, setCount};
    poolSizes[1] = {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, setCount};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = setCount;
    poolInfo.poolSizeCount = static_cast<std::uint32_t>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    if (vkCreateDescriptorPool(context_.device(), &poolInfo, nullptr,
                               &blurComputePool_) != VK_SUCCESS) return failure();
    std::array<VkDescriptorSetLayout, setCount> layouts{};
    layouts.fill(blurComputeLayout_);
    std::array<VkDescriptorSet, setCount> sets{};
    VkDescriptorSetAllocateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    setInfo.descriptorPool = blurComputePool_;
    setInfo.descriptorSetCount = setCount;
    setInfo.pSetLayouts = layouts.data();
    if (vkAllocateDescriptorSets(context_.device(), &setInfo, sets.data()) != VK_SUCCESS)
        return failure();
    for (std::size_t frame = 0; frame < frames_.size(); ++frame)
        for (std::size_t pass = 0; pass < 6; ++pass)
            frames_[frame].blurComputeSets[pass] = sets[frame*6 + pass];

    struct PushConstants { float ranges[4]; float settings[4]; };
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    push.offset = 0;
    push.size = sizeof(PushConstants);
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &blurComputeLayout_;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(context_.device(), &layout, nullptr,
                               &blurComputePipelineLayout_) != VK_SUCCESS) return failure();
    const std::string shaderPath = std::string(MILKDROPVK_SHADER_DIR) + "/blur_pack.comp.spv";
    VkShaderModule module = VK_NULL_HANDLE;
    if (!createShaderModuleFromFile(shaderPath.c_str(), module)) return failure();
    VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    stage.module = module;
    stage.pName = "main";
    VkComputePipelineCreateInfo pipeline{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    pipeline.stage = stage;
    pipeline.layout = blurComputePipelineLayout_;
    const VkResult result = vkCreateComputePipelines(context_.device(), VK_NULL_HANDLE,
                                                      1, &pipeline, nullptr, &blurComputePipeline_);
    vkDestroyShaderModule(context_.device(), module, nullptr);
    if (result != VK_SUCCESS) return failure();
    std::cerr << "[blur] RGBA8 separable blur ready (persistent previous-canvas pyramid)\n";
    return true;
}

void VkRenderer::destroyBlurComputeResources() {
    if (context_.device() != VK_NULL_HANDLE) {
        if (blurComputePipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(context_.device(), blurComputePipeline_, nullptr);
        if (blurComputePipelineLayout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(context_.device(), blurComputePipelineLayout_, nullptr);
        if (blurComputePool_ != VK_NULL_HANDLE)
            vkDestroyDescriptorPool(context_.device(), blurComputePool_, nullptr);
        if (blurComputeLayout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(context_.device(), blurComputeLayout_, nullptr);
    }
    blurComputePipeline_ = VK_NULL_HANDLE;
    blurComputePipelineLayout_ = VK_NULL_HANDLE;
    blurComputePool_ = VK_NULL_HANDLE;
    blurComputeLayout_ = VK_NULL_HANDLE;
    for (auto& frame : frames_) frame.blurComputeSets = {};
}

void VkRenderer::updateBlurComputeDescriptors(std::uint32_t readIndex) {
    if (!blurAvailable_ || blurComputePipeline_ == VK_NULL_HANDLE) return;
    auto& frame = frames_[currentFrameSlot_];
    std::array<VkDescriptorImageInfo, 12> images{};
    std::array<VkWriteDescriptorSet, 12> writes{};
    for (std::size_t pass = 0; pass < 6; ++pass) {
        const auto level = pass / 2;
        const bool horizontal = pass % 2 == 0;
        const auto& target = horizontal ? blurScratch_[level] : blurTargets_[level];
        images[pass*2].sampler = feedbackSampler_;
        images[pass*2].imageView = horizontal
            ? (level == 0 ? feedbackTargets_[readIndex].view : blurTargets_[level-1].view)
            : blurScratch_[level].view;
        images[pass*2].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        images[pass*2+1].imageView = target.view;
        images[pass*2+1].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        for (std::size_t binding = 0; binding < 2; ++binding) {
            auto& write = writes[pass*2 + binding];
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = frame.blurComputeSets[pass];
            write.dstBinding = static_cast<std::uint32_t>(binding);
            write.descriptorCount = 1;
            write.descriptorType = binding == 0 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER
                                                : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            write.pImageInfo = &images[pass*2 + binding];
        }
    }
    vkUpdateDescriptorSets(context_.device(), static_cast<std::uint32_t>(writes.size()),
                           writes.data(), 0, nullptr);
}

// Deterministic initial packed black; descriptors must be valid even before
// the first refresh. Resize recreates the images and resets this state.
void VkRenderer::initializeBlurPyramid(VkCommandBuffer cmd) {
    if (!blurAvailable_ || blurPyramidInitialized_) return;
    const VkClearColorValue black{{0.f, 0.f, 0.f, 1.f}};
    for (const auto* images : {&blurTargets_, &blurScratch_}) {
        for (const auto& target : *images) {
            VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = target.image;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
            vkCmdClearColorImage(cmd, target.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 &black, 1, &barrier.subresourceRange);
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                 0, 0, nullptr, 0, nullptr, 1, &barrier);
        }
    }
}

void VkRenderer::recordBlurPyramid(VkCommandBuffer cmd, VkImage source) {
    if (!blurAvailable_ || blurComputePipeline_ == VK_NULL_HANDLE) return;
    auto& frame = frames_[currentFrameSlot_];
    const auto transition = [&](VkImage image, VkImageLayout oldLayout,
                                VkImageLayout newLayout, VkAccessFlags srcAccess,
                                VkAccessFlags dstAccess, VkPipelineStageFlags srcStage,
                                VkPipelineStageFlags dstStage) {
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.srcAccessMask = srcAccess;
        barrier.dstAccessMask = dstAccess;
        barrier.oldLayout = oldLayout;
        barrier.newLayout = newLayout;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.layerCount = 1;
        vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr,
                             0, nullptr, 1, &barrier);
    };
    // Acquire feedback writes from the previous feedback render pass (or
    // earlier submission) before a compute shader samples them.
    transition(source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT,
               VK_ACCESS_SHADER_READ_BIT,
               VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
               VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, blurComputePipeline_);
    for (std::size_t pass = 0; pass < 6; ++pass) {
        const auto level = pass / 2;
        const bool horizontal = pass % 2 == 0;
        const auto& target = horizontal ? blurScratch_[level] : blurTargets_[level];
        // The previous composite and this frame's warp may both have read
        // this image. Queue order alone is not a memory dependency. Also
        // include optional transfer probes and the first-frame clear.
        transition(target.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_IMAGE_LAYOUT_GENERAL,
                   VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                   VK_ACCESS_SHADER_WRITE_BIT,
                   VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                   VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        const auto& prior = level == 0 ? frame.blurRanges[0] : frame.blurRanges[level-1];
        const auto& current = frame.blurRanges[level];
        struct PushConstants { float ranges[4]; float settings[4]; } push{};
        push.ranges[0] = prior[0];
        push.ranges[1] = prior[1];
        push.ranges[2] = current[0];
        push.ranges[3] = current[1];
        push.settings[0] = level == 0 ? frame.blurEdgeDarken : 0.f;
        push.settings[1] = static_cast<float>(level);
        push.settings[2] = horizontal ? 0.f : 1.f;
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
                                blurComputePipelineLayout_, 0, 1,
                                &frame.blurComputeSets[pass], 0, nullptr);
        vkCmdPushConstants(cmd, blurComputePipelineLayout_, VK_SHADER_STAGE_COMPUTE_BIT,
                           0, sizeof(push), &push);
        vkCmdDispatch(cmd, (target.extent.width + 7u) / 8u,
                      (target.extent.height + 7u) / 8u, 1);
        transition(target.image, VK_IMAGE_LAYOUT_GENERAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                   VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                   VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    }
}

bool VkRenderer::initializeFeedbackImages() {
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolInfo.queueFamilyIndex = context_.graphicsQueueFamily();
    if (vkCreateCommandPool(context_.device(), &poolInfo, nullptr, &pool) != VK_SUCCESS)
        return false;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    alloc.commandPool = pool;
    alloc.commandBufferCount = 1;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    bool ok = vkAllocateCommandBuffers(context_.device(), &alloc, &cmd) == VK_SUCCESS;
    if (ok) {
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        ok = vkBeginCommandBuffer(cmd, &begin) == VK_SUCCESS;
    }
    if (ok) {
        VkImageSubresourceRange range{};
        range.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        range.levelCount = 1;
        range.layerCount = 1;
        const VkClearColorValue black{{0.0f, 0.0f, 0.0f, 1.0f}};
        for (const auto& target : feedbackTargets_) {
            VkImageMemoryBarrier toTransfer{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toTransfer.image = target.image;
            toTransfer.subresourceRange = range;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr,
                                 0, nullptr, 1, &toTransfer);
            vkCmdClearColorImage(cmd, target.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 &black, 1, &range);
            VkImageMemoryBarrier toShader{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            toShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            toShader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            toShader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            toShader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            toShader.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toShader.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toShader.image = target.image;
            toShader.subresourceRange = range;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr,
                                 0, nullptr, 1, &toShader);
        }
        ok = vkEndCommandBuffer(cmd) == VK_SUCCESS;
    }
    if (ok) {
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        ok = vkQueueSubmit(context_.graphicsQueue(), 1, &submit, VK_NULL_HANDLE) == VK_SUCCESS;
        if (ok) ok = vkQueueWaitIdle(context_.graphicsQueue()) == VK_SUCCESS;
    }
    vkDestroyCommandPool(context_.device(), pool, nullptr);
    return ok;
}

void VkRenderer::destroyExternalImage(ExternalImage& image) {
    const auto device = context_.device();
    if (image.sampler) vkDestroySampler(device, image.sampler, nullptr);
    if (image.view) vkDestroyImageView(device, image.view, nullptr);
    if (image.image) vkDestroyImage(device, image.image, nullptr);
    if (image.memory) vkFreeMemory(device, image.memory, nullptr);
    image = {};
}

void VkRenderer::destroyExternalImages() {
    for (auto& stage : externalImages_) {
        for (auto& image : stage) destroyExternalImage(image);
        stage.clear();
    }
}

bool VkRenderer::uploadExternalImage(ExternalImage& out, const std::filesystem::path& path,
                                     bool point, bool clamp, bool volume) {
    using namespace milkdrop_shader;
    const auto extension = lowerTextureName(path.extension().string());
    std::error_code ec;
    if (std::filesystem::file_size(path, ec) > 64u * 1024u * 1024u || ec) return false;
    DdsTexture decoded;
    if (extension == ".dds") {
        const auto file = readBinaryFile(path.c_str());
        std::string error;
        if (!decodeDds(std::span(reinterpret_cast<const uint8_t*>(file.data()),file.size()), decoded, error)) {
            std::cerr << "[texture] " << path << ": " << error << '\n'; return false;
        }
        if (decoded.volume != volume) {
            std::cerr << "[texture] " << path << ": sampler dimension mismatch\n"; return false;
        }
    } else {
        if (volume) return false;
        using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
        Surface source(nullptr, SDL_FreeSurface);
#ifdef MILKDROPVK_HAVE_SDL_IMAGE
        if (extension == ".tga") {
            if (auto* rw = SDL_RWFromFile(path.c_str(), "rb"))
                source.reset(IMG_LoadTyped_RW(rw, 1, "TGA"));
        } else source.reset(IMG_Load(path.c_str()));
#else
        if (extension == ".bmp") source.reset(SDL_LoadBMP(path.c_str()));
#endif
        if (!source || source->w <= 0 || source->h <= 0 || source->w > 4096 || source->h > 4096) return false;
        Surface rgba(SDL_ConvertSurfaceFormat(source.get(), SDL_PIXELFORMAT_RGBA32, 0), SDL_FreeSurface);
        if (!rgba) return false;
        const auto w = static_cast<uint32_t>(rgba->w), h = static_cast<uint32_t>(rgba->h);
        DdsMip mip{w,h,1,std::vector<uint8_t>(size_t(w)*h*4)};
        if (SDL_LockSurface(rgba.get()) != 0) return false;
        for (uint32_t y = 0; y < h; ++y)
            std::memcpy(mip.rgba.data()+size_t(y)*w*4,
                        static_cast<const char*>(rgba->pixels)+size_t(y)*rgba->pitch,size_t(w)*4);
        SDL_UnlockSurface(rgba.get());
        decoded.mips.push_back(std::move(mip));
    }
    return uploadDecodedTexture(out, decoded, point, clamp, volume);
}

bool VkRenderer::uploadDecodedTexture(ExternalImage& out, const milkdrop_shader::DdsTexture& decoded,
                                      bool point, bool clamp, bool volume) {
    if (decoded.mips.empty() || decoded.volume != volume) return false;
    const auto& base = decoded.mips.front();
    VkDeviceSize bytes = 0;
    std::vector<VkBufferImageCopy> copies;
    for (uint32_t i=0; i<decoded.mips.size(); ++i) {
        const auto& mip = decoded.mips[i];
        VkBufferImageCopy copy{};
        copy.bufferOffset=bytes; copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,i,0,1};
        copy.imageExtent={mip.width,mip.height,mip.depth};
        copies.push_back(copy); bytes += mip.rgba.size();
    }
    const auto device = context_.device();
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    const auto cleanup = [&](bool ok) {
        if (pool) vkDestroyCommandPool(device, pool, nullptr);
        if (staging) vkDestroyBuffer(device, staging, nullptr);
        if (stagingMemory) vkFreeMemory(device, stagingMemory, nullptr);
        if (!ok) destroyExternalImage(out);
        return ok;
    };
    if (!createBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      staging, stagingMemory)) return cleanup(false);
    void* mapped = nullptr;
    if (vkMapMemory(device, stagingMemory, 0, bytes, 0, &mapped) != VK_SUCCESS) return cleanup(false);
    for (size_t i=0;i<copies.size();++i)
        std::memcpy(static_cast<char*>(mapped)+copies[i].bufferOffset,
                    decoded.mips[i].rgba.data(),decoded.mips[i].rgba.size());
    vkUnmapMemory(device, stagingMemory);
    VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    image.imageType = volume ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    image.format = VK_FORMAT_R8G8B8A8_UNORM; // original MilkDrop shader numeric colors, not sRGB decoding
    image.extent = {base.width,base.height,base.depth}; image.mipLevels = static_cast<uint32_t>(copies.size()); image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT; image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateImage(device, &image, nullptr, &out.image) != VK_SUCCESS) return cleanup(false);
    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(device, out.image, &req);
    const auto type = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == UINT32_MAX) return cleanup(false);
    VkMemoryAllocateInfo mem{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mem.allocationSize = req.size; mem.memoryTypeIndex = type;
    if (vkAllocateMemory(device, &mem, nullptr, &out.memory) != VK_SUCCESS ||
        vkBindImageMemory(device, out.image, out.memory, 0) != VK_SUCCESS) return cleanup(false);
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = out.image; view.viewType = volume ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D; view.format = image.format;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,image.mipLevels,0,1};
    if (vkCreateImageView(device, &view, nullptr, &out.view) != VK_SUCCESS) return cleanup(false);
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = sampler.minFilter = point ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    sampler.mipmapMode = point ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.maxLod = static_cast<float>(image.mipLevels-1);
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = clamp ?
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
    if (vkCreateSampler(device, &sampler, nullptr, &out.sampler) != VK_SUCCESS) return cleanup(false);
    VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolInfo.queueFamilyIndex = context_.graphicsQueueFamily();
    if (vkCreateCommandPool(device, &poolInfo, nullptr, &pool) != VK_SUCCESS) return cleanup(false);
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    alloc.commandPool = pool; alloc.commandBufferCount = 1; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    if (vkAllocateCommandBuffers(device, &alloc, &cmd) != VK_SUCCESS) return cleanup(false);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(cmd, &begin) != VK_SUCCESS) return cleanup(false);
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.image = out.image; barrier.subresourceRange = view.subresourceRange;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0,nullptr,0,nullptr,1,&barrier);
    vkCmdCopyBufferToImage(cmd, staging, out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           static_cast<uint32_t>(copies.size()), copies.data());
    barrier.oldLayout = barrier.newLayout; barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0,0,nullptr,0,nullptr,1,&barrier);
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) return cleanup(false);
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd;
    if (vkQueueSubmit(context_.graphicsQueue(),1,&submit,VK_NULL_HANDLE) != VK_SUCCESS) return cleanup(false);
    return cleanup(vkQueueWaitIdle(context_.graphicsQueue()) == VK_SUCCESS);
}

std::array<bool,2> VkRenderer::loadExternalImages(const PresetPixelShaders& shaders) {
    using namespace milkdrop_shader;
    destroyExternalImages(); // caller waited for all previously submitted work
    std::array<bool,2> ready{true,true};
    if (shaders.warpTextures.empty() && shaders.compositeTextures.empty()) return ready;
    const auto parent = std::filesystem::path(shaders.presetPath).parent_path();
    const char* configured = std::getenv("MILKDROPVK_TEXTURE_DIR");
    const auto global = textureFiles(configured && *configured ? std::filesystem::path(configured) :
                                      std::filesystem::path("textures"));
    const auto local = textureFiles(parent.empty() ? std::filesystem::path(".") : parent);
    std::mt19937 rng(std::random_device{}());
    std::map<std::string,std::filesystem::path> selected;
    for (unsigned stage = 0; stage < 2; ++stage) {
        const auto& requests = stage == 0 ? shaders.warpTextures : shaders.compositeTextures;
        auto& images = externalImages_[stage];
        for (const auto& request : requests) {
            const auto key = lowerTextureName(request.name);
            const bool random = randomTextureName(key);
            auto candidates = random ? randomTextureCandidates(key,global) : namedTextureCandidates(key,global,local);
            if (auto found = selected.find(key); found != selected.end()) candidates = {found->second};
            else if (random) std::shuffle(candidates.begin(),candidates.end(),rng);
            ExternalImage image;
            bool loaded = false;
            if (const auto* builtin = noise::spec(request.name)) {
                loaded = uploadDecodedTexture(image,noise::image(*builtin),request.point,request.clamp,request.volume);
                if (loaded) std::cerr << "[texture] " << request.sampler << " -> built-in " << builtin->size
                    << "x" << builtin->size << "x" << builtin->depth << '\n';
                candidates.clear(); // never substitute a disk image for built-in noise
            }
            for (const auto& path : candidates) {
                if (uploadExternalImage(image,path,request.point,request.clamp,request.volume)) {
                    selected[key] = path;
                    std::cerr << "[texture] " << request.sampler << " -> " << path << '\n';
                    loaded = true; break;
                }
            }
            if (!loaded) {
                std::cerr << "[texture] " << request.sampler << " missing or unsupported; using classic "
                          << (stage == 0 ? "warp" : "composite") << '\n';
                for (auto& prior : images) destroyExternalImage(prior);
                images.clear(); ready[stage] = false; break;
            }
            images.push_back(image);
        }
    }
    return ready;
}

void VkRenderer::updateFeedbackDescriptorSets(FrameResources& frame,
                                               std::uint32_t readIndex,
                                               std::uint32_t writeIndex) {
    // Called only after this frame slot's fence has been waited in acquireImage().
    const VkImageView views[3] = {feedbackTargets_[readIndex].view,
                                  feedbackTargets_[writeIndex].view,
                                  feedbackTargets_[readIndex].view};
    const VkDescriptorSet sets[3] = {frame.warpDescriptorSet,
                                     frame.compositeDescriptorSet,
                                     frame.shapeDescriptorSet};
    std::array<VkDescriptorImageInfo, 3> images{};
    std::array<VkWriteDescriptorSet, 3> writes{};
    for (std::size_t i = 0; i < 3; ++i) {
        const unsigned addressMode = presetFeedbackActive_
            ? (presetFeedback_.texWrap ? 2u : 0u) : feedbackAddressMode_;
        // Custom shapes always repeat at the texture edges, regardless of
        // bTexWrap used for the warp pass.
        images[i].sampler = (i == 2 ||
            (i == 0 && (addressMode == 2 || presetWarpFullscreen_ != VK_NULL_HANDLE)) ||
            (i == 1 && presetComposite_ != VK_NULL_HANDLE))
            ? feedbackRepeatSampler_ : feedbackSampler_;
        images[i].imageView = views[i];
        images[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = sets[i];
        writes[i].dstBinding = 1;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &images[i];
    }
    // Both stages see the same persistent chain at different points in time.
    std::array<VkDescriptorImageInfo, 9> blurImages{};
    std::array<VkWriteDescriptorSet, 9> blurWrites{};
    for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t level = 0; level < 3; ++level) {
            const auto index = i * 3 + level;
            blurImages[index].sampler = feedbackSampler_;
            blurImages[index].imageView = blurTargets_[level].view;
            blurImages[index].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            blurWrites[index].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            blurWrites[index].dstSet = sets[i];
            blurWrites[index].dstBinding = static_cast<std::uint32_t>(level + 3);
            blurWrites[index].descriptorCount = 1;
            blurWrites[index].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            blurWrites[index].pImageInfo = &blurImages[index];
        }
    }
    vkUpdateDescriptorSets(context_.device(), static_cast<std::uint32_t>(writes.size()),
                           writes.data(), 0, nullptr);
    if (blurAvailable_)
        vkUpdateDescriptorSets(context_.device(), static_cast<std::uint32_t>(blurWrites.size()),
                               blurWrites.data(), 0, nullptr);
    // Every descriptor is initialized, including unused bindings. Live textures
    // are immutable until device idle on preset replacement; swapchain resize
    // only recreates the feedback images used as unused-slot placeholders.
    constexpr auto slots = milkdrop_shader::kExternalTextureSlots;
    std::array<VkDescriptorImageInfo, 3 * slots> externalInfos{};
    std::array<VkWriteDescriptorSet, 3 * slots> externalWrites{};
    for (unsigned stage = 0; stage < 3; ++stage) {
        for (unsigned slot = 0; slot < slots; ++slot) {
            const auto index = stage * slots + slot;
            auto& info = externalInfos[index];
            info = {feedbackRepeatSampler_, views[stage], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            if (stage < 2 && slot < externalImages_[stage].size()) {
                const auto& texture = externalImages_[stage][slot];
                info = {texture.sampler, texture.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            }
            auto& write = externalWrites[index];
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = sets[stage];
            write.dstBinding = 6 + slot;
            write.descriptorCount = 1;
            write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            write.pImageInfo = &info;
        }
    }
    vkUpdateDescriptorSets(context_.device(), static_cast<uint32_t>(externalWrites.size()), externalWrites.data(), 0, nullptr);
}

bool VkRenderer::createFramebuffers() {
	framebuffers_.resize(swapchain_.imageViews().size(), VK_NULL_HANDLE);

	for (std::size_t i = 0; i < swapchain_.imageViews().size(); ++i) {
		VkImageView attachment = swapchain_.imageViews()[i];

		VkFramebufferCreateInfo fbInfo{};
		fbInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		fbInfo.renderPass = renderPass_;
		fbInfo.attachmentCount = 1;
		fbInfo.pAttachments = &attachment;
		fbInfo.width = swapchain_.extent().width;
		fbInfo.height = swapchain_.extent().height;
		fbInfo.layers = 1;

		if (vkCreateFramebuffer(context_.device(), &fbInfo, nullptr, &framebuffers_[i]) != VK_SUCCESS) {
			return false;
		}
	}

	return true;
}

void VkRenderer::destroyFramebuffers() {
	if (context_.device() != VK_NULL_HANDLE) {
		for (auto fb : framebuffers_) {
			if (fb != VK_NULL_HANDLE) {
				vkDestroyFramebuffer(context_.device(), fb, nullptr);
			}
		}
	}
	framebuffers_.clear();
}

bool VkRenderer::createDescriptorSetLayout() {
    std::array<VkDescriptorSetLayoutBinding, 6 + milkdrop_shader::kExternalTextureSlots> bindings{};
    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[2].binding = 2;
    bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[2].descriptorCount = 1;
    bindings[2].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    for (std::uint32_t binding = 3; binding < bindings.size(); ++binding) {
        bindings[binding].binding = binding;
        bindings[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[binding].descriptorCount = 1;
        bindings[binding].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    info.bindingCount = static_cast<std::uint32_t>(bindings.size());
    info.pBindings = bindings.data();
    return vkCreateDescriptorSetLayout(context_.device(), &info, nullptr,
                                       &descriptorSetLayout_) == VK_SUCCESS;
}

void VkRenderer::destroyDescriptorSetLayout() {
    if (descriptorSetLayout_ != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(context_.device(), descriptorSetLayout_, nullptr);
    descriptorSetLayout_ = VK_NULL_HANDLE;
}

bool VkRenderer::createDescriptorPool() {
    std::array<VkDescriptorPoolSize, 2> sizes{};
    sizes[0] = {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kMaxFramesInFlight * 6};
    sizes[1] = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxFramesInFlight * 3 * (4 + milkdrop_shader::kExternalTextureSlots)};
    VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    info.maxSets = kMaxFramesInFlight * 3;
    info.poolSizeCount = static_cast<std::uint32_t>(sizes.size());
    info.pPoolSizes = sizes.data();
    return vkCreateDescriptorPool(context_.device(), &info, nullptr, &descriptorPool_) == VK_SUCCESS;
}

void VkRenderer::destroyDescriptorPool() {
    if (descriptorPool_ != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(context_.device(), descriptorPool_, nullptr);
    descriptorPool_ = VK_NULL_HANDLE;
}

bool VkRenderer::allocateDescriptorSets() {
    std::array<VkDescriptorSetLayout, kMaxFramesInFlight * 3> layouts{};
    layouts.fill(descriptorSetLayout_);
    VkDescriptorSetAllocateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    info.descriptorPool = descriptorPool_;
    info.descriptorSetCount = static_cast<std::uint32_t>(layouts.size());
    info.pSetLayouts = layouts.data();
    std::array<VkDescriptorSet, kMaxFramesInFlight * 3> sets{};
    if (vkAllocateDescriptorSets(context_.device(), &info, sets.data()) != VK_SUCCESS)
        return false;

    for (std::size_t i = 0; i < frames_.size(); ++i) {
        auto& frame = frames_[i];
        frame.warpDescriptorSet = sets[3 * i];
        frame.compositeDescriptorSet = sets[3 * i + 1];
        frame.shapeDescriptorSet = sets[3 * i + 2];
        VkDescriptorBufferInfo buffer{frame.uniformBuffer, 0, sizeof(GlobalUniforms)};
        std::array<VkWriteDescriptorSet, 3> writes{};
        for (std::size_t j = 0; j < 3; ++j) {
            writes[j].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[j].dstSet = sets[3 * i + j];
            writes[j].dstBinding = 0;
            writes[j].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            writes[j].descriptorCount = 1;
            writes[j].pBufferInfo = &buffer;
        }
        VkDescriptorBufferInfo gpuBuffer{frame.gpuMeshUniformBuffer, 0,
            sizeof(float) * 4 * (GpuWarpProgram::kMaxInputs + 1)};
        std::array<VkWriteDescriptorSet, 3> gpuWrites{};
        for (std::size_t j = 0; j < 3; ++j) {
            gpuWrites[j].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            gpuWrites[j].dstSet = sets[3 * i + j];
            gpuWrites[j].dstBinding = 2;
            gpuWrites[j].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            gpuWrites[j].descriptorCount = 1;
            gpuWrites[j].pBufferInfo = &gpuBuffer;
        }
        vkUpdateDescriptorSets(context_.device(), 3, writes.data(), 0, nullptr);
        vkUpdateDescriptorSets(context_.device(), 3, gpuWrites.data(), 0, nullptr);
    }
    return true;
}

bool VkRenderer::createShaderModuleFromFile(const char* path, VkShaderModule& module) {
	const auto bytes = readBinaryFile(path);
	if (bytes.empty()) {
		return false;
	}

    if (bytes.size() % sizeof(std::uint32_t) != 0) return false;
    std::vector<std::uint32_t> words(bytes.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), bytes.data(), bytes.size());
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes.size();
    info.pCode = words.data();
    return vkCreateShaderModule(context_.device(), &info, nullptr, &module) == VK_SUCCESS;
}

bool VkRenderer::createGraphicsPipeline() {
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &descriptorSetLayout_;
    if (vkCreatePipelineLayout(context_.device(), &layout, nullptr, &pipelineLayout_) != VK_SUCCESS)
        return false;
    if (!createFullscreenPipeline("feedback.frag.spv", feedbackRenderPass_, graphicsPipeline_))
        return false;
    return createFullscreenPipeline("mesh_feedback.frag.spv", feedbackRenderPass_,
                                    meshWarpPipeline_, true);
}

bool VkRenderer::createCompositePipeline() {
    if (!createFullscreenPipeline("composite.frag.spv", renderPass_, compositePipeline_)) return false;
    if (!createFullscreenPipeline("uv_stage.frag.spv", renderPass_, uvDiagnosticPipeline_)) return false;
    return createFullscreenPipeline("mesh_uv_stage.frag.spv", renderPass_,
                                    meshUvDiagnosticPipeline_, true);
}

void VkRenderer::destroyCompositePipeline() {
    destroyGpuMeshPipelines();
    if (meshUvDiagnosticPipeline_ != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE)
        vkDestroyPipeline(context_.device(), meshUvDiagnosticPipeline_, nullptr);
    meshUvDiagnosticPipeline_ = VK_NULL_HANDLE;
    if (uvDiagnosticPipeline_ != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE)
        vkDestroyPipeline(context_.device(), uvDiagnosticPipeline_, nullptr);
    uvDiagnosticPipeline_ = VK_NULL_HANDLE;
    if (compositePipeline_ != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE)
        vkDestroyPipeline(context_.device(), compositePipeline_, nullptr);
    compositePipeline_ = VK_NULL_HANDLE;
}

bool VkRenderer::createFullscreenPipeline(const char* fragmentName, VkRenderPass renderPass,
                                         VkPipeline& outPipeline, bool mesh,
                                  const char* customVertexPath, bool procedural) {
    const std::string shaderDir = MILKDROPVK_SHADER_DIR;
    VkShaderModule vertModule = VK_NULL_HANDLE;
    VkShaderModule fragModule = VK_NULL_HANDLE;
    const std::string vertPath = customVertexPath ? customVertexPath :
        shaderDir + (mesh ? "/mesh_warp.vert.spv" :
            (std::string(fragmentName) == "preset_composite.frag.spv"
                ? "/preset_composite.vert.spv" : "/fullscreen.vert.spv"));
    const std::string fragPath = shaderDir + "/" + fragmentName;
    const bool loadedVert = createShaderModuleFromFile(vertPath.c_str(), vertModule);
    const bool loadedFrag = loadedVert && createShaderModuleFromFile(fragPath.c_str(), fragModule);
    if (!loadedFrag) {
        std::cerr << "[vk] failed to load shader " << fragPath << '\n';
        if (vertModule != VK_NULL_HANDLE) vkDestroyShaderModule(context_.device(), vertModule, nullptr);
        return false;
    }

    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragModule;
    stages[1].pName = "main";

    VkVertexInputBindingDescription meshBinding{};
    std::array<VkVertexInputAttributeDescription, 2> meshAttributes{};
    VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    if (mesh && !procedural) {
        meshBinding.binding = 0;
        meshBinding.stride = sizeof(WarpMeshVertex);
        meshBinding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        meshAttributes[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(WarpMeshVertex, x)};
        meshAttributes[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(WarpMeshVertex, du)};
        vertexInput.vertexBindingDescriptionCount = 1;
        vertexInput.pVertexBindingDescriptions = &meshBinding;
        vertexInput.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(meshAttributes.size());
        vertexInput.pVertexAttributeDescriptions = meshAttributes.data();
    }
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState colorAttachment{};
    colorAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                     VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &colorAttachment;
    const std::array<VkDynamicState, 2> states{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = static_cast<std::uint32_t>(states.size());
    dynamic.pDynamicStates = states.data();

    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.stageCount = static_cast<std::uint32_t>(stages.size());
    info.pStages = stages.data();
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = pipelineLayout_;
    info.renderPass = renderPass;
    const VkResult result = vkCreateGraphicsPipelines(context_.device(), pipelineCache_.handle(),
                                                       1, &info, nullptr, &outPipeline);
    vkDestroyShaderModule(context_.device(), vertModule, nullptr);
    vkDestroyShaderModule(context_.device(), fragModule, nullptr);
    return result == VK_SUCCESS;
}

bool VkRenderer::createWavePipeline() {
	VkShaderModule vertModule = VK_NULL_HANDLE;
	VkShaderModule fragModule = VK_NULL_HANDLE;

	if (!loadShaderWithFallbacks(context_.device(),
				(std::string(MILKDROPVK_SHADER_DIR) + "/wave.vert.spv").c_str(),
				"shaders/wave.vert.spv",
				vertModule)) {
		return false;
	}

	if (!loadShaderWithFallbacks(context_.device(),
				(std::string(MILKDROPVK_SHADER_DIR) + "/wave.frag.spv").c_str(),
				"shaders/wave.frag.spv",
				fragModule)) {
		vkDestroyShaderModule(context_.device(), vertModule, nullptr);
		return false;
	}

	VkPipelineShaderStageCreateInfo vertStage{};
	vertStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	vertStage.stage = VK_SHADER_STAGE_VERTEX_BIT;
	vertStage.module = vertModule;
	vertStage.pName = "main";

	VkPipelineShaderStageCreateInfo fragStage{};
	fragStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	fragStage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	fragStage.module = fragModule;
	fragStage.pName = "main";

	VkPipelineShaderStageCreateInfo stages[] = {vertStage, fragStage};

	VkVertexInputBindingDescription binding{};
	binding.binding = 0;
	binding.stride = sizeof(GpuWaveVertex);
	binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

	std::array<VkVertexInputAttributeDescription, 2> attrs{};
	attrs[0].location = 0;
	attrs[0].binding = 0;
	attrs[0].format = VK_FORMAT_R32G32_SFLOAT;
	attrs[0].offset = offsetof(GpuWaveVertex, pos);

	attrs[1].location = 1;
	attrs[1].binding = 0;
	attrs[1].format = VK_FORMAT_R32G32B32A32_SFLOAT;
	attrs[1].offset = offsetof(GpuWaveVertex, color);

	VkPipelineVertexInputStateCreateInfo vertexInput{};
	vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vertexInput.vertexBindingDescriptionCount = 1;
	vertexInput.pVertexBindingDescriptions = &binding;
	vertexInput.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(attrs.size());
	vertexInput.pVertexAttributeDescriptions = attrs.data();

	VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
	inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;

	VkPipelineViewportStateCreateInfo viewportState{};
	viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewportState.viewportCount = 1;
	viewportState.scissorCount = 1;

	VkPipelineRasterizationStateCreateInfo raster{};
	raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	raster.polygonMode = VK_POLYGON_MODE_FILL;
	raster.lineWidth = 1.0f;
	raster.cullMode = VK_CULL_MODE_NONE;
	raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;

	VkPipelineMultisampleStateCreateInfo multisample{};
	multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	VkPipelineColorBlendAttachmentState colorBlendAttachment{};
	colorBlendAttachment.blendEnable = VK_TRUE;
	colorBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
	colorBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
	colorBlendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
	colorBlendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
	colorBlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
	colorBlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
	colorBlendAttachment.colorWriteMask =
		VK_COLOR_COMPONENT_R_BIT |
		VK_COLOR_COMPONENT_G_BIT |
		VK_COLOR_COMPONENT_B_BIT |
		VK_COLOR_COMPONENT_A_BIT;

	VkPipelineColorBlendStateCreateInfo colorBlend{};
	colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	colorBlend.attachmentCount = 1;
	colorBlend.pAttachments = &colorBlendAttachment;

	std::array<VkDynamicState, 2> dynamicStates = {
		VK_DYNAMIC_STATE_VIEWPORT,
		VK_DYNAMIC_STATE_SCISSOR
	};

	VkPipelineDynamicStateCreateInfo dynamicState{};
	dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dynamicState.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
	dynamicState.pDynamicStates = dynamicStates.data();

	VkGraphicsPipelineCreateInfo pipelineInfo{};
	pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	pipelineInfo.stageCount = 2;
	pipelineInfo.pStages = stages;
	pipelineInfo.pVertexInputState = &vertexInput;
	pipelineInfo.pInputAssemblyState = &inputAssembly;
	pipelineInfo.pViewportState = &viewportState;
	pipelineInfo.pRasterizationState = &raster;
	pipelineInfo.pMultisampleState = &multisample;
	pipelineInfo.pColorBlendState = &colorBlend;
	pipelineInfo.pDynamicState = &dynamicState;
	pipelineInfo.layout = pipelineLayout_;
	pipelineInfo.renderPass = feedbackRenderPass_;
	pipelineInfo.subpass = 0;

    const auto makePipeline = [&](VkPrimitiveTopology topology,
                                  VkBlendFactor dstBlend, VkPipeline& pipeline) {
        inputAssembly.topology = topology;
        colorBlendAttachment.dstColorBlendFactor = dstBlend;
        return vkCreateGraphicsPipelines(context_.device(), pipelineCache_.handle(),
                   1, &pipelineInfo, nullptr, &pipeline) == VK_SUCCESS;
    };
    const bool ok = makePipeline(VK_PRIMITIVE_TOPOLOGY_LINE_STRIP,
                              VK_BLEND_FACTOR_ONE, wavePipeline_) &&
                    makePipeline(VK_PRIMITIVE_TOPOLOGY_LINE_STRIP,
                              VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, waveAlphaPipeline_) &&
                    makePipeline(VK_PRIMITIVE_TOPOLOGY_POINT_LIST,
                              VK_BLEND_FACTOR_ONE, wavePointPipeline_) &&
                    makePipeline(VK_PRIMITIVE_TOPOLOGY_POINT_LIST,
                              VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, wavePointAlphaPipeline_);
    vkDestroyShaderModule(context_.device(), vertModule, nullptr);
    vkDestroyShaderModule(context_.device(), fragModule, nullptr);
    if (!ok) destroyWavePipeline();
    return ok;
}

void VkRenderer::destroyGraphicsPipeline() {
    destroyGpuMeshPipelines();
    if (meshWarpPipeline_ != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE)
        vkDestroyPipeline(context_.device(), meshWarpPipeline_, nullptr);
    meshWarpPipeline_ = VK_NULL_HANDLE;
	if (graphicsPipeline_ != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE) {
		vkDestroyPipeline(context_.device(), graphicsPipeline_, nullptr);
		graphicsPipeline_ = VK_NULL_HANDLE;
	}

	if (pipelineLayout_ != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE) {
		vkDestroyPipelineLayout(context_.device(), pipelineLayout_, nullptr);
		pipelineLayout_ = VK_NULL_HANDLE;
	}
}

void VkRenderer::destroyWavePipeline() {
    for (auto* pipeline : {&wavePipeline_, &waveAlphaPipeline_,
                           &wavePointPipeline_, &wavePointAlphaPipeline_}) {
        if (*pipeline != VK_NULL_HANDLE && context_.device() != VK_NULL_HANDLE)
            vkDestroyPipeline(context_.device(), *pipeline, nullptr);
        *pipeline = VK_NULL_HANDLE;
    }
}

std::uint32_t VkRenderer::findMemoryType(std::uint32_t typeFilter, VkMemoryPropertyFlags properties) const {
	VkPhysicalDeviceMemoryProperties memProps{};
	vkGetPhysicalDeviceMemoryProperties(context_.physicalDevice(), &memProps);

	for (std::uint32_t i = 0; i < memProps.memoryTypeCount; ++i) {
		if ((typeFilter & (1u << i)) &&
				(memProps.memoryTypes[i].propertyFlags & properties) == properties) {
			return i;
		}
	}

	return UINT32_MAX;
}

bool VkRenderer::createBuffer(VkDeviceSize size,
		VkBufferUsageFlags usage,
		VkMemoryPropertyFlags properties,
		VkBuffer& buffer,
		VkDeviceMemory& memory) {
	VkBufferCreateInfo bufferInfo{};
	bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	bufferInfo.size = size;
	bufferInfo.usage = usage;
	bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	if (vkCreateBuffer(context_.device(), &bufferInfo, nullptr, &buffer) != VK_SUCCESS) {
		return false;
	}

	VkMemoryRequirements memReq{};
	vkGetBufferMemoryRequirements(context_.device(), buffer, &memReq);

	const std::uint32_t memType = findMemoryType(memReq.memoryTypeBits, properties);
	if (memType == UINT32_MAX) {
		vkDestroyBuffer(context_.device(), buffer, nullptr);
		buffer = VK_NULL_HANDLE;
		return false;
	}

	VkMemoryAllocateInfo allocInfo{};
	allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocInfo.allocationSize = memReq.size;
	allocInfo.memoryTypeIndex = memType;

	if (vkAllocateMemory(context_.device(), &allocInfo, nullptr, &memory) != VK_SUCCESS) {
		vkDestroyBuffer(context_.device(), buffer, nullptr);
		buffer = VK_NULL_HANDLE;
		return false;
	}

	if (vkBindBufferMemory(context_.device(), buffer, memory, 0) != VK_SUCCESS) {
		vkFreeMemory(context_.device(), memory, nullptr);
		vkDestroyBuffer(context_.device(), buffer, nullptr);
		memory = VK_NULL_HANDLE;
		buffer = VK_NULL_HANDLE;
		return false;
	}

	return true;
}

bool VkRenderer::acquireImage() {
	if (swapchain_.empty() || width_ == 0 || height_ == 0) {
		return false;
	}

	auto& frame = frames_[currentFrameSlot_];

	if (vkWaitForFences(context_.device(), 1, &frame.inFlight, VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
		return false;
	}

    collectGpuTiming(frame);
    collectBlurProbe(frame); // fence is signaled: mapped readback is now complete
    collectPresentProbe(frame);

	VkResult result = vkAcquireNextImageKHR(
			context_.device(),
			swapchain_.swapchain(),
			UINT64_MAX,
			frame.imageAvailable,
			VK_NULL_HANDLE,
			&acquiredImageIndex_);

	if (result == VK_ERROR_OUT_OF_DATE_KHR) {
		return recreateSwapchain(width_, height_) && acquireImage();
	}

	if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
		return false;
	}

	if (vkResetFences(context_.device(), 1, &frame.inFlight) != VK_SUCCESS) {
		return false;
	}

	if (vkResetCommandPool(context_.device(), frame.commandPool, 0) != VK_SUCCESS) {
		return false;
	}

	return true;
}

bool VkRenderer::recordAndSubmitDraw() {
    auto& frame = frames_[currentFrameSlot_];
    VkCommandBuffer cmd = frame.commandBuffer;
    const std::uint32_t readIndex = feedbackReadIndex_;
    const std::uint32_t writeIndex = 1 - readIndex;
    updateFeedbackDescriptorSets(frame, readIndex, writeIndex);
    updateBlurComputeDescriptors(readIndex);

    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(cmd, &begin) != VK_SUCCESS) return false;

    const bool timestamps = gpuTimingReady_ && frame.gpuTimestampPool != VK_NULL_HANDLE;
    if (timestamps) {
        // Safe here: slot fence was waited in acquireImage().
        vkCmdResetQueryPool(cmd, frame.gpuTimestampPool, 0, kGpuTimingQueryCount);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                            frame.gpuTimestampPool, kGpuQueryWarpStart);
    }

    VkClearValue clear{};
    clear.color = {{0.0f, 0.0f, 0.0f, 1.0f}};
    VkRenderPassBeginInfo feedbackBegin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    feedbackBegin.renderPass = feedbackRenderPass_;
    feedbackBegin.framebuffer = feedbackTargets_[writeIndex].framebuffer;
    feedbackBegin.renderArea.extent = swapchain_.extent();
    feedbackBegin.clearValueCount = 1;
    feedbackBegin.pClearValues = &clear;
    VkViewport viewport{};
    viewport.width = static_cast<float>(swapchain_.extent().width);
    viewport.height = static_cast<float>(swapchain_.extent().height);
    viewport.maxDepth = 1.0f;
    VkRect2D scissor{{0, 0}, swapchain_.extent()};

    const auto layerRange = [&](ShapeLayer layer) {
        const auto i = static_cast<std::size_t>(layer);
        return std::pair{std::min(shapeLayerOffsets_[i], frame.shapeVertexCount),
                         std::min(shapeLayerOffsets_[i + 1], frame.shapeVertexCount)};
    };
    const auto drawShapeLayer = [&](ShapeLayer layer, VkDescriptorSet descriptor) {
        auto [first, end] = layerRange(layer);
        if (first == end) return;
        const VkDeviceSize offset = 0;
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_,
                                0, 1, &descriptor, 0, nullptr);
        vkCmdBindVertexBuffers(cmd, 0, 1, &frame.shapeBuffer, &offset);
        const auto base = first;
        const auto& batch = pendingShapeLayers_[static_cast<std::size_t>(layer)];
        while (first < end) {
            const bool additive = batch[first - base].additive > 0.5f;
            std::uint32_t next = first + 3;
            while (next < end && (batch[next - base].additive > 0.5f) == additive)
                next += 3;
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                              additive ? shapeAdditivePipeline_ : shapePipeline_);
            vkCmdDraw(cmd, next - first, 1, first, 0);
            first = next;
        }
    };
    // Original MilkDrop draws motion vectors onto the old canvas before warp.
    // Skip the first frame after allocation, equivalent to clearing old VS0.
    const auto [motionFirst, motionEnd] = layerRange(ShapeLayer::Motion);
    if (feedbackHasFrame_ && motionFirst != motionEnd) {
        VkRenderPassBeginInfo motionBegin = feedbackBegin;
        motionBegin.renderPass = motionRenderPass_;
        motionBegin.framebuffer = feedbackTargets_[readIndex].framebuffer;
        motionBegin.clearValueCount = 0;
        motionBegin.pClearValues = nullptr;
        vkCmdBeginRenderPass(cmd, &motionBegin, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        // Motion triangles are untextured. Bind the opposite feedback image
        // anyway, preventing an attachment/sampler alias even for static use.
        drawShapeLayer(ShapeLayer::Motion, frame.compositeDescriptorSet);
        vkCmdEndRenderPass(cmd);
    }

    // Warp reads the prior iteration's packed blur, never a fresh blur of
    // sampler_main. Initialize on allocation, not every in-flight slot.
    initializeBlurPyramid(cmd);
    const bool warpUsesBlur = requestedPixelShaders_.blurWarp > 0 &&
                             presetWarpFullscreen_ != VK_NULL_HANDLE;
    const bool compositeUsesBlur = requestedPixelShaders_.blurComposite > 0 &&
                                  presetComposite_ != VK_NULL_HANDLE;
    if (warpUsesBlur) recordBlurProbe(cmd, 0);

    // First pass: warp previous feedback, then overlay new audio geometry.
    // Previous (sampled) and current (render target) are always different images.
    vkCmdBeginRenderPass(cmd, &feedbackBegin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    const bool gpuMesh = gpuMeshActive_ && gpuMeshWarpPipeline_ != VK_NULL_HANDLE;
    const bool meshActive = gpuMesh || frame.warpMeshVertexCount >= 3;
    VkPipeline warpPipeline = gpuMesh
        ? (presetWarpGpuMesh_ != VK_NULL_HANDLE ? presetWarpGpuMesh_ : gpuMeshWarpPipeline_)
        : (meshActive
           ? (presetWarpMesh_ != VK_NULL_HANDLE ? presetWarpMesh_ : meshWarpPipeline_)
           : (presetWarpFullscreen_ != VK_NULL_HANDLE ? presetWarpFullscreen_ : graphicsPipeline_));
    if (runtimeAuditEnabled_) {
        auditMesh_ = gpuMesh ? "gpu" : (meshActive ? "cpu" : "fullscreen");
        auditWarp_ = warpPipeline != VK_NULL_HANDLE &&
            warpPipeline == (gpuMesh ? presetWarpGpuMesh_ :
                             (meshActive ? presetWarpMesh_ : presetWarpFullscreen_));
    }
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, warpPipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_,
                            0, 1, &frame.warpDescriptorSet, 0, nullptr);
    if (gpuMesh) {
        vkCmdDraw(cmd, gpuFrameProgram_.columns * gpuFrameProgram_.rows * 6, 1, 0, 0);
    } else if (meshActive) {
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &frame.warpMeshBuffer, &offset);
        vkCmdDraw(cmd, frame.warpMeshVertexCount, 1, 0, 0);
    } else {
        vkCmdDraw(cmd, 3, 1, 0, 0);
    }

    if (timestamps)
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                            frame.gpuTimestampPool, kGpuQueryWarpEnd);

    drawShapeLayer(ShapeLayer::Custom, frame.shapeDescriptorSet);
    if (frame.waveVertexCount > 0) {
        const VkDeviceSize offset = 0;
        const bool dots = presetFeedbackActive_ && presetFeedback_.waveDots;
        const bool alpha = presetFeedbackActive_ && !presetFeedback_.waveAdditive;
        const VkPipeline selected = dots ?
            (alpha ? wavePointAlphaPipeline_ : wavePointPipeline_) :
            (alpha ? waveAlphaPipeline_ : wavePipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_,
                                0, 1, &frame.warpDescriptorSet, 0, nullptr);
        vkCmdBindVertexBuffers(cmd, 0, 1, &frame.waveBuffer, &offset);
        // Re-render thick lines/dots at four screen-pixel offsets. This is
        // portable to Vulkan devices without the wideLines feature and
        // respects mixed alpha/additive custom wave draw order.
        const auto drawWaveRange = [&](std::uint32_t count, std::uint32_t first,
                                       bool thick) {
            if (!thick) {
                vkCmdDraw(cmd, count, 1, first, 0);
                return;
            }
            for (std::size_t pass = 0; pass < wave_raster::passCount(true); ++pass) {
                const auto shift = wave_raster::passOffset(pass);
                VkViewport translated = viewport;
                translated.x += shift.x;
                translated.y += shift.y;
                vkCmdSetViewport(cmd, 0, 1, &translated);
                vkCmdDraw(cmd, count, 1, first, 0);
            }
            vkCmdSetViewport(cmd, 0, 1, &viewport);
        };
        // Independent custom-wave strips, with per-slot topology and blend.
        for (const auto& range : customWaveRanges_) {
            const VkPipeline pipeline = range.dots ?
                (range.additive ? wavePointPipeline_ : wavePointAlphaPipeline_) :
                (range.additive ? wavePipeline_ : waveAlphaPipeline_);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            drawWaveRange(range.count, range.first, range.thick);
        }
        // Native wave must draw after custom waves; restore its topology/blend.
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, selected);
        // The two stereo channels of nWaveMode=7 must remain separate.
        const auto plan = planWaveDraws(frame.waveNativeCount,
                                        frame.waveSecondStripStart);
        for (std::uint32_t i = 0; i < plan.rangeCount; ++i) {
            const auto& range = plan.ranges[i];
            drawWaveRange(range.count, range.first,
                          presetFeedbackActive_ && presetFeedback_.waveThick);
        }
    }
    drawShapeLayer(ShapeLayer::Native, frame.shapeDescriptorSet);
    drawShapeLayer(ShapeLayer::CenterDarkening, frame.shapeDescriptorSet);
    drawShapeLayer(ShapeLayer::Borders, frame.shapeDescriptorSet);
    vkCmdEndRenderPass(cmd);
    if (timestamps)
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                            frame.gpuTimestampPool, kGpuQueryGeometryEnd);

    // The feedback render pass ends in SHADER_READ_ONLY_OPTIMAL. Synchronize its
    // color writes with the composite shader's subsequent texture reads.
    VkImageMemoryBarrier available{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    available.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    available.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    available.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    available.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    available.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    available.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    available.image = feedbackTargets_[writeIndex].image;
    available.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    available.subresourceRange.levelCount = 1;
    available.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr,
                         0, nullptr, 1, &available);
    // MilkDrop's actual BlurPasses binds old VS0 (not new VS1), as does
    // projectM. The old canvas is unchanged by geometry on the destination,
    // so dispatching here rather than splitting the render pass is equivalent.
    // Refresh even for warp-only presets: the next frame consumes this chain.
    if (warpUsesBlur || compositeUsesBlur) {
        recordBlurPyramid(cmd, feedbackTargets_[readIndex].image);
        if (compositeUsesBlur) recordBlurProbe(cmd, 1);
    }
    if (timestamps)
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                            frame.gpuTimestampPool, kGpuQueryCompositeStart);

    // Second pass: sample the newly drawn feedback image and present it.
    VkRenderPassBeginInfo compositeBegin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    compositeBegin.renderPass = renderPass_;
    compositeBegin.framebuffer = framebuffers_[acquiredImageIndex_];
    compositeBegin.renderArea.extent = swapchain_.extent();
    compositeBegin.clearValueCount = 1;
    compositeBegin.pClearValues = &clear;
    vkCmdBeginRenderPass(cmd, &compositeBegin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    // Presentation-only diagnostics: feed the same UV/mesh data to a
    // swapchain-compatible pipeline. No diagnostic color enters feedback.
    const bool diagnostic = uvDiagnosticMode_ != 0;
    const bool drawDiagnosticMesh = diagnostic && meshActive;
    VkPipeline presentPipeline = diagnostic
        ? (drawDiagnosticMesh ? (gpuMesh ? gpuMeshUvPipeline_ : meshUvDiagnosticPipeline_) : uvDiagnosticPipeline_)
        : (presetComposite_ != VK_NULL_HANDLE ? presetComposite_ : compositePipeline_);
    if (runtimeAuditEnabled_)
        auditComposite_ = !diagnostic && presetComposite_ != VK_NULL_HANDLE && presentPipeline == presetComposite_;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, presentPipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_,
                            0, 1, &frame.compositeDescriptorSet, 0, nullptr);
    if (drawDiagnosticMesh && gpuMesh) {
        vkCmdDraw(cmd, gpuFrameProgram_.columns * gpuFrameProgram_.rows * 6, 1, 0, 0);
    } else if (drawDiagnosticMesh) {
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &frame.warpMeshBuffer, &offset);
        vkCmdDraw(cmd, frame.warpMeshVertexCount, 1, 0, 0);
    } else {
        // Authored composite polar inputs use the reference grid, not a fullscreen triangle.
        vkCmdDraw(cmd, (!diagnostic && presetComposite_ != VK_NULL_HANDLE)
            ? 30u * 22u * 6u : 3u, 1, 0, 0);
    }
    vkCmdEndRenderPass(cmd);
    if (timestamps)
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                            frame.gpuTimestampPool, kGpuQueryCompositeEnd);
    recordPresentProbe(cmd); // After composite, before signaling renderFinished.

    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) return false;
    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &frame.imageAvailable;
    submit.pWaitDstStageMask = &waitStage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &frame.renderFinished;
    if (vkQueueSubmit(context_.graphicsQueue(), 1, &submit, frame.inFlight) != VK_SUCCESS) {
        // The command buffer (including any staged readback) did not execute.
        if (frame.blurProbePending) {
            frame.blurProbePending = false;
            blurProbeRecorded_ = false;
        }
        if (frame.presentProbePending) {
            frame.presentProbePending = false;
            presentProbeRecorded_ = false;
        }
        return false;
    }
    frame.gpuTimestampsPending = timestamps;
    ++framesSubmitted_;
    feedbackReadIndex_ = writeIndex;
    feedbackHasFrame_ = true;
    if (blurAvailable_) blurPyramidInitialized_ = true;
    return true;
}

bool VkRenderer::presentImage() {
	auto& frame = frames_[currentFrameSlot_];

	VkPresentInfoKHR presentInfo{};
	presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	presentInfo.waitSemaphoreCount = 1;
	presentInfo.pWaitSemaphores = &frame.renderFinished;
	presentInfo.swapchainCount = 1;
	VkSwapchainKHR swapchain = swapchain_.swapchain();
	presentInfo.pSwapchains = &swapchain;
	presentInfo.pImageIndices = &acquiredImageIndex_;

	const VkResult result = vkQueuePresentKHR(context_.presentQueue(), &presentInfo);

	if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        const bool recreated = recreateSwapchain(width_, height_);
        // OUT_OF_DATE is not a successful present, even if recovery succeeds.
        return recreated && (!runtimeAuditEnabled_ || result == VK_SUBOPTIMAL_KHR);
	}

	return result == VK_SUCCESS;
}

void VkRenderer::resetPendingDraws() {
	pendingWaves_.clear();
    pendingWaveSecondStripStart_ = 0;
    pendingCustomWaves_.clear();
    customWaveRanges_.clear();
    for (auto& layer : pendingShapeLayers_) layer.clear();
    shapeLayerOffsets_.fill(0);
	pendingWarpMesh_.clear();
    gpuMeshActive_ = false;
}

namespace {
// std140 array of vec4: exactly 16 bytes per scalar slot.
struct alignas(16) GpuMeshValues {
    std::array<std::array<float, 4>, GpuWarpProgram::kMaxInputs> values{};
    std::array<float, 4> controls{};
};
static_assert(sizeof(GpuMeshValues) == 16 * (GpuWarpProgram::kMaxInputs + 1));
}

bool VkRenderer::createGpuMeshResources() {
    for (auto& frame : frames_) {
        if (!createBuffer(sizeof(GpuMeshValues), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          frame.gpuMeshUniformBuffer, frame.gpuMeshUniformMemory)) return false;
        if (vkMapMemory(context_.device(), frame.gpuMeshUniformMemory, 0,
                        sizeof(GpuMeshValues), 0,
                        &frame.gpuMeshUniformMapped) != VK_SUCCESS) return false;
    }
    return true;
}

void VkRenderer::destroyGpuMeshResources() {
    if (context_.device() == VK_NULL_HANDLE) return;
    for (auto& frame : frames_) {
        if (frame.gpuMeshUniformMapped) {
            vkUnmapMemory(context_.device(), frame.gpuMeshUniformMemory);
            frame.gpuMeshUniformMapped = nullptr;
        }
        if (frame.gpuMeshUniformBuffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(context_.device(), frame.gpuMeshUniformBuffer, nullptr);
            frame.gpuMeshUniformBuffer = VK_NULL_HANDLE;
        }
        if (frame.gpuMeshUniformMemory != VK_NULL_HANDLE) {
            vkFreeMemory(context_.device(), frame.gpuMeshUniformMemory, nullptr);
            frame.gpuMeshUniformMemory = VK_NULL_HANDLE;
        }
    }
}

bool VkRenderer::updateGpuMeshUniforms() {
    if (!gpuMeshActive_) return true;
    auto& frame = frames_[currentFrameSlot_];
    if (!frame.gpuMeshUniformMapped) return false;
    GpuMeshValues data{};
    for (std::size_t i = 0; i < gpuFrameProgram_.inputs.size(); ++i)
        data.values[i][0] = gpuFrameProgram_.inputs[i];
    data.controls = {gpuFrameProgram_.maxOffset, gpuFrameProgram_.audioBass,
                     gpuFrameProgram_.audioMid, 0.0f};
    std::memcpy(frame.gpuMeshUniformMapped, &data, sizeof(data));
    return true;
}

bool VkRenderer::compilePresetFragment(const std::string& source, const char* stem) {
    if (source.empty() || source.size() > 100000) return false;
    const auto directory = std::filesystem::path(MILKDROPVK_SHADER_DIR);
    const auto input = (directory / (std::string(stem) + ".frag")).string();
    const auto output = input + ".spv";
    {
        std::ofstream file(input, std::ios::binary | std::ios::trunc);
        if (!file || !(file << source)) return false;
    }
    const std::string includes = std::string("-I") + MILKDROPVK_SHADER_SOURCE_DIR;
    const pid_t child = fork();
    if (child < 0) return false;
    if (child == 0) {
        execl(MILKDROPVK_GLSLC, MILKDROPVK_GLSLC, includes.c_str(),
              "-fshader-stage=frag", "--target-env=vulkan1.1", "-O",
              "-o", output.c_str(), input.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    int status = 0;
    return waitpid(child, &status, 0) == child &&
           WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

void VkRenderer::destroyPresetPixelPipelines() {
    if (context_.device() == VK_NULL_HANDLE) return;
    for (auto* p : {&presetWarpFullscreen_, &presetWarpMesh_,
                     &presetWarpGpuMesh_, &presetComposite_}) {
        if (*p != VK_NULL_HANDLE) vkDestroyPipeline(context_.device(), *p, nullptr);
        *p = VK_NULL_HANDLE;
    }
}

void VkRenderer::restorePresetPixelPipelines() {
    // Rebuild from persisted SPIR-V when swapchain render passes change.
    if (!compiledPresetWarp_.empty() && !compiledPresetMeshWarp_.empty()) {
        if (!createFullscreenPipeline(compiledPresetWarp_.c_str(), feedbackRenderPass_,
                                      presetWarpFullscreen_) ||
            !createFullscreenPipeline(compiledPresetMeshWarp_.c_str(), feedbackRenderPass_,
                                      presetWarpMesh_, true)) {
            std::cerr << "[shader] warp resize fallback to classic pipeline\n";
            if (presetWarpFullscreen_ != VK_NULL_HANDLE)
                vkDestroyPipeline(context_.device(), presetWarpFullscreen_, nullptr);
            if (presetWarpMesh_ != VK_NULL_HANDLE)
                vkDestroyPipeline(context_.device(), presetWarpMesh_, nullptr);
            presetWarpFullscreen_ = presetWarpMesh_ = VK_NULL_HANDLE;
        }
    }
    if (!compiledPresetComposite_.empty() &&
        !createFullscreenPipeline(compiledPresetComposite_.c_str(), renderPass_,
                                  presetComposite_))
        std::cerr << "[shader] composite resize fallback to classic pipeline\n";
    if (!compiledPresetMeshWarp_.empty() && !gpuMeshSpirvPath_.empty() &&
        presetWarpGpuMesh_ == VK_NULL_HANDLE)
        (void)createFullscreenPipeline(compiledPresetMeshWarp_.c_str(), feedbackRenderPass_,
                                       presetWarpGpuMesh_, true, gpuMeshSpirvPath_.c_str(), true);
}

bool VkRenderer::compilePresetGpuShader(const std::string& source,
                                         std::string& spirvPath) {
    if (source.empty() || source.size() > 250000) return false;
    const auto shaderDirectory = std::filesystem::path(MILKDROPVK_SHADER_DIR);
    const auto glslPath = shaderDirectory / "runtime_preset_mesh.vert";
    const auto outputPath = shaderDirectory / "runtime_preset_mesh.vert.spv";
    {
        std::ofstream file(glslPath, std::ios::binary | std::ios::trunc);
        if (!file || !(file << source)) return false;
    }
    const std::string includes = std::string("-I") + MILKDROPVK_SHADER_SOURCE_DIR;
    const std::string output = outputPath.string();
    const std::string input = glslPath.string();
    // No shell invocation: paths are supplied as separate argv elements.
    // Compile only on preset change; never in the real-time frame loop.
    pid_t child = fork();
    if (child < 0) return false;
    if (child == 0) {
        execl(MILKDROPVK_GLSLC, MILKDROPVK_GLSLC,
              includes.c_str(), "-fshader-stage=vert", "--target-env=vulkan1.1",
              "-O", "-o", output.c_str(), input.c_str(),
              static_cast<char*>(nullptr));
        _exit(127);
    }
    int status = 0;
    if (waitpid(child, &status, 0) != child ||
        !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        std::cerr << "[mesh] glslc failed; CPU fallback enabled\n";
        return false;
    }
    spirvPath = output;
    return true;
}

bool VkRenderer::createGpuMeshPipelines(const std::string& vertexSpirvPath) {
    if (!createFullscreenPipeline("mesh_feedback.frag.spv", feedbackRenderPass_,
                                  gpuMeshWarpPipeline_, true,
                                  vertexSpirvPath.c_str(), true)) return false;
    if (!createFullscreenPipeline("mesh_uv_stage.frag.spv", renderPass_,
                                  gpuMeshUvPipeline_, true,
                                  vertexSpirvPath.c_str(), true)) {
        destroyGpuMeshPipelines();
        return false;
    }
    if (!compiledPresetMeshWarp_.empty()) {
        if (!createFullscreenPipeline(compiledPresetMeshWarp_.c_str(), feedbackRenderPass_,
                                      presetWarpGpuMesh_, true,
                                      vertexSpirvPath.c_str(), true))
            std::cerr << "[shader] programmable GPU mesh pipeline unavailable; classic mesh fallback\n";
    }
    return true;
}

void VkRenderer::destroyGpuMeshPipelines() {
    if (context_.device() == VK_NULL_HANDLE) return;
    if (presetWarpGpuMesh_ != VK_NULL_HANDLE)
        vkDestroyPipeline(context_.device(), presetWarpGpuMesh_, nullptr);
    presetWarpGpuMesh_ = VK_NULL_HANDLE;
    if (gpuMeshWarpPipeline_ != VK_NULL_HANDLE)
        vkDestroyPipeline(context_.device(), gpuMeshWarpPipeline_, nullptr);
    if (gpuMeshUvPipeline_ != VK_NULL_HANDLE)
        vkDestroyPipeline(context_.device(), gpuMeshUvPipeline_, nullptr);
    gpuMeshWarpPipeline_ = VK_NULL_HANDLE;
    gpuMeshUvPipeline_ = VK_NULL_HANDLE;
}
