#pragma once

#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace ngl::world {

struct PendingObjectiveReport {
    std::string quest_id;
    std::string objective_id;
    std::string content;
};

// Thread-safe, bounded handoff from the Android UI/JNI thread to the
// NativeActivity event loop. The event loop alone mutates the Chronicle.
class ObjectiveReportQueue {
public:
    static constexpr std::size_t kMaxPending = 64U;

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
