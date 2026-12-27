#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace ngl::world {

struct EvidenceCandidate {
    std::string evidence_id;
    std::string subject_id;
    std::string scope_id;
    std::string artifact_sha256;
    std::string source_uri;
};

class VerifiedEvidence {
public:
    const std::string& evidence_id() const noexcept { return evidence_id_; }
    const std::string& subject_id() const noexcept { return subject_id_; }
    const std::string& scope_id() const noexcept { return scope_id_; }
    const std::string& artifact_sha256() const noexcept { return artifact_sha256_; }
    const std::string& source_uri() const noexcept { return source_uri_; }

private:
    explicit VerifiedEvidence(const EvidenceCandidate& candidate);
    std::string evidence_id_;
    std::string subject_id_;
    std::string scope_id_;
    std::string artifact_sha256_;
    std::string source_uri_;
    friend class EvidenceVerifier;
};

// This adapter is the explicit trust boundary. Its callback must inspect the
// referenced artifact; a model assertion or caller-supplied boolean is not evidence.
class EvidenceVerifier {
public:
    using Policy = std::function<bool(const EvidenceCandidate&, const std::string& expected_scope)>;
    explicit EvidenceVerifier(Policy policy);
    std::optional<VerifiedEvidence> verify(
        const EvidenceCandidate& candidate,
        const std::string& expected_subject,
        const std::string& expected_scope) const;

private:
    Policy policy_;
};

struct Reward {
    int xp = 0;
    std::string item_id;
    int item_quantity = 0;
};

struct ObjectiveDefinition {
    std::string id;
    Reward reward;
};

struct QuestDefinition {
    std::string id;
    std::vector<ObjectiveDefinition> objectives;
};

class QuestCatalog {
public:
    bool add(QuestDefinition quest);
    const QuestDefinition* find(const std::string& quest_id) const;
    std::size_t size() const noexcept { return quests_.size(); }
private:
    std::map<std::string, QuestDefinition> quests_;
};

struct ActivityEvent {
    std::string event_id;
    std::string player_id;
    std::string quest_id;
    std::string objective_id;
    std::string evidence_id;
    std::string evidence_sha256;
    std::string evidence_source_uri;
};

struct JournalRecord {
    ActivityEvent event;
    Reward reward;
};

enum class StoreStatus {
    ok,
    not_found,
    invalid_header,
    unsupported_record_version,
    truncated_record,
    checksum_mismatch,
    invalid_record,
    evidence_verifier_unavailable,
    evidence_verification_failed,
    record_too_large,
    io_error
};

struct JournalReadResult {
    StoreStatus status = StoreStatus::ok;
    std::vector<JournalRecord> records;
    std::size_t valid_bytes = 0;
};

class EventStore {
public:
    virtual ~EventStore() = default;
    virtual JournalReadResult read_all() const = 0;
    virtual StoreStatus append(const JournalRecord& record) = 0;
};

// Append-only local journal for Android/Linux. CRC32 detects accidental
// corruption; it is not a cryptographic signature, authenticity proof, or
// tamper-proof seal. A persistent sibling ".lock" file coordinates readers and
// writers across processes. Successful appends fsync the journal; first creation
// also fsyncs its parent directory. A failed/ambiguous append fails closed.
class FileEventStore final : public EventStore {
public:
    explicit FileEventStore(std::string path);
    JournalReadResult read_all() const override;
    StoreStatus append(const JournalRecord& record) override;
private:
    std::string path_;
};

enum class AppendStatus {
    accepted,
    replayed,
    objective_already_completed,
    invalid_event,
    evidence_mismatch,
    unknown_objective,
    event_id_conflict,
    storage_error
};

struct PlayerProjection {
    int xp = 0;
    std::map<std::string, int> inventory;
    std::set<std::string> completed_objectives;
    std::set<std::string> completed_quests;
};

// This receipt is created only by EventLedger and represents quest IDs with
// at least one accepted retained event.
class EventLedger;
class EvidenceLinkedActivity {
public:
    const std::set<std::string>& quest_ids() const noexcept { return quest_ids_; }

private:
    explicit EvidenceLinkedActivity(const std::set<std::string>& quest_ids)
        : quest_ids_(quest_ids) {}
    std::set<std::string> quest_ids_;
    friend class EventLedger;
};

// NPC capability is deliberately limited to bounded cognitive contributions.
// There is no approval, execution, XP, inventory, or canonical-state capability.
enum class NpcDisposition { collaborator, adversary };
enum class NpcCapability {
    propose,
    critique,
    research_lead,
    synthesize,
    summarize,
    observe_evidence
};

struct LocationDefinition {
    std::string id;
    std::string display_name;
    std::string institutional_function;
    std::string description;
};

struct NpcDefinition {
    std::string id;
    std::string display_name;
    std::string location_id;
    NpcDisposition disposition = NpcDisposition::collaborator;
    std::vector<NpcCapability> capabilities;
};

struct WorldProjection {
    // Advisory location context derived from accepted evidence-linked quest activity.
    std::set<std::string> evidence_linked_locations;
};

class InstitutionalWorldCatalog {
public:
    bool add_location(LocationDefinition location);
    bool add_npc(NpcDefinition npc);
    bool bind_quest(const QuestCatalog& quests, const std::string& quest_id,
                    const std::string& location_id);
    std::vector<const LocationDefinition*> locations() const;
    std::vector<std::string> quest_ids_at(const std::string& location_id) const;
    const LocationDefinition* find_location(const std::string& location_id) const;
    const NpcDefinition* find_npc(const std::string& npc_id) const;
    std::vector<const NpcDefinition*> npcs_at(const std::string& location_id) const;
    WorldProjection project(const EvidenceLinkedActivity& activity) const;

private:
    std::map<std::string, LocationDefinition> locations_;
    std::map<std::string, NpcDefinition> npcs_;
    std::map<std::string, std::string> quest_locations_;
};

// Recovered institutional functions expressed as world locations and bounded
// collaborator/adversary profiles. This catalog contains no canonical player state.
InstitutionalWorldCatalog make_ngl_institutional_world();

// A coherent, executable content pack: every institutional location is bound to
// a real catalog quest with concrete artifact/evidence objectives. It defines
// possible work; it does not mark any objective complete or grant any reward.
struct InstitutionalWorldPack {
    QuestCatalog quests;
    InstitutionalWorldCatalog world;
};
std::optional<InstitutionalWorldPack> make_ngl_institutional_world_pack();

class EventLedger {
public:
    explicit EventLedger(const QuestCatalog& catalog, EventStore* store = nullptr,
                         const EvidenceVerifier* evidence_verifier = nullptr);
    AppendStatus append(const ActivityEvent& event, const VerifiedEvidence& evidence);
    PlayerProjection project(const std::string& player_id) const;
    EvidenceLinkedActivity evidence_linked_activity(const std::string& player_id) const;
    std::size_t size() const noexcept { return events_.size(); }
    StoreStatus restore_status() const noexcept { return restore_status_; }

private:
    StoreStatus restore();
    const QuestCatalog& catalog_;
    EventStore* store_;
    const EvidenceVerifier* evidence_verifier_;
    StoreStatus restore_status_ = StoreStatus::ok;
    std::vector<JournalRecord> events_;
    std::map<std::string, ActivityEvent> by_event_id_;
    std::set<std::string> consumed_evidence_ids_;
};

// Append-only institutional history is deliberately separate from the progression
// ledger. These records preserve proposals, dissent, contradictions, rejected claims,
// experiment failures, and cancellations without creating XP, inventory, approval,
// authority, or canonical success.
enum class WorldHistoryKind : std::uint32_t {
    proposal = 1,
    dissent = 2,
    contradiction = 3,
    rejected_claim = 4,
    experiment_failure = 5,
    action_cancelled = 6
};

enum class WorldHistoryStatus {
    ok,
    not_found,
    invalid_header,
    truncated_record,
    checksum_mismatch,
    invalid_record,
    record_too_large,
    record_id_conflict,
    replayed,
    io_error
};

struct WorldHistoryRecord {
    std::string record_id;
    WorldHistoryKind kind = WorldHistoryKind::proposal;
    std::string actor_id;
    std::string subject;
    std::string summary;
    // A submitter-provided time claim, not a trusted timestamp.
    std::string reported_at;
    std::vector<std::string> related_event_ids;
    // References only: this store does not authenticate or verify these artifacts.
    std::vector<std::string> evidence_refs;
    // Reference only: presence does not establish authorization or approval.
    std::string authority_ref;
};

struct WorldHistoryReadResult {
    WorldHistoryStatus status = WorldHistoryStatus::ok;
    std::vector<WorldHistoryRecord> records;
};

class WorldHistoryStore {
public:
    virtual ~WorldHistoryStore() = default;
    virtual WorldHistoryReadResult read_all() const = 0;
    virtual WorldHistoryStatus append(const WorldHistoryRecord& record) = 0;
};

// Separate local append-only history file. CRC32 detects accidental corruption,
// not authenticity or tampering. Replayed IDs are idempotent; conflicting reuse
// fails. No interface connects these records to EventLedger progression.
class FileWorldHistoryStore final : public WorldHistoryStore {
public:
    explicit FileWorldHistoryStore(std::string path);
    WorldHistoryReadResult read_all() const override;
    WorldHistoryStatus append(const WorldHistoryRecord& record) override;
private:
    std::string path_;
};

} // namespace ngl::world
