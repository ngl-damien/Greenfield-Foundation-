#include "ngl/world_submission.hpp"

#include <algorithm>
#include <cctype>

namespace ngl::world {
namespace {

bool valid_bounded_text(const std::string& value, std::size_t maximum) {
    return !value.empty() && value.size() <= maximum &&
           value.find('\0') == std::string::npos;
}

bool has_non_whitespace(const std::string& value) {
    return std::any_of(value.begin(), value.end(), [](unsigned char c) {
        return std::isspace(c) == 0;
    });
}

} // namespace

ObjectiveReportSubmissionResult submit_objective_report(
    WorldChronicle& chronicle,
    const QuestCatalog& catalog,
    const std::string& quest_id,
    const std::string& objective_id,
    const std::string& event_id,
    const std::string& actor_label,
    const std::string& content,
    const std::string& declared_at) {
    ObjectiveReportSubmissionResult result;
    result.event_id = event_id;

    if (!valid_bounded_text(event_id, 128U) ||
        !valid_bounded_text(actor_label, 128U) ||
        !valid_bounded_text(content, 4096U) ||
        !has_non_whitespace(content) ||
        !valid_bounded_text(declared_at, 64U)) {
        result.status = ObjectiveReportSubmissionStatus::invalid_input;
        return result;
    }

    const auto* quest = catalog.find(quest_id);
    if (!quest) {
        result.status = ObjectiveReportSubmissionStatus::unknown_quest;
        return result;
    }
    const auto objective = std::find_if(
        quest->objectives.begin(), quest->objectives.end(),
        [&](const ObjectiveDefinition& candidate) {
            return candidate.id == objective_id;
        });
    if (objective == quest->objectives.end()) {
        result.status = ObjectiveReportSubmissionStatus::unknown_objective;
        return result;
    }

    if (chronicle.restore_status() != WorldHistoryStoreStatus::ok) {
        result.status = ObjectiveReportSubmissionStatus::history_unavailable;
        return result;
    }

    WorldHistoryEvent event;
    event.event_id = event_id;
    event.actor_id = actor_label;
    event.subject_id = objective_id;
    event.kind = WorldHistoryKind::proposal_submitted;
    event.summary = content;
    event.declared_at = declared_at;
    event.declared_provenance = WorldHistoryProvenance::unknown;

    switch (chronicle.append(event)) {
        case WorldChronicleAppendStatus::accepted:
            result.status = ObjectiveReportSubmissionStatus::accepted;
            break;
        case WorldChronicleAppendStatus::replayed:
            result.status = ObjectiveReportSubmissionStatus::replayed;
            break;
        case WorldChronicleAppendStatus::event_id_conflict:
            result.status = ObjectiveReportSubmissionStatus::event_id_conflict;
            break;
        case WorldChronicleAppendStatus::invalid_event:
            result.status = ObjectiveReportSubmissionStatus::invalid_input;
            break;
        case WorldChronicleAppendStatus::storage_error:
            result.status = ObjectiveReportSubmissionStatus::storage_error;
            break;
    }
    return result;
}

} // namespace ngl::world
