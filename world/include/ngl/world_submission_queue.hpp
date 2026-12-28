#pragma once

#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace ngl::world {

struct PendingObjectiveReport {
    // Assigned before enqueue so retries reuse the same idempotency key.
    std::string event_id;
    std::string quest_id;
    std::string objective_id;
    std::string content;
    // Captured before enqueue so retry replays the identical Chronicle payload.
    std::string declared_at;
};

// Thread-safe, bounded handoff from the Android UI/JNI thread to the
// NativeActivity event loop. The event loop alone mutates the Chronicle.
class ObjectiveReportQueue {
public:
    static constexpr std::size_t kMaxPending = 64U;

    bool peek_front(PendingObjectiveReport& report) const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (pending_.empty()) return false;
        report = pending_.front();
        return true;
    }

    bool pop_front() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (pending_.empty()) return false;
        pending_.pop_front();
        return true;
    }

    bool enqueue(PendingObjectiveReport report) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (pending_.size() >= kMaxPending) return false;
        pending_.push_back(std::move(report));
        return true;
    }

    std::vector<PendingObjectiveReport> take_all() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<PendingObjectiveReport> result;
        result.reserve(pending_.size());
        while (!pending_.empty()) {
            result.push_back(std::move(pending_.front()));
            pending_.pop_front();
        }
        return result;
    }

    std::size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return pending_.size();
    }

private:
    mutable std::mutex mutex_;
    std::deque<PendingObjectiveReport> pending_;
};

} // namespace ngl::world
