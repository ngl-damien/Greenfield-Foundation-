#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace ngl::world {

inline bool rgba8888_surface_metadata_valid(
    const void* bits, int width, int height, int stride) noexcept {
    if (bits == nullptr || width <= 0 || height <= 0 || stride < width) {
        return false;
    }
    const auto row_stride = static_cast<std::size_t>(stride);
    const auto rows = static_cast<std::size_t>(height);
    const auto max = std::numeric_limits<std::size_t>::max();
    if (rows > max / row_stride) return false;
    const auto pixel_count = rows * row_stride;
    return pixel_count <= max / sizeof(std::uint32_t);
}

inline bool fill_rgba8888_rect(
    std::uint32_t* pixels, int width, int height, int stride,
    int x, int y, int rect_width, int rect_height,
    std::uint32_t color) noexcept {
    if (!rgba8888_surface_metadata_valid(pixels, width, height, stride) ||
        rect_width <= 0 || rect_height <= 0) {
        return false;
    }
    const auto left = std::max<std::int64_t>(0, static_cast<std::int64_t>(x));
    const auto top = std::max<std::int64_t>(0, static_cast<std::int64_t>(y));
    const auto right = std::min<std::int64_t>(
        width, static_cast<std::int64_t>(x) + rect_width);
    const auto bottom = std::min<std::int64_t>(
        height, static_cast<std::int64_t>(y) + rect_height);
    if (right <= left || bottom <= top) return false;

    const auto row_stride = static_cast<std::size_t>(stride);
    const auto first_column = static_cast<std::size_t>(left);
    const auto column_count = static_cast<std::size_t>(right - left);
    for (auto row = top; row < bottom; ++row) {
        const auto row_offset = static_cast<std::size_t>(row) * row_stride;
        const auto begin = row_offset + first_column;
        std::fill_n(pixels + begin, column_count, color);
    }
    return true;
}

} // namespace ngl::world
