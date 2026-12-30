#include "ngl/world_history_view.hpp"

#include <limits>
#include <stdexcept>

using ngl::world::WorldHistoryPage;
using ngl::world::chronicle_page;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    const auto empty = chronicle_page(0U, 0U, 2U);
    require(empty.page_count == 0U && empty.begin == 0U && empty.end == 0U,
            "an empty chronicle has no pages");

    const auto zero_size = chronicle_page(4U, 0U, 0U);
    require(zero_size.page_count == 0U && zero_size.begin == 0U &&
                zero_size.end == 0U,
            "a zero page size fails closed to an empty range");

    const auto one = chronicle_page(1U, 0U, 2U);
    require(one.page_count == 1U && one.page_index == 0U &&
                one.begin == 0U && one.end == 1U &&
                !one.has_previous() && !one.has_next(),
            "one retained record occupies one page");

    const auto two = chronicle_page(2U, 0U, 2U);
    require(two.page_count == 1U && two.begin == 0U && two.end == 2U,
            "an exact page boundary does not create an empty trailing page");

    const auto first = chronicle_page(5U, 0U, 2U);
    const auto middle = chronicle_page(5U, 1U, 2U);
    const auto last = chronicle_page(5U, 2U, 2U);
    require(first.begin == 0U && first.end == 2U &&
                !first.has_previous() && first.has_next(),
            "the first page exposes only a forward page transition");
    require(middle.begin == 2U && middle.end == 4U &&
                middle.has_previous() && middle.has_next(),
            "middle pages preserve contiguous append-order ranges");
    require(last.begin == 4U && last.end == 5U &&
                last.has_previous() && !last.has_next(),
            "the final partial page retains the final record");

    const auto clamped = chronicle_page(5U, 99U, 2U);
    require(clamped.page_index == 2U && clamped.begin == 4U &&
                clamped.end == 5U,
            "out-of-range page requests clamp to the last retained page");

    const auto extreme = chronicle_page(
        std::numeric_limits<std::size_t>::max(),
        std::numeric_limits<std::size_t>::max(), 2U);
    require(extreme.end == std::numeric_limits<std::size_t>::max() &&
                extreme.begin < extreme.end && !extreme.has_next(),
            "page arithmetic remains bounded at the size_t limit");

    return 0;
}
