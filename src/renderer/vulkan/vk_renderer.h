#pragma once

#include "renderer/renderer.h"
#include "renderer/vulkan/vk_context.h"
#include "renderer/vulkan/vk_framegraph.h"
#include "renderer/vulkan/vk_pipeline_cache.h"
#include "renderer/vulkan/vk_swapchain.h"
#include "renderer/vulkan/vk_text.h"
#include "renderer/vulkan/vk_texture.h"
#include "renderer/vulkan/gpu_timing_math.h"

#include <array>
#include <filesystem>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace milkdrop_shader { struct DdsTexture; }

class VkRenderer final : public IRenderer {
public:
    bool initialize(SDL_Window* window, std::uint32_t width, std::uint32_t height) override;
    void shutdown() override;
    bool resize(std::uint32_t width, std::uint32_t height) override;
    bool needsResize(std::uint32_t width, std::uint32_t height) const override;

    void beginFrame(const FrameInfo& frame) override;
    void endFrame() override;

    void drawWaves(const std::vector<WaveVertex>& vertices) override;
    void drawWaveStrips(const std::vector<WaveVertex>& vertices,
                        std::uint32_t secondStripStart) override;
    void drawCustomWaves(const std::vector<CustomWaveDraw>& waves) override;
    void drawShapes(const std::vector<ShapeVertex>& vertices, ShapeLayer layer) override;
    void drawWarpMesh(const std::vector<WarpMeshVertex>& vertices) override;
    bool drawGpuWarpMesh(const GpuWarpProgram& program) override;
    void drawText(const TextDraw& draw) override;
    void setAudioLevels(float bass, float mids, float treble) override;
    void setShaderBeatLevels(const SoundInfo& sound) override;
    void setPresetFeedback(const PresetFeedback& params) override;
    void setPresetPixelShaders(const PresetPixelShaders& shaders) override;
    void setPresetShaderInputs(const milkdrop_shader::PresetInputs& inputs) override { shaderInputs_ = inputs; }
    void setPresetShaderQRegisters(const std::array<float, 32>& values) override;

    // Opt-in runtime audit; report actual selected draw pipelines after GPU completion.
    void setRuntimeAuditEnabled(bool enabled) { runtimeAuditEnabled_ = enabled; }

    // Demo controls: Q/E zoom, A/D rotation, Z/X persistence.
    void adjustFeedback(float zoomDelta, float rotationDelta, float decayDelta);
    void setWarpGridDimensions(unsigned cols, unsigned rows);
    void toggleWarpGridOverlay();
    void cycleFeedbackAddressMode();
    void cycleUvDiagnosticMode();  // N: display each UV stage on swapchain only
    void toggleUvCpuDiagnostics(); // H: report final effective GPU uniform transform

    // Optional, fence-synchronized Vulkan timestamps. Request before initialize().
    void setGpuTimingEnabled(bool enabled) { gpuTimingRequested_ = enabled; }
    bool gpuTimingAvailable() const { return gpuTimingReady_; }
    struct GpuTimingAverages {
        std::uint64_t samples = 0;
        double warpMs = 0.0;
        double geometryMs = 0.0;
        double barrierMs = 0.0;
        double compositeMs = 0.0;
        double totalMs = 0.0;
    };
    GpuTimingAverages takeGpuTimingAverages();

private:
    static constexpr std::uint32_t kMaxFramesInFlight = 2;
    // 1024 native vertices + four independently interpolated 512-point waves.
    static constexpr std::uint32_t kMaxWaveVertexCount = 6144;
    static constexpr std::uint32_t kMaxShapeVertices = 32768; // initial capacity; grow per frame slot on demand
    // Four slots x 1024 instances x 100 sides x 27 vertices (fill + four outline passes),
    // plus headroom for motion vectors, borders and spectrum bars.
    static constexpr std::uint32_t kShapeVertexHardLimit = 4 * 1024 * 100 * 27 + 32768;
    static constexpr std::uint32_t kMaxWarpMeshVertices = 128 * 96 * 6;

    // Matches the std140 block shared by feedback.frag and composite.frag.
    struct alignas(16) GlobalUniforms {
        float time = 0.0f;
        float pad0 = 0.0f;
        float resolution[2] = {0.0f, 0.0f};
        float audio[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float feedback[4] = {1.004f, 0.002f, 0.975f, 0.0f};
        float motion[4] = {0.0f, 0.0f, 0.5f, 0.5f}; // dx,dy,cx,cy
        float style[4] = {1.0f, 1.0f, 0.0f, 0.0f}; // sx,sy,warp,-
        float meshDebug[4] = {64.0f, 48.0f, 0.0f, 0.0f}; // cols,rows,grid,address
        float uvDiagnostic[4] = {}; // stage mode, invert output, gamma, classic filter bits
        float echoParams[4] = {0.0f, 2.0f, 0.0f, 0.0f}; // alpha, zoom, orient, classic hue amount
        float shaderTiming[4] = {}; // fps, frame index, reserved
        float shaderAudio[4] = {}; // relative bass, mid, treb, vol
        float shaderAudioAtt[4] = {}; // attenuated versions
        float blurRanges12[4] = {0.f, 1.f, 0.f, 1.f}; // levels 1 and 2 min/max
        float blurRanges3Edge[4] = {0.f, 1.f, 0.25f, 0.f}; // level 3 and edge
        float shaderQ[8][4] = {}; // q1..q32, packed as eight std140 vec4
        float shaderPreset[4] = {}; // preset-relative time, progress, reserved
        float shaderRandPreset[4] = {};
        float shaderRotations[24][4][4] = {}; // 24 matrices, 4 padded columns each
        float shaderHueCorners[4][4] = {}; // TR, TL, BR, BL in UV space
        float warpParams[4] = {1.f,1.f,1.f,0.f};
    };
    static_assert(sizeof(GlobalUniforms) == 1984);
    static_assert(offsetof(GlobalUniforms, shaderPreset) == 336);
    static_assert(offsetof(GlobalUniforms, shaderRandPreset) == 352);
    static_assert(offsetof(GlobalUniforms, shaderRotations) == 368);
    static_assert(offsetof(GlobalUniforms, shaderHueCorners) == 1904);
    static_assert(offsetof(GlobalUniforms, warpParams) == 1968);
    static_assert(offsetof(GlobalUniforms, resolution) == 8);
    static_assert(offsetof(GlobalUniforms, audio) == 16);
    static_assert(offsetof(GlobalUniforms, feedback) == 32);
    static_assert(offsetof(GlobalUniforms, motion) == 48);
    static_assert(offsetof(GlobalUniforms, style) == 64);
    static_assert(offsetof(GlobalUniforms, meshDebug) == 80);
    static_assert(offsetof(GlobalUniforms, uvDiagnostic) == 96);
    static_assert(offsetof(GlobalUniforms, echoParams) == 112);
    static_assert(offsetof(GlobalUniforms, shaderTiming) == 128);
    static_assert(offsetof(GlobalUniforms, shaderAudio) == 144);
    static_assert(offsetof(GlobalUniforms, shaderAudioAtt) == 160);
    static_assert(offsetof(GlobalUniforms, blurRanges12) == 176);
    static_assert(offsetof(GlobalUniforms, blurRanges3Edge) == 192);
    static_assert(offsetof(GlobalUniforms, shaderQ) == 208);

    struct GpuWaveVertex {
        float pos[2];
        float color[4];
    };

    struct GpuShapeVertex {
        float pos[2];
        float color[4];
        float uv[2];
        float textured;
    };

    struct FrameResources {
        VkCommandPool commandPool = VK_NULL_HANDLE;
        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        VkSemaphore imageAvailable = VK_NULL_HANDLE;
        VkSemaphore renderFinished = VK_NULL_HANDLE;
        VkFence inFlight = VK_NULL_HANDLE;
        VkQueryPool gpuTimestampPool = VK_NULL_HANDLE;
        bool gpuTimestampsPending = false;

        VkBuffer uniformBuffer = VK_NULL_HANDLE;
        VkDeviceMemory uniformBufferMemory = VK_NULL_HANDLE;
        void* uniformMapped = nullptr;

        VkDescriptorSet warpDescriptorSet = VK_NULL_HANDLE;
        VkDescriptorSet compositeDescriptorSet = VK_NULL_HANDLE;
        VkDescriptorSet shapeDescriptorSet = VK_NULL_HANDLE; // previous feedback + repeat sampler
        // One descriptor set per horizontal/vertical pass in this frame slot.
        // In-flight sets are not modified until their fence completes.
        std::array<VkDescriptorSet, 6> blurComputeSets{};
        float blurRanges[3][2] = {{0.f,1.f},{0.f,1.f},{0.f,1.f}};
        float blurEdgeDarken = 0.25f;
        // Optional transfer-to-CPU of exactly one blur image at a known frame.
        VkBuffer blurProbeBuffer = VK_NULL_HANDLE;
        VkDeviceMemory blurProbeMemory = VK_NULL_HANDLE;
        void* blurProbeMapped = nullptr;
        bool blurProbePending = false;
        std::uint32_t blurProbeWidth = 0;
        std::uint32_t blurProbeHeight = 0;
        std::uint64_t blurProbeFrame = 0;
        // Optional final-swapchain-color readback, per-frame-slot for safety.
        VkBuffer presentProbeBuffer = VK_NULL_HANDLE;
        VkDeviceMemory presentProbeMemory = VK_NULL_HANDLE;
        void* presentProbeMapped = nullptr;
        bool presentProbePending = false;
        std::uint32_t presentProbeWidth = 0;
        std::uint32_t presentProbeHeight = 0;
        std::uint64_t presentProbeFrame = 0;

        VkBuffer waveBuffer = VK_NULL_HANDLE;
        VkDeviceMemory waveBufferMemory = VK_NULL_HANDLE;
        void* waveMapped = nullptr;
        std::uint32_t waveVertexCount = 0;
        std::uint32_t waveSecondStripStart = 0;
        std::uint32_t waveNativeCount = 0;

        VkBuffer shapeBuffer = VK_NULL_HANDLE;
        VkDeviceMemory shapeBufferMemory = VK_NULL_HANDLE;
        void* shapeMapped = nullptr;
        std::uint32_t shapeVertexCount = 0;
        std::uint32_t shapeCapacity = 0;

        VkBuffer warpMeshBuffer = VK_NULL_HANDLE;
        VkDeviceMemory warpMeshMemory = VK_NULL_HANDLE;
        void* warpMeshMapped = nullptr;
        std::uint32_t warpMeshVertexCount = 0;
        VkBuffer gpuMeshUniformBuffer = VK_NULL_HANDLE;
        VkDeviceMemory gpuMeshUniformMemory = VK_NULL_HANDLE;
        void* gpuMeshUniformMapped = nullptr;
    };

    bool initializeGpuTiming();
    void destroyGpuTiming();
    void collectGpuTiming(FrameResources& frame);

    bool createFrameResources();
    void destroyFrameResources();

    bool createUniformResources();
    void destroyUniformResources();
    bool updateUniforms(const FrameInfo& frame);
    void reportEffectiveUvMapping(const GlobalUniforms& uniform) const;

    bool createWaveResources();
    void destroyWaveResources();
    bool updateWaveBuffer(const FrameInfo& frame);

    bool createWarpMeshResources();
    void destroyWarpMeshResources();
    bool updateWarpMeshBuffer();
    bool createGpuMeshResources();
    void destroyGpuMeshResources();
    bool updateGpuMeshUniforms();
    bool createGpuMeshPipelines(const std::string& vertexSpirvPath);
    void destroyGpuMeshPipelines();
    bool compilePresetGpuShader(const std::string& source, std::string& spirvPath);
    bool compilePresetFragment(const std::string& source, const char* stem);
    void destroyPresetPixelPipelines();
    void restorePresetPixelPipelines();

    bool createShapeResources();
    void destroyShapeResources();
    bool updateShapeBuffer();

    bool recreateSwapchain(std::uint32_t width, std::uint32_t height);

    bool createRenderPass();
    void destroyRenderPass();
    bool createFeedbackRenderPass();
    void destroyFeedbackRenderPass();
    bool createFeedbackTargets();
    void destroyFeedbackTargets();
    bool initializeFeedbackImages();
    bool createBlurTargets();
    void destroyBlurTargets();
    void configureBlurProbe();
    void createBlurProbeResources();
    void destroyBlurProbeResources();
    void collectBlurProbe(FrameResources& frame);
    void recordBlurProbe(VkCommandBuffer cmd, std::uint32_t stageIndex);
    void configurePresentProbe();
    void createPresentProbeResources();
    void destroyPresentProbeResources();
    void collectPresentProbe(FrameResources& frame);
    void recordPresentProbe(VkCommandBuffer cmd);
    bool createBlurComputeResources();
    void destroyBlurComputeResources();
    void updateBlurComputeDescriptors(std::uint32_t readIndex);
    void recordBlurPyramid(VkCommandBuffer cmd, VkImage source);
    void initializeBlurPyramid(VkCommandBuffer cmd);
    void updateFeedbackDescriptorSets(FrameResources& frame, std::uint32_t readIndex,
                                      std::uint32_t writeIndex);

    bool createFramebuffers();
    void destroyFramebuffers();

    bool createDescriptorSetLayout();
    void destroyDescriptorSetLayout();

    bool createDescriptorPool();
    void destroyDescriptorPool();

    bool allocateDescriptorSets();

    bool createGraphicsPipeline();
    bool createCompositePipeline();
    void destroyCompositePipeline();
    bool createFullscreenPipeline(const char* fragmentName, VkRenderPass renderPass,
                                  VkPipeline& outPipeline, bool mesh = false,
                                  const char* customVertexPath = nullptr,
                                  bool procedural = false);
    bool createWavePipeline();
    bool createShapePipeline();
    void destroyGraphicsPipeline();
    void destroyWavePipeline();
    void destroyShapePipeline();

    bool createShaderModuleFromFile(const char* path, VkShaderModule& module);
    bool createBuffer(VkDeviceSize size,
                      VkBufferUsageFlags usage,
                      VkMemoryPropertyFlags properties,
                      VkBuffer& buffer,
                      VkDeviceMemory& memory);
    std::uint32_t findMemoryType(std::uint32_t typeFilter, VkMemoryPropertyFlags properties) const;

    bool acquireImage();
    bool recordAndSubmitDraw();
    bool presentImage();

    void resetPendingDraws();

    SDL_Window* window_ = nullptr;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    FrameInfo currentFrame_{};

    VkContext context_;
    VkSwapchain swapchain_;
    VkPipelineCacheWrapper pipelineCache_;
    VkTextureManager textureManager_;
    VkFramegraph framegraph_;
    VkTextRenderer textRenderer_;

    struct FeedbackTarget {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
    };

    struct ExternalImage {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkSampler sampler = VK_NULL_HANDLE;
    };
    std::array<std::vector<ExternalImage>,2> externalImages_;
    bool uploadExternalImage(ExternalImage&, const std::filesystem::path&, bool, bool, bool);
    bool uploadDecodedTexture(ExternalImage&, const milkdrop_shader::DdsTexture&, bool, bool, bool);
    void destroyExternalImage(ExternalImage&);
    void destroyExternalImages();
    std::array<bool,2> loadExternalImages(const PresetPixelShaders&);
    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkRenderPass feedbackRenderPass_ = VK_NULL_HANDLE;
    VkRenderPass motionRenderPass_ = VK_NULL_HANDLE; // compatible LOAD pass
    std::array<FeedbackTarget, 2> feedbackTargets_{};
    // Packed blur chain: 1/4, 1/8, and 1/16 feedback resolution.
    // A single persistent pyramid retains the preceding iteration for warp.
    struct BlurTarget {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkExtent2D extent{};
    };
    // Queue-ordered image barriers protect this shared pyramid across submissions.
    std::array<BlurTarget, 3> blurTargets_{};
    std::array<BlurTarget, 3> blurScratch_{};
    bool blurPyramidInitialized_ = false;
    VkDescriptorSetLayout blurComputeLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool blurComputePool_ = VK_NULL_HANDLE;
    VkPipelineLayout blurComputePipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline blurComputePipeline_ = VK_NULL_HANDLE;
    bool blurAvailable_ = false;
    bool blurProbeEnabled_ = false;
    bool blurProbeRecorded_ = false;
    unsigned blurProbeStage_ = 1;
    unsigned blurProbeLevel_ = 1;
    std::uint64_t blurProbeAtFrame_ = 60;
    std::uint64_t framesSubmitted_ = 0;
    bool runtimeAuditEnabled_ = false;
    bool auditWarp_ = false, auditComposite_ = false;
    const char* auditMesh_ = "none";
    std::string blurProbeOutputPath_;
    bool presentProbeEnabled_ = false;
    bool presentProbeRecorded_ = false;
    std::uint64_t presentProbeAtFrame_ = 60;
    std::string presentProbeOutputPath_;
    VkSampler feedbackSampler_ = VK_NULL_HANDLE;
    VkSampler feedbackRepeatSampler_ = VK_NULL_HANDLE;
    // HDR is opt-in and affects presentation only; the 2.25c feedback
    // canvas remains 8-bit UNORM with Geiss's original clipping behavior.
    bool hdrRequested_ = false;
    float hdrPaperWhiteNits_ = 200.0f;
    VkFormat feedbackFormat_ = VK_FORMAT_R8G8B8A8_UNORM;
    std::uint32_t feedbackReadIndex_ = 0;
    bool feedbackHasFrame_ = false;
    VkDescriptorSetLayout descriptorSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline graphicsPipeline_ = VK_NULL_HANDLE; // original fullscreen warp
    VkPipeline meshWarpPipeline_ = VK_NULL_HANDLE; // CPU EEL mesh warp
    VkPipeline gpuMeshWarpPipeline_ = VK_NULL_HANDLE;
    VkPipeline gpuMeshUvPipeline_ = VK_NULL_HANDLE;
    std::string gpuMeshSource_;
    std::string failedGpuMeshSource_;
    std::string gpuMeshSpirvPath_;
    GpuWarpProgram gpuFrameProgram_{};
    bool gpuMeshActive_ = false;
    VkPipeline compositePipeline_ = VK_NULL_HANDLE; // present current frame
    VkPipeline presetWarpFullscreen_ = VK_NULL_HANDLE;
    VkPipeline presetWarpMesh_ = VK_NULL_HANDLE;
    VkPipeline presetWarpGpuMesh_ = VK_NULL_HANDLE;
    VkPipeline presetComposite_ = VK_NULL_HANDLE;
    PresetPixelShaders requestedPixelShaders_{};
    std::string compiledPresetWarp_;
    std::string compiledPresetMeshWarp_;
    std::string compiledPresetComposite_;
    VkPipeline uvDiagnosticPipeline_ = VK_NULL_HANDLE;
    VkPipeline meshUvDiagnosticPipeline_ = VK_NULL_HANDLE;
    VkPipeline wavePipeline_ = VK_NULL_HANDLE; // legacy additive line strip
    VkPipeline waveAlphaPipeline_ = VK_NULL_HANDLE;
    VkPipeline wavePointPipeline_ = VK_NULL_HANDLE;
    VkPipeline wavePointAlphaPipeline_ = VK_NULL_HANDLE;
    VkPipeline shapePipeline_ = VK_NULL_HANDLE;
    VkPipeline shapeAdditivePipeline_ = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> framebuffers_;

    std::array<FrameResources, kMaxFramesInFlight> frames_{};
    std::uint32_t currentFrameSlot_ = 0;
    std::uint32_t acquiredImageIndex_ = 0;
    bool frameActive_ = false;
    bool gpuTimingRequested_ = false;
    bool gpuTimingReady_ = false;
    float gpuTimestampPeriodNs_ = 0.0f;
    std::uint32_t gpuTimestampValidBits_ = 0;
    GpuTimingAverages gpuTimingSums_{};
    float audioBass_ = 0.0f;
    float audioMids_ = 0.0f;
    float audioTreble_ = 0.0f;
    float shaderAudio_[4] = {};
    float shaderAudioAtt_[4] = {};
    std::array<float, 32> shaderQRegisters_{};
    milkdrop_shader::PresetInputs shaderInputs_{};
    float feedbackZoom_ = 1.004f;
    float feedbackRotation_ = 0.002f;
    float feedbackDecay_ = 0.975f;
    PresetFeedback presetFeedback_{};
    bool presetFeedbackActive_ = false;
    unsigned warpGridCols_ = 64;
    unsigned warpGridRows_ = 48;
    bool warpGridOverlay_ = false;
    unsigned feedbackAddressMode_ = 0; // 0 border, 1 clamp edge, 2 repeat
    unsigned uvDiagnosticMode_ = 0; // 0 off, 1 base, 2 global, 3 final, 4 delta, 5 outside
    bool uvCpuDiagnostics_ = false;

    struct WaveDrawRange {
        std::uint32_t first = 0;
        std::uint32_t count = 0;
        bool dots = false;
        bool additive = false;
        bool thick = false;
    };
    std::vector<WaveDrawRange> customWaveRanges_;
    std::vector<CustomWaveDraw> pendingCustomWaves_;
    std::vector<WaveVertex> pendingWaves_;
    std::uint32_t pendingWaveSecondStripStart_ = 0;
    static constexpr std::size_t kShapeLayers = static_cast<std::size_t>(ShapeLayer::Count);
    std::array<std::vector<ShapeVertex>, kShapeLayers> pendingShapeLayers_;
    std::array<std::uint32_t, kShapeLayers + 1> shapeLayerOffsets_{};
    std::vector<WarpMeshVertex> pendingWarpMesh_;
};
