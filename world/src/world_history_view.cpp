#include "ngl/world_history_view.hpp"

namespace ngl::world {

WorldHistoryPage chronicle_page(std::size_t record_count,
                                std::size_t requested_page,
                                std::size_t page_size) noexcept {
    if (record_count == 0U || page_size == 0U) return {};

    const std::size_t remainder = record_count % page_size;
    const std::size_t page_count =
        record_count / page_size + (remainder == 0U ? 0U : 1U);
    const std::size_t page_index =
        requested_page < page_count ? requested_page : page_count - 1U;
    const std::size_t begin = page_index * page_size;
    const std::size_t remaining = record_count - begin;
    const std::size_t count = remaining < page_size ? remaining : page_size;

    return {page_index, page_count, begin, begin + count};
}

} // namespace ngl::world
