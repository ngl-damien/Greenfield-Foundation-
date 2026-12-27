#pragma once

#include <cstddef>

namespace ngl::world {

// A deterministic, read-only slice of an append-ordered Chronicle. The range
// is half-open [begin, end); it never changes the underlying history.
struct WorldHistoryPage {
    std::size_t page_index = 0;
    std::size_t page_count = 0;
    std::size_t begin = 0;
    std::size_t end = 0;

    bool has_previous() const noexcept {
        return page_count > 0U && page_index > 0U;
    }

    bool has_next() const noexcept {
        return page_count > 0U && page_index + 1U < page_count;
    }
};

// Returns a clamped page. Empty histories and zero page sizes have no pages.
WorldHistoryPage chronicle_page(std::size_t record_count,
                                std::size_t requested_page,
                                std::size_t page_size) noexcept;

} // namespace ngl::world
