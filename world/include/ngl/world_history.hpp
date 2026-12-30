#pragma once

#include <map>
#include <string>
#include <vector>

namespace ngl::world {

// Provenance is declared by the submitter. This enum does not authenticate
// the actor or independently verify the asserted source class.
enum class WorldHistoryProvenance {
    founder_provided,
    claimed_observation,
    derived,
    assistant_generated,
    unknown
};

// These are attributed reports/submissions, not adjudicated canonical outcomes.
// In particular, a rejection/failure/cancellation record does not itself prove
// that the reported disposition occurred or authorize a consequential action.
enum class WorldHistoryKind {
    proposal_submitted,
    dissent_submitted,
    contradiction_reported,
    claim_rejection_reported,
    experiment_failure_reported,
    action_cancellation_reported,
    correction_submitted,
    objective_report_pending,
    objective_report_acknowledged
};

struct WorldHistoryEvent {
    std::string event_id;
    std::string actor_id;   // Attribution label only; not authenticated identity.
    std::string subject_id;
    WorldHistoryKind kind = WorldHistoryKind::proposal_submitted;
    std::string summary;
    std::vector<std::string> related_event_ids;
    std::vector<std::string> evidence_refs; // References only; never verified here.
    std::string declared_at; // Submitter-supplied time claim; not a trusted timestamp.
    WorldHistoryProvenance declared_provenance = WorldHistoryProvenance::unknown;
};

enum class WorldHistoryStoreStatus {
    ok,
    not_found,
    invalid_header,
    unsupported_record_version,
    truncated_record,
    checksum_mismatch,
    invalid_record,
    record_too_large,
    io_error
};

struct WorldHistoryReadResult {
    WorldHistoryStoreStatus status = WorldHistoryStoreStatus::ok;
    std::vector<WorldHistoryEvent> records;
};

enum class WorldHistoryStoreAppendStatus {
    appended,
    replayed,
    event_id_conflict,
    invalid_record,
    io_error
};

class WorldHistoryStore {
public:
    virtual ~WorldHistoryStore() = default;
    virtual WorldHistoryReadResult read_all() const = 0;
    virtual WorldHistoryStoreAppendStatus append(const WorldHistoryEvent& event) = 0;
};

// Append-only local report history. The format checksum detects accidental
// corruption only; it is not an authorship, authenticity, or tamper-proof seal.
class FileWorldHistoryStore final : public WorldHistoryStore {
public:
    explicit FileWorldHistoryStore(std::string path);
    WorldHistoryReadResult read_all() const override;
    WorldHistoryStoreAppendStatus append(const WorldHistoryEvent& event) override;

private:
    std::string path_;
};

enum class WorldChronicleAppendStatus {
    accepted,
    replayed,
    event_id_conflict,
    invalid_event,
    storage_error
};

// A separate, non-progression chronicle. It has no QuestCatalog, reward,
// PlayerProjection, approval, or authority interface by design.
class WorldChronicle {
public:
    explicit WorldChronicle(WorldHistoryStore* store = nullptr);

    WorldChronicleAppendStatus append(const WorldHistoryEvent& event);
    const std::vector<WorldHistoryEvent>& records() const noexcept { return records_; }
    WorldHistoryStoreStatus restore_status() const noexcept { return restore_status_; }

private:
    WorldHistoryStoreStatus restore();

    WorldHistoryStore* store_;
    WorldHistoryStoreStatus restore_status_ = WorldHistoryStoreStatus::ok;
    std::vector<WorldHistoryEvent> records_;
    std::map<std::string, WorldHistoryEvent> by_event_id_;
};

} // namespace ngl::world
