#include "renderer/wave_raster_passes.h"
#include <cassert>
#include <iostream>
#ifdef NDEBUG
#error "Wave raster pass tests must keep assertions in Release (-UNDEBUG)"
#endif
int main() {
    assert(wave_raster::passCount(false) == 1);
    assert(wave_raster::passCount(true) == 4);
    const auto p0 = wave_raster::passOffset(0);
    const auto p1 = wave_raster::passOffset(1);
    const auto p2 = wave_raster::passOffset(2);
    const auto p3 = wave_raster::passOffset(3);
    assert(p0.x == 0 && p0.y == 0);
    assert(p1.x == 1 && p1.y == 0);
    assert(p2.x == 0 && p2.y == 1);
    assert(p3.x == 1 && p3.y == 1);
    // No fractional offsets, no unwanted shift in the thin-wave case.
    for (std::size_t i = 0; i < wave_raster::passCount(true); ++i) {
        auto p = wave_raster::passOffset(i);
        assert((p.x == 0 || p.x == 1) && (p.y == 0 || p.y == 1));
    }
    std::cout << "wave_raster_passes_test passed\n";
}
