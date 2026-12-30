#include "ngl/world.hpp"

#include <algorithm>
#include <utility>

namespace ngl::world {

namespace {
bool non_empty(const std::string& value) { return !value.empty(); }
std::string objective_key(const std::string& quest_id, const std::string& objective_id) {
    return quest_id + "/" + objective_id;
}
bool same_event(const ActivityEvent& a, const ActivityEvent& b) {
    return a.event_id == b.event_id && a.player_id == b.player_id &&
           a.quest_id == b.quest_id && a.objective_id == b.objective_id &&
           a.evidence_id == b.evidence_id && a.evidence_sha256 == b.evidence_sha256 &&
           a.evidence_source_uri == b.evidence_source_uri;
}
bool same_reward(const Reward& a, const Reward& b) {
    return a.xp == b.xp && a.item_id == b.item_id && a.item_quantity == b.item_quantity;
}
} // namespace

VerifiedEvidence::VerifiedEvidence(const EvidenceCandidate& candidate)
    : evidence_id_(candidate.evidence_id), subject_id_(candidate.subject_id),
      scope_id_(candidate.scope_id), artifact_sha256_(candidate.artifact_sha256),
      source_uri_(candidate.source_uri) {}

EvidenceVerifier::EvidenceVerifier(Policy policy) : policy_(std::move(policy)) {}

std::optional<VerifiedEvidence> EvidenceVerifier::verify(
    const EvidenceCandidate& candidate,
    const std::string& expected_subject,
    const std::string& expected_scope) const {
    if (!non_empty(candidate.evidence_id) || !non_empty(candidate.subject_id) ||
        !non_empty(candidate.scope_id) || !non_empty(candidate.artifact_sha256) ||
        !non_empty(candidate.source_uri) || candidate.subject_id != expected_subject ||
        candidate.scope_id != expected_scope || !policy_ || !policy_(candidate, expected_scope)) {
        return std::nullopt;
    }
    return VerifiedEvidence(candidate);
}

bool QuestCatalog::add(QuestDefinition quest) {
    if (!non_empty(quest.id) || quest.objectives.empty() || quests_.count(quest.id)) return false;
    std::set<std::string> objective_ids;
    for (const auto& objective : quest.objectives) {
        if (!non_empty(objective.id) || !objective_ids.insert(objective.id).second ||
            objective.reward.xp < 0 || objective.reward.item_quantity < 0 ||
            (objective.reward.item_quantity > 0 && !non_empty(objective.reward.item_id))) {
            return false;
        }
    }
    quests_.emplace(quest.id, std::move(quest));
    return true;
}

const QuestDefinition* QuestCatalog::find(const std::string& quest_id) const {
    const auto it = quests_.find(quest_id);
    return it == quests_.end() ? nullptr : &it->second;
}

EventLedger::EventLedger(const QuestCatalog& catalog, EventStore* store,
                         const EvidenceVerifier* evidence_verifier)
    : catalog_(catalog), store_(store), evidence_verifier_(evidence_verifier) {
    restore_status_ = restore();
}

StoreStatus EventLedger::restore() {
    events_.clear();
    by_event_id_.clear();
    consumed_evidence_ids_.clear();
    if (!store_) return StoreStatus::ok;

    const auto loaded = store_->read_all();
    if (loaded.status == StoreStatus::not_found) return StoreStatus::ok;
    if (loaded.status != StoreStatus::ok) return loaded.status;

    // A persisted event is not trusted merely because its frame checksum is valid.
    // Re-run the host-supplied evidence policy before rebuilding any projection.
    if (!loaded.records.empty() && !evidence_verifier_) {
        return StoreStatus::evidence_verifier_unavailable;
    }

    // Validate the entire journal into temporary indexes before exposing any
    // projection. A corrupt tail must not yield a partial canonical state.
    std::vector<JournalRecord> restored;
    std::map<std::string, ActivityEvent> event_ids;
    std::set<std::string> evidence_ids;
    std::set<std::string> completed_objectives;

    for (const auto& record : loaded.records) {
        const auto& event = record.event;
        if (!non_empty(event.event_id) || !non_empty(event.player_id) ||
            !non_empty(event.quest_id) || !non_empty(event.objective_id) ||
            !non_empty(event.evidence_id) || !non_empty(event.evidence_sha256)) {
            return StoreStatus::invalid_record;
        }
        const auto* quest = catalog_.find(event.quest_id);
        if (!quest) return StoreStatus::invalid_record;
        const auto objective = std::find_if(quest->objectives.begin(), quest->objectives.end(),
            [&](const ObjectiveDefinition& item) { return item.id == event.objective_id; });
        if (objective == quest->objectives.end() || !same_reward(objective->reward, record.reward)) {
            return StoreStatus::invalid_record;
        }
        const auto expected_scope = objective_key(event.quest_id, event.objective_id);
        const EvidenceCandidate candidate{event.evidence_id, event.player_id, expected_scope,
                                           event.evidence_sha256, event.evidence_source_uri};
        if (!evidence_verifier_->verify(candidate, event.player_id, expected_scope)) {
            return StoreStatus::evidence_verification_failed;
        }
        const auto objective_id = event.player_id + ":" +
            objective_key(event.quest_id, event.objective_id);
        if (event_ids.count(event.event_id) || evidence_ids.count(event.evidence_id) ||
            completed_objectives.count(objective_id)) {
            return StoreStatus::invalid_record;
        }
        event_ids.emplace(event.event_id, event);
        evidence_ids.insert(event.evidence_id);
        completed_objectives.insert(objective_id);
        restored.push_back(record);
    }

    events_ = std::move(restored);
    by_event_id_ = std::move(event_ids);
    consumed_evidence_ids_ = std::move(evidence_ids);
    return StoreStatus::ok;
}

AppendStatus EventLedger::append(const ActivityEvent& event, const VerifiedEvidence& evidence) {
    if (restore_status_ != StoreStatus::ok) return AppendStatus::storage_error;
    if (!non_empty(event.event_id) || !non_empty(event.player_id) ||
        !non_empty(event.quest_id) || !non_empty(event.objective_id)) {
        return AppendStatus::invalid_event;
    }
    const auto existing = by_event_id_.find(event.event_id);
    if (existing != by_event_id_.end()) {
        return same_event(existing->second, event) ? AppendStatus::replayed
                                                   : AppendStatus::event_id_conflict;
    }
    if (event.evidence_id != evidence.evidence_id() ||
        event.evidence_sha256 != evidence.artifact_sha256() ||
        event.evidence_source_uri != evidence.source_uri() ||
        event.player_id != evidence.subject_id() ||
        objective_key(event.quest_id, event.objective_id) != evidence.scope_id()) {
        return AppendStatus::evidence_mismatch;
    }
    const auto* quest = catalog_.find(event.quest_id);
    if (!quest) return AppendStatus::unknown_objective;
    const auto objective = std::find_if(quest->objectives.begin(), quest->objectives.end(),
        [&](const ObjectiveDefinition& item) { return item.id == event.objective_id; });
    if (objective == quest->objectives.end()) return AppendStatus::unknown_objective;

    const auto key = event.player_id + ":" + objective_key(event.quest_id, event.objective_id);
    for (const auto& stored : events_) {
        const auto prior_key = stored.event.player_id + ":" +
            objective_key(stored.event.quest_id, stored.event.objective_id);
        if (prior_key == key) return AppendStatus::objective_already_completed;
    }
    if (consumed_evidence_ids_.count(event.evidence_id)) return AppendStatus::evidence_mismatch;

    const JournalRecord record{event, objective->reward};
    if (store_) {
        const auto stored = store_->append(record);
        if (stored != StoreStatus::ok) {
            restore_status_ = stored;
            return AppendStatus::storage_error;
        }
    }
    events_.push_back(record);
    by_event_id_.emplace(event.event_id, event);
    consumed_evidence_ids_.insert(event.evidence_id);
    return AppendStatus::accepted;
}

EvidenceLinkedActivity EventLedger::evidence_linked_activity(const std::string& player_id) const {
    std::set<std::string> demonstrated;
    for (const auto& stored : events_) {
        if (stored.event.player_id == player_id) demonstrated.insert(stored.event.quest_id);
    }
    return EvidenceLinkedActivity(demonstrated);
}

PlayerProjection EventLedger::project(const std::string& player_id) const {
    PlayerProjection result;
    std::map<std::string, std::set<std::string>> completed_by_quest;
    for (const auto& stored : events_) {
        const auto& event = stored.event;
        if (event.player_id != player_id) continue;
        result.xp += stored.reward.xp;
        if (stored.reward.item_quantity > 0) {
            result.inventory[stored.reward.item_id] += stored.reward.item_quantity;
        }
        result.completed_objectives.insert(objective_key(event.quest_id, event.objective_id));
        completed_by_quest[event.quest_id].insert(event.objective_id);
    }
    for (const auto& entry : completed_by_quest) {
        const auto* quest = catalog_.find(entry.first);
        if (quest && entry.second.size() == quest->objectives.size()) {
            result.completed_quests.insert(entry.first);
        }
    }
    return result;
}

} // namespace ngl::world
