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

    require(queue.enqueue({"event-a", "quest-a", "objective-a", "first", "time-a"}),
            "first report is queued");
    require(queue.enqueue({"event-b", "quest-b", "objective-b", "second", "time-b"}),
            "second report is queued");
    PendingObjectiveReport first;
    require(queue.peek_front(first), "the oldest report can be inspected without removal");
    require(first.event_id == "event-a" && first.content == "first" &&
                first.declared_at == "time-a",
            "the front report keeps its stable id and content");
    PendingObjectiveReport retry;
    require(queue.peek_front(retry) && retry.event_id == first.event_id &&
                retry.declared_at == first.declared_at,
            "retry inspection preserves the same idempotency key");
    require(queue.size() == 2U, "inspection does not remove pending work");
    require(queue.pop_front(), "successful commit acknowledges the front report");
    require(queue.peek_front(first) && first.event_id == "event-b" &&
                first.content == "second",
            "acknowledgement advances to the next report in FIFO order");
    require(queue.pop_front(), "second successful commit is acknowledged");
    require(!queue.peek_front(first), "empty queue has no pending report");
    require(queue.size() == 0U, "acknowledged queue is empty");

    for (std::size_t i = 0; i < ObjectiveReportQueue::kMaxPending; ++i) {
        require(queue.enqueue({"event-" + std::to_string(i), "q", "o", "report-" + std::to_string(i), "time"}),
                "queue accepts reports up to its fixed bound");
    }
    require(!queue.enqueue({"event-overflow", "q", "o", "overflow", "time"}),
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
                if (!queue.enqueue({"event-" + id, "quest", "objective", id, "time"})) {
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
