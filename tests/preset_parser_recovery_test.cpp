#include "milkdrop/preset_script.h"

#include <cmath>
#include <iostream>
#include <string>

// These are intentionally minimal versions of failures found in the classic
// MilkDrop corpus. They contain no third-party preset source files.
#define REQUIRE(condition) do { if (!(condition)) { \
    std::cerr << "FAIL " << __FILE__ << ':' << __LINE__ \
              << " " #condition << '\n'; return 1; \
} } while (false)

static bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

int main() {
    std::string error;
    PresetScript chunks;
    REQUIRE(chunks.loadText(R"([preset00]
per_frame_1=le=3;bth=2;
per_frame_2=bth=if(above(le,bth),le+2,
per_frame_3=bth+.07/(bth-12));
per_frame_4=is_beat=1;
per_frame_5=k1=is_
per_frame_6=beat*equal(4%2,0);
per_frame_7=unused+4;
per_frame_8=q1=5; // newline terminates the comment
per_frame_9=q2=q1+1;
per_pixel_1=dx=dx+0.01*(sin(x)
per_pixel_2=*2);
)", error));
    FrameInfo frame{};
    SoundInfo sound{};
    chunks.update(frame, sound);
    REQUIRE(near(chunks.variable("bth"), 5.0));
    REQUIRE(near(chunks.variable("k1"), 1.0));
    REQUIRE(near(chunks.variable("q2"), 6.0));
    REQUIRE(near(chunks.variable("unused"), 0.0)); // discard expression result
    REQUIRE(chunks.hasPerPixel() && chunks.hasGpuWarp());
    REQUIRE(chunks.gpuWarpProgram(sound, 8, 8, 0.3f).vertexSource.find("sin(") != std::string::npos);

    PresetProgram bits;
    PresetProgram::Variables variables;
    REQUIRE(bits.compile("a=7; a&=3; a|=4; a~=1; b=6&3|1~2; "
                         "c=3.9&1.2; d=2&1==0; e=1||0&&0;", error));
    bits.execute(variables);
    REQUIRE(near(variables["a"], 6));
    REQUIRE(near(variables["b"], 1));
    REQUIRE(near(variables["c"], 1));
    REQUIRE(near(variables["d"], 1));
    REQUIRE(near(variables["e"], 0)); // && and || have equal EEL precedence

    PresetScript gpuBits;
    REQUIRE(gpuBits.loadText(R"([preset00]
per_pixel_1=dx=dx+0.001*(int(x*10)&7);
per_pixel_2=dy=dy+0.001*(int(y*10)|3);
per_pixel_3=rot=rot+0.001*(int(rad*10)~2);
)", error));
    REQUIRE(gpuBits.hasGpuWarp());
    const auto gpu = gpuBits.gpuWarpProgram(sound, 4, 4, 0.3f).vertexSource;
    REQUIRE(gpu.find("int(clamp(") != std::string::npos);
    REQUIRE(gpu.find(" & ") != std::string::npos);
    REQUIRE(gpu.find(" | ") != std::string::npos);
    REQUIRE(gpu.find(" ^ ") != std::string::npos);

    // Preserve original support for independent fields without explicit ';'.
    PresetScript legacy;
    REQUIRE(legacy.loadText("[preset00]\nper_frame_1=q1=2\nper_frame_2=q2=q1+1\n", error));
    legacy.update(frame, sound);
    REQUIRE(near(legacy.variable("q2"), 3));
    REQUIRE(!legacy.warnings().empty()); // audit can distinguish recovered syntax

    // Invalid static data must not be silently replaced by a guessed value.
    PresetScript malformed;
    REQUIRE(!malformed.loadText("[preset00]\nrot=-\nper_frame_1=rot=1;\n", error));
    REQUIRE(error.find("Invalid static value") != std::string::npos);

    std::cout << "preset_parser_recovery_test passed\n";
}
