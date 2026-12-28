#pragma once

#include "ngl/world.hpp"
#include "ngl/world_history.hpp"

#include <string>

namespace ngl::world {

enum class ObjectiveReportSubmissionStatus {
    accepted,
    replayed,
    event_id_conflict,
    unknown_quest,
    unknown_objective,
    invalid_input,
    history_unavailable,
    storage_error
};

struct ObjectiveReportSubmissionResult {
    ObjectiveReportSubmissionStatus status = ObjectiveReportSubmissionStatus::invalid_input;
    std::string event_id;
};

// Retains a player's own work report as an unauthenticated, non-progression
// Chronicle submission. This deliberately does not invoke EvidenceVerifier,
// EventLedger, reward projection, Founder approval, or authority transitions.
// actor_label and declared_at are claims, not authenticated identity/time.
ObjectiveReportSubmissionResult submit_objective_report(
    WorldChronicle& chronicle,
    const QuestCatalog& catalog,
    const std::string& quest_id,
    const std::string& objective_id,
    const std::string& event_id,
    const std::string& actor_label,
    const std::string& content,
    const std::string& declared_at);

} // namespace ngl::world
