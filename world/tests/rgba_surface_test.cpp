#include "ngl/rgba_surface.hpp"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

using ngl::world::fill_rgba8888_rect;
using ngl::world::rgba8888_surface_metadata_valid;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    constexpr std::uint32_t sentinel = 0x11223344U;
    constexpr std::uint32_t ink = 0xAABBCCDDU;

    std::vector<std::uint32_t> pixels(6U * 4U, sentinel);
    require(rgba8888_surface_metadata_valid(pixels.data(), 4, 4, 6),
            "valid padded RGBA surface metadata is accepted");
    require(fill_rgba8888_rect(pixels.data(), 4, 4, 6, 0, 0, 4, 4, ink),
            "full-surface fill succeeds");
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            require(pixels[static_cast<std::size_t>(row * 6 + column)] == ink,
                    "visible pixels are filled");
        }
        require(pixels[static_cast<std::size_t>(row * 6 + 4)] == sentinel &&
                    pixels[static_cast<std::size_t>(row * 6 + 5)] == sentinel,
                "row padding is never overwritten");
    }

    std::vector<std::uint32_t> clipped(5U * 3U, sentinel);
    require(fill_rgba8888_rect(clipped.data(), 4, 3, 5, -1, -1, 3, 3, ink),
            "partially visible rectangle is clipped");
    require(clipped[0] == ink && clipped[1] == ink &&
                clipped[5] == ink && clipped[6] == ink,
            "clipped rectangle writes only its visible 2x2 region");
    require(clipped[2] == sentinel && clipped[10] == sentinel,
            "clipped fill preserves untouched pixels and padding");

    require(!fill_rgba8888_rect(clipped.data(), 4, 3, 5, 1, 1, 0, 2, ink),
            "zero-width rectangle is rejected");
    require(!fill_rgba8888_rect(clipped.data(), 4, 3, 5, 1, 1, 2, -1, ink),
            "negative-height rectangle is rejected");
    require(!fill_rgba8888_rect(clipped.data(), 4, 3, 5,
                                std::numeric_limits<int>::max(), 1,
                                std::numeric_limits<int>::max(), 1, ink),
            "extreme rectangle edge clips without signed overflow");

    require(!rgba8888_surface_metadata_valid(nullptr, 4, 3, 5),
            "null pixel storage is rejected");
    require(!rgba8888_surface_metadata_valid(clipped.data(), 0, 3, 5),
            "zero width is rejected");
    require(!rgba8888_surface_metadata_valid(clipped.data(), 4, 0, 5),
            "zero height is rejected");
    require(!rgba8888_surface_metadata_valid(clipped.data(), 4, 3, 3),
            "stride smaller than width is rejected");
    require(!rgba8888_surface_metadata_valid(clipped.data(), 4, 3, -1),
            "negative stride is rejected");
    require(!fill_rgba8888_rect(nullptr, 4, 3, 5, 0, 0, 4, 3, ink),
            "fill fails closed when pixel storage is null");
    return 0;
}
