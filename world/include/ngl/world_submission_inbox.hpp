#pragma once

#include "ngl/world_history.hpp"
#include "ngl/world_submission_queue.hpp"

#include <mutex>
#include <vector>

namespace ngl::world {

enum class ObjectiveReportInboxStatus {
    accepted,
    replayed,
    queue_full,
    event_id_conflict,
    invalid_input,
    storage_error
};

// Durable, append-only pending inbox. A pending record is written and fsynced
// before enqueue reports success. A separate acknowledgement record is written
// only after the Chronicle confirms accepted/replayed. On restart, unacknowledged
// reports are reconstructed and replayed with their original event IDs/payloads.
// CRC32 is accidental-corruption detection, not authentication or tamper proofing.
class DurableObjectiveReportInbox {
public:
    static constexpr std::size_t kMaxPending = 64U;

    explicit DurableObjectiveReportInbox(WorldHistoryStore* store) : store_(store) {}

    ObjectiveReportInboxStatus enqueue(const PendingObjectiveReport& report);
    WorldHistoryStoreStatus peek_front(PendingObjectiveReport& report, bool& found) const;
    ObjectiveReportInboxStatus acknowledge(const std::string& event_id,
                                            const std::string& acknowledged_at);

private:
    WorldHistoryStoreStatus load_pending_unlocked(
        std::vector<PendingObjectiveReport>& pending,
        std::vector<WorldHistoryEvent>* journal_records = nullptr,
        bool* journal_exists = nullptr) const;

    WorldHistoryStore* store_ = nullptr;
    mutable std::mutex mutex_;
};

} // namespace ngl::world
