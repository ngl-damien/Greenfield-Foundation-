#pragma once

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

private:
    explicit VerifiedEvidence(const EvidenceCandidate& candidate);
    std::string evidence_id_;
    std::string subject_id_;
    std::string scope_id_;
    std::string artifact_sha256_;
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
};

enum class AppendStatus {
    accepted,
    replayed,
    objective_already_completed,
    invalid_event,
    evidence_mismatch,
    unknown_objective,
    event_id_conflict
};

struct PlayerProjection {
    int xp = 0;
    std::map<std::string, int> inventory;
    std::set<std::string> completed_objectives;
    std::set<std::string> completed_quests;
};

class EventLedger {
public:
    explicit EventLedger(const QuestCatalog& catalog);
    AppendStatus append(const ActivityEvent& event, const VerifiedEvidence& evidence);
    PlayerProjection project(const std::string& player_id) const;
    std::size_t size() const noexcept { return events_.size(); }

private:
    struct StoredEvent {
        ActivityEvent event;
        Reward reward;
    };
    const QuestCatalog& catalog_;
    std::vector<StoredEvent> events_;
    std::map<std::string, ActivityEvent> by_event_id_;
    std::set<std::string> consumed_evidence_ids_;
};

} // namespace ngl::world
