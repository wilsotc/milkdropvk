cmake_minimum_required(VERSION 3.24)
project(MilkDropVK LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(MILKDROPVK_ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(MILKDROPVK_BUILD_SHADERS "Compile shaders during build" ON)
option(MILKDROPVK_USE_FFTW "Use the FFTW3f single-precision FFT when available" ON)

find_package(Vulkan REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED sdl2)
pkg_check_modules(SDL2_IMAGE QUIET IMPORTED_TARGET SDL2_image)
pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
find_package(Threads REQUIRED)

if(MILKDROPVK_USE_FFTW)
    pkg_check_modules(FFTW3F QUIET IMPORTED_TARGET fftw3f)
endif()
if(MILKDROPVK_USE_FFTW AND FFTW3F_FOUND)
    message(STATUS "Audio FFT backend: FFTW3f (persistent real-to-complex plan)")
else()
    message(STATUS "Audio FFT backend: precomputed radix-2 fallback")
endif()

function(milkdropvk_audio_fft_backend target)
    if(MILKDROPVK_USE_FFTW AND FFTW3F_FOUND)
        target_link_libraries(${target} PRIVATE PkgConfig::FFTW3F)
        target_compile_definitions(${target} PRIVATE MILKDROPVK_HAVE_FFTW=1)
    endif()
endfunction()

set(MILKDROPVK_SOURCES
	src/app/main.cpp
	src/app/app.cpp
    src/app/capture_audio.cpp
	src/platform/sdl_platform.cpp
	src/platform/pipewire_audio_capture.cpp
	src/renderer/vulkan/vk_context.cpp
	src/renderer/vulkan/vk_swapchain.cpp
	src/renderer/vulkan/vk_renderer.cpp
	src/renderer/vulkan/vk_pipeline_cache.cpp
	src/renderer/vulkan/vk_texture.cpp
	src/renderer/vulkan/vk_framegraph.cpp
	src/renderer/vulkan/vk_text.cpp
	src/milkdrop/plugin_host.cpp
	src/milkdrop/runtime.cpp
	src/milkdrop/preset_player.cpp
    src/milkdrop/preset_expression.cpp
    src/milkdrop/preset_script.cpp
    src/milkdrop/preset_gpu_warp.cpp
    src/milkdrop/preset_warp_mesh.cpp
	src/milkdrop/sound_pipeline.cpp
    src/milkdrop/audio_analysis.cpp
	src/milkdrop/ui_overlay.cpp
	src/legacy/fft.cpp
	src/legacy/state.cpp
	src/legacy/support.cpp
	src/legacy/texmgr.cpp
	src/legacy/textmgr.cpp
	src/legacy/menu.cpp
)

add_executable(milkdropvk ${MILKDROPVK_SOURCES})
milkdropvk_audio_fft_backend(milkdropvk)
if(SDL2_IMAGE_FOUND)
    target_link_libraries(milkdropvk PRIVATE PkgConfig::SDL2_IMAGE)
    target_compile_definitions(milkdropvk PRIVATE MILKDROPVK_HAVE_SDL_IMAGE=1)
else()
    message(STATUS "External texture decoder: SDL BMP only; install SDL2_image for JPG/PNG/TGA")
endif()

target_include_directories(milkdropvk PRIVATE
	${SDL2_INCLUDE_DIRS}
	src
	src/legacy
	third_party/volk
	third_party/vma
	third_party/stb
)

target_link_libraries(milkdropvk PRIVATE
	Vulkan::Vulkan
    ${SDL2_LIBRARIES}
    PkgConfig::PIPEWIRE
    Threads::Threads
    dl
)

target_compile_definitions(milkdropvk PRIVATE
	SDL_MAIN_HANDLED
    MILKDROPVK_SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}/shaders"
    MILKDROPVK_SHADER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders"
    MILKDROPVK_GLSLC="${Vulkan_GLSLC_EXECUTABLE}"
)

target_compile_options(milkdropvk PRIVATE
	-Wall -Wextra -Wpedantic
)

if(MILKDROPVK_ENABLE_ASAN)
	target_compile_options(milkdropvk PRIVATE -fsanitize=address -fno-omit-frame-pointer)
	target_link_options(milkdropvk PRIVATE -fsanitize=address)
endif()

if(MILKDROPVK_BUILD_SHADERS)
	set(SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/shaders)
	set(SHADER_OUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/shaders)
	file(MAKE_DIRECTORY ${SHADER_OUT_DIR})

	set(SHADERS
		${SHADER_DIR}/fullscreen.vert
		${SHADER_DIR}/fullscreen.frag
		${SHADER_DIR}/wave.vert
		${SHADER_DIR}/wave.frag
		${SHADER_DIR}/shape.vert
		${SHADER_DIR}/shape.frag
        ${SHADER_DIR}/feedback.frag
        ${SHADER_DIR}/mesh_warp.vert
        ${SHADER_DIR}/preset_composite.vert
        ${SHADER_DIR}/mesh_feedback.frag
        ${SHADER_DIR}/uv_stage.frag
        ${SHADER_DIR}/mesh_uv_stage.frag
        ${SHADER_DIR}/composite.frag
        ${SHADER_DIR}/blur_pack.comp
	)

	set(SPIRV_OUTPUTS)
	foreach(SHADER ${SHADERS})
		get_filename_component(SHADER_NAME ${SHADER} NAME)
		set(SPIRV ${SHADER_OUT_DIR}/${SHADER_NAME}.spv)

		add_custom_command(
			OUTPUT ${SPIRV}
			COMMAND ${Vulkan_GLSLC_EXECUTABLE} -I${SHADER_DIR} -o ${SPIRV} ${SHADER}
			DEPENDS ${SHADER} ${SHADER_DIR}/warp_uv_common.glsl ${SHADER_DIR}/uv_stage_common.glsl ${SHADER_DIR}/hdr_present.glsl
			COMMENT "Compiling shader ${SHADER_NAME}"
			VERBATIM
		)

		list(APPEND SPIRV_OUTPUTS ${SPIRV})
	endforeach()

	add_custom_target(milkdropvk_shaders ALL DEPENDS ${SPIRV_OUTPUTS})
	add_dependencies(milkdropvk milkdropvk_shaders)
endif()

# Audit target is also available in non-test/release builds.
add_executable(preset_audit
    tools/preset_audit_main.cpp
    src/milkdrop/preset_audit.cpp
    src/milkdrop/preset_script.cpp
    src/milkdrop/preset_gpu_warp.cpp
    src/milkdrop/preset_warp_mesh.cpp
    src/milkdrop/preset_expression.cpp)
target_include_directories(preset_audit PRIVATE src)
target_compile_options(preset_audit PRIVATE -Wall -Wextra -Wpedantic)

# Standalone DSP tests need no running audio daemon or graphics device.
include(CTest)
if(BUILD_TESTING)
    add_executable(preset_directory_test tests/preset_directory_test.cpp)
    target_include_directories(preset_directory_test PRIVATE src)
    target_compile_options(preset_directory_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME preset_directory COMMAND preset_directory_test)

    add_executable(hdr_present_math_test tests/hdr_present_math_test.cpp)
    target_include_directories(hdr_present_math_test PRIVATE src)
    target_compile_options(hdr_present_math_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME hdr_present_math COMMAND hdr_present_math_test)

    # The visual-capture harness has pure-Python unit tests. Only register
    # them when Pillow is available; it is optional for the Vulkan app.
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        execute_process(
            COMMAND "${Python3_EXECUTABLE}" -c "import PIL"
            RESULT_VARIABLE FIDELITY_PIL_AVAILABLE
            OUTPUT_QUIET ERROR_QUIET)
        if(FIDELITY_PIL_AVAILABLE EQUAL 0)
            add_test(NAME fidelity_capture_framework
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/fidelity_capture_test.py" -q)
        endif()
    endif()
    add_executable(audio_analysis_test
        tests/audio_analysis_test.cpp
        src/milkdrop/audio_analysis.cpp
    )
    target_include_directories(audio_analysis_test PRIVATE src)
    milkdropvk_audio_fft_backend(audio_analysis_test)
    target_compile_options(audio_analysis_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME audio_analysis COMMAND audio_analysis_test)
    # Deterministic stereo reference FFT verification; the fallback target
    # deliberately does not receive MILKDROPVK_HAVE_FFTW, even when available.
    add_executable(classic_spectrum_analysis_test
        tests/classic_spectrum_analysis_test.cpp
        src/milkdrop/audio_analysis.cpp)
    target_include_directories(classic_spectrum_analysis_test PRIVATE src)
    target_compile_options(classic_spectrum_analysis_test PRIVATE -Wall -Wextra -Wpedantic)
    milkdropvk_audio_fft_backend(classic_spectrum_analysis_test)
    add_test(NAME classic_spectrum_analysis COMMAND classic_spectrum_analysis_test)

    add_executable(classic_spectrum_fallback_test
        tests/classic_spectrum_analysis_test.cpp
        src/milkdrop/audio_analysis.cpp)
    target_include_directories(classic_spectrum_fallback_test PRIVATE src)
    target_compile_options(classic_spectrum_fallback_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME classic_spectrum_fallback COMMAND classic_spectrum_fallback_test)

    # Gain-relative bass/mid/treb and time-based _att smoothing; assertions
    # stay active in Release builds and on the fallback FFT path.
    add_executable(relative_beat_levels_test
        tests/relative_beat_levels_test.cpp
        src/milkdrop/audio_analysis.cpp)
    target_include_directories(relative_beat_levels_test PRIVATE src)
    target_compile_options(relative_beat_levels_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    milkdropvk_audio_fft_backend(relative_beat_levels_test)
    add_test(NAME relative_beat_levels COMMAND relative_beat_levels_test)

    add_executable(audio_analysis_scheduler_test
        tests/audio_analysis_scheduler_test.cpp)
    target_include_directories(audio_analysis_scheduler_test PRIVATE src)
    target_compile_options(audio_analysis_scheduler_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME audio_analysis_scheduler COMMAND audio_analysis_scheduler_test)

    add_executable(audio_analysis_benchmark
        tests/audio_analysis_benchmark.cpp
        src/milkdrop/audio_analysis.cpp)
    target_include_directories(audio_analysis_benchmark PRIVATE src)
    target_compile_options(audio_analysis_benchmark PRIVATE -O2 -Wall -Wextra -Wpedantic)
    milkdropvk_audio_fft_backend(audio_analysis_benchmark)

    add_executable(preset_audit_test
        tests/preset_audit_test.cpp
        src/milkdrop/preset_audit.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp
        src/milkdrop/preset_expression.cpp)
    target_include_directories(preset_audit_test PRIVATE src)
    target_compile_options(preset_audit_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME preset_audit COMMAND preset_audit_test)

    # Genuine errors found when auditing the original 552-preset corpus.
    # This test uses REQUIRE rather than assert so it also runs in Release.
    add_executable(preset_parser_recovery_test
        tests/preset_parser_recovery_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp
        src/milkdrop/preset_expression.cpp)
    target_include_directories(preset_parser_recovery_test PRIVATE src)
    target_compile_options(preset_parser_recovery_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME preset_parser_recovery COMMAND preset_parser_recovery_test)

    add_executable(geiss_225c_profile_test
        tests/geiss_225c_profile_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_expression.cpp
        src/milkdrop/preset_warp_mesh.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_audit.cpp)
    target_include_directories(geiss_225c_profile_test PRIVATE src)
    target_compile_options(geiss_225c_profile_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME geiss_225c_profile COMMAND geiss_225c_profile_test)

    add_executable(preset_compatibility_test
        tests/preset_compatibility_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp
        src/milkdrop/preset_expression.cpp)
    target_include_directories(preset_compatibility_test PRIVATE src)
    target_compile_options(preset_compatibility_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME preset_compatibility COMMAND preset_compatibility_test)

    # Data-driven .milk behavior checks: production PresetScript state and
    # CPU mesh geometry, without SDL/Vulkan or nondeterministic pixel metrics.
    add_executable(fixture_probe
        tests/fixture_probe.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_expression.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp)
    target_include_directories(fixture_probe PRIVATE src)
    target_compile_options(fixture_probe PRIVATE -Wall -Wextra -Wpedantic)
    if(Python3_Interpreter_FOUND)
        add_test(NAME fixture_semantics
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/scripts/fixture_compatibility.py"
                --cases "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/milkdrop/cases.json"
                --probe "$<TARGET_FILE:fixture_probe>" --quiet)
        add_test(NAME fixture_compatibility_harness
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixture_compatibility_test.py" -q)
        add_test(NAME runtime_preset_audit_harness
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime_preset_audit_test.py")
        add_test(NAME spirv_preset_audit_harness
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/spirv_preset_audit_test.py"
                "$<TARGET_FILE:preset_audit>")
    endif()

    # Strict MilkDrop 2 shader_body subset: parser, GLSL source, independent
    # stage fallback, and source rejection tested with Release assertions on.
    add_executable(pixel_shader_translation_test
        tests/pixel_shader_translation_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_expression.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp)
    target_include_directories(pixel_shader_translation_test PRIVATE src)
    target_compile_options(pixel_shader_translation_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    if(Vulkan_GLSLC_EXECUTABLE)
        target_compile_definitions(pixel_shader_translation_test PRIVATE
            MD_PIXEL_GLSLC="${Vulkan_GLSLC_EXECUTABLE}"
            MD_PIXEL_SHADERS="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    endif()
    target_compile_definitions(pixel_shader_translation_test PRIVATE MD_MATRIX_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/milkdrop/pixel_shaders/comp_matrix_semantics.milk")
    target_compile_definitions(pixel_shader_translation_test PRIVATE MD_DDS_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/milkdrop/pixel_shaders/comp_dds_texture.milk")
    add_test(NAME pixel_shader_translation COMMAND pixel_shader_translation_test)

    add_executable(shader_language_test tests/shader_language_test.cpp)
    target_include_directories(shader_language_test PRIVATE src)
    target_compile_options(shader_language_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME shader_language COMMAND shader_language_test)

    add_executable(external_texture_test tests/external_texture_test.cpp)
    target_include_directories(external_texture_test PRIVATE src)
    target_compile_options(external_texture_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME external_texture COMMAND external_texture_test)

    add_executable(dds_texture_test tests/dds_texture_test.cpp)
    target_include_directories(dds_texture_test PRIVATE src)
    target_compile_options(dds_texture_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    target_compile_definitions(dds_texture_test PRIVATE MD_DDS_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/milkdrop/pixel_shaders/external_assets")
    add_test(NAME dds_texture COMMAND dds_texture_test)

    add_executable(shader_preset_inputs_test tests/shader_preset_inputs_test.cpp)
    target_include_directories(shader_preset_inputs_test PRIVATE src)
    target_compile_options(shader_preset_inputs_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME shader_preset_inputs COMMAND shader_preset_inputs_test)

    # Read/write semantics for bounded HLSL UV and vector-component lvalues.
    add_executable(pixel_shader_component_assignment_test
        tests/pixel_shader_component_assignment_test.cpp)
    target_include_directories(pixel_shader_component_assignment_test PRIVATE src)
    target_compile_options(pixel_shader_component_assignment_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME pixel_shader_component_assignment COMMAND pixel_shader_component_assignment_test)

    # Stage 18: verify composite q register and writable UV source emission
    # before deterministic Vulkan presentation capture validates output pixels.
    add_executable(pixel_shader_composite_inputs_test tests/pixel_shader_composite_inputs_test.cpp)
    target_include_directories(pixel_shader_composite_inputs_test PRIVATE src)
    target_compile_options(pixel_shader_composite_inputs_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME pixel_shader_composite_inputs COMMAND pixel_shader_composite_inputs_test)

    add_executable(pixel_shader_q_registers_test
        tests/pixel_shader_q_registers_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_expression.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp)
    target_include_directories(pixel_shader_q_registers_test PRIVATE src)
    target_compile_options(pixel_shader_q_registers_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME pixel_shader_q_registers COMMAND pixel_shader_q_registers_test)

    # Stage 19: prove time-varying EEL q32 reaches the current-frame shader snapshot.
    add_executable(pixel_shader_q_temporal_test
        tests/pixel_shader_q_temporal_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_expression.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp)
    target_include_directories(pixel_shader_q_temporal_test PRIVATE src)
    target_compile_options(pixel_shader_q_temporal_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME pixel_shader_q_temporal COMMAND pixel_shader_q_temporal_test)

    # Stage 20: adjacent submitted-frame EEL q32 / fixed-clock boundary.
    add_executable(pixel_shader_q_adjacent_frame_test
        tests/pixel_shader_q_adjacent_frame_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_expression.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp)
    target_include_directories(pixel_shader_q_adjacent_frame_test PRIVATE src)
    target_compile_options(pixel_shader_q_adjacent_frame_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME pixel_shader_q_adjacent_frame COMMAND pixel_shader_q_adjacent_frame_test)

    add_executable(pixel_shader_control_flow_test tests/pixel_shader_control_flow_test.cpp)
    target_include_directories(pixel_shader_control_flow_test PRIVATE src)
    target_compile_options(pixel_shader_control_flow_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME pixel_shader_control_flow COMMAND pixel_shader_control_flow_test)

    add_executable(pixel_shader_noise_math_test tests/pixel_shader_noise_math_test.cpp)
    target_include_directories(pixel_shader_noise_math_test PRIVATE src)
    target_compile_options(pixel_shader_noise_math_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME pixel_shader_noise_math COMMAND pixel_shader_noise_math_test)

    add_executable(pixel_shader_blur_math_test tests/pixel_shader_blur_math_test.cpp)
    target_include_directories(pixel_shader_blur_math_test PRIVATE src)
    target_compile_options(pixel_shader_blur_math_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    target_compile_definitions(pixel_shader_blur_math_test PRIVATE MD_SOURCE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME pixel_shader_blur_math COMMAND pixel_shader_blur_math_test)

    add_executable(pixel_shader_blur_pack_test tests/pixel_shader_blur_pack_test.cpp)
    target_include_directories(pixel_shader_blur_pack_test PRIVATE src)
    target_compile_options(pixel_shader_blur_pack_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    target_compile_definitions(pixel_shader_blur_pack_test PRIVATE MD_SOURCE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME pixel_shader_blur_pack COMMAND pixel_shader_blur_pack_test)

    add_executable(pixel_shader_blur_filter_test tests/pixel_shader_blur_filter_test.cpp)
    target_include_directories(pixel_shader_blur_filter_test PRIVATE src)
    target_compile_options(pixel_shader_blur_filter_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    target_compile_definitions(pixel_shader_blur_filter_test PRIVATE MD_SOURCE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME pixel_shader_blur_filter COMMAND pixel_shader_blur_filter_test)

    add_executable(blur_reference_capture tests/blur_reference_capture.cpp)
    target_include_directories(blur_reference_capture PRIVATE src)
    target_compile_options(blur_reference_capture PRIVATE -Wall -Wextra -Wpedantic)

    add_executable(deterministic_capture_clock_test tests/deterministic_capture_clock_test.cpp)
    target_include_directories(deterministic_capture_clock_test PRIVATE src)
    target_compile_options(deterministic_capture_clock_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME deterministic_capture_clock COMMAND deterministic_capture_clock_test)

    add_executable(present_gpu_probe_test tests/present_gpu_probe_test.cpp)
    target_include_directories(present_gpu_probe_test PRIVATE src)
    target_compile_options(present_gpu_probe_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME present_gpu_probe COMMAND present_gpu_probe_test)

    add_executable(blur_gpu_probe_test tests/blur_gpu_probe_test.cpp)
    target_include_directories(blur_gpu_probe_test PRIVATE src)
    target_compile_options(blur_gpu_probe_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME blur_gpu_probe COMMAND blur_gpu_probe_test)

    if(Python3_Interpreter_FOUND)
        add_test(NAME blur_gpu_compare_harness
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/blur_gpu_compare_test.py")
        add_test(NAME blur_gpu_spatial_harness
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/blur_gpu_spatial_test.py")
        add_test(NAME blur_gpu_channels_harness
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/blur_gpu_channels_test.py")
    endif()

    add_executable(pixel_shader_sampler_math_test tests/pixel_shader_sampler_math_test.cpp)
    target_include_directories(pixel_shader_sampler_math_test PRIVATE src)
    target_compile_options(pixel_shader_sampler_math_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME pixel_shader_sampler_math COMMAND pixel_shader_sampler_math_test)

    add_executable(custom_wave_geometry_test
        tests/custom_wave_geometry_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp
        src/milkdrop/preset_expression.cpp)
    target_include_directories(custom_wave_geometry_test PRIVATE src)
    target_compile_options(custom_wave_geometry_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME custom_wave_geometry COMMAND custom_wave_geometry_test)

    # Deterministic PCM/spectrum mapping, smoothing, scaling and safe 512-PCM
    # behavior. These checks run with assertions enabled in Release builds.
    add_executable(custom_wave_audio_mapping_test
        tests/custom_wave_audio_mapping_test.cpp
        src/milkdrop/preset_expression.cpp)
    target_include_directories(custom_wave_audio_mapping_test PRIVATE src)
    target_compile_options(custom_wave_audio_mapping_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME custom_wave_audio_mapping COMMAND custom_wave_audio_mapping_test)

    add_executable(wave_raster_passes_test tests/wave_raster_passes_test.cpp)
    target_include_directories(wave_raster_passes_test PRIVATE src)
    target_compile_options(wave_raster_passes_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME wave_raster_passes COMMAND wave_raster_passes_test)

    add_executable(custom_shape_geometry_test
        tests/custom_shape_geometry_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp
        src/milkdrop/preset_expression.cpp)
    target_include_directories(custom_shape_geometry_test PRIVATE src)
    target_compile_options(custom_shape_geometry_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME custom_shape_geometry COMMAND custom_shape_geometry_test)

    add_executable(classic_overlay_geometry_test
        tests/classic_overlay_geometry_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp
        src/milkdrop/preset_expression.cpp)
    target_include_directories(classic_overlay_geometry_test PRIVATE src)
    target_compile_options(classic_overlay_geometry_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME classic_overlay_geometry COMMAND classic_overlay_geometry_test)

    add_executable(preset_script_test
        tests/preset_script_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp
        src/milkdrop/preset_expression.cpp
    )
    target_include_directories(preset_script_test PRIVATE src)
    target_compile_options(preset_script_test PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_definitions(preset_script_test PRIVATE
        PRESET_FIXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/presets/starter-feedback.milk")
    add_test(NAME preset_script COMMAND preset_script_test)
    add_executable(video_echo_math_test tests/video_echo_math_test.cpp)
    target_include_directories(video_echo_math_test PRIVATE src)
    target_compile_options(video_echo_math_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME video_echo_math COMMAND video_echo_math_test)
    add_executable(classic_composite_test tests/classic_composite_test.cpp)
    target_include_directories(classic_composite_test PRIVATE src)
    target_compile_options(classic_composite_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME classic_composite COMMAND classic_composite_test)
    add_executable(waveform_geometry_test tests/waveform_geometry_test.cpp)
    target_include_directories(waveform_geometry_test PRIVATE src)
    target_compile_options(waveform_geometry_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME waveform_geometry COMMAND waveform_geometry_test)

    add_executable(preset_warp_mesh_test
        tests/preset_warp_mesh_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_expression.cpp
        src/milkdrop/preset_warp_mesh.cpp
    )
    target_include_directories(preset_warp_mesh_test PRIVATE src)
    target_compile_options(preset_warp_mesh_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME preset_warp_mesh COMMAND preset_warp_mesh_test)
    add_executable(gpu_warp_source_test
        tests/gpu_warp_source_test.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp
        src/milkdrop/preset_expression.cpp)
    target_include_directories(gpu_warp_source_test PRIVATE src)
    target_compile_options(gpu_warp_source_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME gpu_warp_source COMMAND gpu_warp_source_test)

    # Optional CPU-side benchmark; its timing is not an automated pass/fail test.
    add_executable(warp_frame_benchmark
        tests/warp_frame_benchmark.cpp
        src/milkdrop/preset_script.cpp
        src/milkdrop/preset_gpu_warp.cpp
        src/milkdrop/preset_warp_mesh.cpp
        src/milkdrop/preset_expression.cpp)
    target_include_directories(warp_frame_benchmark PRIVATE src)
    target_compile_options(warp_frame_benchmark PRIVATE -O2 -Wall -Wextra -Wpedantic)

    add_executable(fps_limit_test tests/fps_limit_test.cpp)
    target_include_directories(fps_limit_test PRIVATE src)
    target_compile_options(fps_limit_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME fps_limit COMMAND fps_limit_test)

    add_executable(gpu_timing_math_test tests/gpu_timing_math_test.cpp)
    target_include_directories(gpu_timing_math_test PRIVATE src)
    target_compile_options(gpu_timing_math_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME gpu_timing_math COMMAND gpu_timing_math_test)

    add_executable(warp_uv_math_test tests/warp_uv_math_test.cpp)
    target_include_directories(warp_uv_math_test PRIVATE src)
    target_compile_options(warp_uv_math_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME warp_uv_math COMMAND warp_uv_math_test)

    # Release defines NDEBUG: without explicitly undefining it, asserts in our
    # C++ test executables (including loadText() calls inside assert) vanish.
    # Keep checks and their side effects enabled in every build configuration.
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        foreach(mdvk_assert_test IN ITEMS
            audio_analysis_test audio_analysis_scheduler_test preset_audit_test
            preset_parser_recovery_test preset_compatibility_test preset_script_test
            waveform_geometry_test preset_warp_mesh_test gpu_warp_source_test
            fps_limit_test gpu_timing_math_test warp_uv_math_test)
            target_compile_options(${mdvk_assert_test} PRIVATE -UNDEBUG)
        endforeach()
    endif()

endif()
