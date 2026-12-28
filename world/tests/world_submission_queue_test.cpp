#include "ngl/world_submission_queue.hpp"

#include <atomic>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace ngl::world;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    ObjectiveReportQueue queue;
    require(queue.size() == 0U, "a new queue is empty");
    require(queue.take_all().empty(), "draining an empty queue is safe");

    require(queue.enqueue({"quest-a", "objective-a", "first"}),
            "first report is queued");
    require(queue.enqueue({"quest-b", "objective-b", "second"}),
            "second report is queued");
    auto ordered = queue.take_all();
    require(ordered.size() == 2U, "both reports are drained");
    require(ordered[0].content == "first" && ordered[1].content == "second",
            "single-thread enqueue order is preserved");
    require(queue.size() == 0U, "drain empties the queue");

    for (std::size_t i = 0; i < ObjectiveReportQueue::kMaxPending; ++i) {
        require(queue.enqueue({"q", "o", "report-" + std::to_string(i)}),
                "queue accepts reports up to its fixed bound");
    }
    require(!queue.enqueue({"q", "o", "overflow"}),
            "queue rejects work beyond its fixed bound");
    require(queue.size() == ObjectiveReportQueue::kMaxPending,
            "overflow does not change queue size");
    require(queue.take_all().size() == ObjectiveReportQueue::kMaxPending,
            "bounded queue can be drained completely");

    constexpr int thread_count = 8;
    constexpr int reports_per_thread = 8;
    std::vector<std::thread> workers;
    std::atomic<bool> all_accepted{true};
    for (int worker = 0; worker < thread_count; ++worker) {
        workers.emplace_back([worker, &queue, &all_accepted]() {
            for (int item = 0; item < reports_per_thread; ++item) {
                const auto id = std::to_string(worker) + "-" + std::to_string(item);
                if (!queue.enqueue({"quest", "objective", id})) {
                    all_accepted.store(false, std::memory_order_relaxed);
                }
            }
        });
    }
    for (auto& worker : workers) worker.join();

    require(all_accepted.load(std::memory_order_relaxed),
            "concurrent enqueue accepts all entries within capacity");
    const auto concurrent = queue.take_all();
    require(concurrent.size() ==
                static_cast<std::size_t>(thread_count * reports_per_thread),
            "concurrent enqueue loses no accepted report");
    std::set<std::string> ids;
    for (const auto& report : concurrent) ids.insert(report.content);
    require(ids.size() == concurrent.size(),
            "concurrent enqueue preserves every distinct report exactly once");
    require(queue.size() == 0U, "concurrent drain empties the queue");
    return 0;
}
