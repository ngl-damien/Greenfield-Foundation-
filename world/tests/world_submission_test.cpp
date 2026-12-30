#include "ngl/world_submission.hpp"

#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>

#include <unistd.h>

using namespace ngl::world;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    const std::string path =
        "ngl-objective-submission-" + std::to_string(::getpid()) + ".chronicle";
    const std::string corrupt_path = path + ".corrupt";
    std::remove(path.c_str());
    std::remove((path + ".lock").c_str());
    std::remove(corrupt_path.c_str());
    std::remove((corrupt_path + ".lock").c_str());

    QuestCatalog catalog;
    QuestDefinition quest{
        "research-observatory",
        {{"falsifiable-hypothesis",
          {25, "research-note", 1},
          "Write a falsifiable hypothesis",
          "State a prediction, measure, scope, and disconfirming observation."}}
    };
    require(catalog.add(quest), "the test quest is valid");

    EventLedger progression(catalog);
    const auto before = progression.project("local-device-session");

    {
        FileWorldHistoryStore store(path);
        WorldChronicle chronicle(&store);
        require(chronicle.restore_status() == WorldHistoryStoreStatus::ok,
                "a new Chronicle is available");

        const auto accepted = submit_objective_report(
            chronicle, catalog, "research-observatory", "falsifiable-hypothesis",
            "local-report-001", "local-device-session",
            "Prediction: the measured value will exceed the baseline under condition A. "
            "Disconfirm if repeated trials remain at or below baseline.",
            "2026-12-28T03:00:00Z");
        require(accepted.status == ObjectiveReportSubmissionStatus::accepted,
                "a bounded objective report is retained");
        require(chronicle.records().size() == 1U,
                "one report creates one Chronicle record");

        const auto& record = chronicle.records().front();
        require(record.kind == WorldHistoryKind::proposal_submitted,
                "a work report is recorded as a proposal submission");
        require(record.subject_id == "falsifiable-hypothesis",
                "the report is bound to the catalog objective");
        require(record.actor_id == "local-device-session",
                "the actor is retained only as a supplied attribution label");
        require(record.declared_provenance == WorldHistoryProvenance::unknown,
                "the report is not promoted to authenticated provenance");
        require(record.evidence_refs.empty(),
                "no evidence reference is fabricated by the submission flow");
        require(record.declared_at == "2026-12-28T03:00:00Z",
                "the device time is retained only as a submitter claim");

        const auto replay = submit_objective_report(
            chronicle, catalog, "research-observatory", "falsifiable-hypothesis",
            "local-report-001", "local-device-session",
            "Prediction: the measured value will exceed the baseline under condition A. "
            "Disconfirm if repeated trials remain at or below baseline.",
            "2026-12-28T03:00:00Z");
        require(replay.status == ObjectiveReportSubmissionStatus::replayed,
                "an exact retry is idempotent");
        require(chronicle.records().size() == 1U,
                "an exact retry does not duplicate the report");

        const auto conflict = submit_objective_report(
            chronicle, catalog, "research-observatory", "falsifiable-hypothesis",
            "local-report-001", "local-device-session",
            "Changed report content.", "2026-12-28T03:00:00Z");
        require(conflict.status == ObjectiveReportSubmissionStatus::event_id_conflict,
                "reusing a report ID with changed content is rejected");

        const auto unknown_quest = submit_objective_report(
            chronicle, catalog, "not-a-quest", "falsifiable-hypothesis",
            "local-report-002", "local-device-session", "A report.",
            "2026-12-28T03:00:00Z");
        require(unknown_quest.status == ObjectiveReportSubmissionStatus::unknown_quest,
                "an unknown quest cannot receive a report");

        const auto unknown_objective = submit_objective_report(
            chronicle, catalog, "research-observatory", "not-an-objective",
            "local-report-003", "local-device-session", "A report.",
            "2026-12-28T03:00:00Z");
        require(unknown_objective.status == ObjectiveReportSubmissionStatus::unknown_objective,
                "an objective outside the selected quest is rejected");

        const auto blank = submit_objective_report(
            chronicle, catalog, "research-observatory", "falsifiable-hypothesis",
            "local-report-004", "local-device-session", "   \n\t  ",
            "2026-12-28T03:00:00Z");
        require(blank.status == ObjectiveReportSubmissionStatus::invalid_input,
                "whitespace-only work is rejected");

        const auto oversized = submit_objective_report(
            chronicle, catalog, "research-observatory", "falsifiable-hypothesis",
            "local-report-005", "local-device-session", std::string(4097U, 'x'),
            "2026-12-28T03:00:00Z");
        require(oversized.status == ObjectiveReportSubmissionStatus::invalid_input,
                "oversized work reports are rejected");

        const auto missing_actor = submit_objective_report(
            chronicle, catalog, "research-observatory", "falsifiable-hypothesis",
            "local-report-006", "", "A report.", "2026-12-28T03:00:00Z");
        require(missing_actor.status == ObjectiveReportSubmissionStatus::invalid_input,
                "missing attribution labels are rejected");
    }

    const auto after = progression.project("local-device-session");
    require(before.xp == after.xp &&
                before.inventory == after.inventory &&
                before.completed_objectives == after.completed_objectives &&
                before.completed_quests == after.completed_quests,
            "Chronicle submissions cannot grant XP, inventory, or quest progress");

    {
        FileWorldHistoryStore reopened_store(path);
        WorldChronicle reopened(&reopened_store);
        require(reopened.restore_status() == WorldHistoryStoreStatus::ok &&
                    reopened.records().size() == 1U,
                "the submitted report survives store reconstruction");
        require(reopened.records().front().summary.find("Disconfirm") != std::string::npos,
                "the submitted artifact text survives restart");
    }

    {
        std::ofstream corrupt(corrupt_path, std::ios::binary);
        corrupt << "not-a-chronicle";
    }
    {
        FileWorldHistoryStore corrupt_store(corrupt_path);
        WorldChronicle unavailable(&corrupt_store);
        const auto result = submit_objective_report(
            unavailable, catalog, "research-observatory", "falsifiable-hypothesis",
            "local-report-007", "local-device-session", "A report.",
            "2026-12-28T03:00:00Z");
        require(result.status == ObjectiveReportSubmissionStatus::history_unavailable,
                "a corrupt Chronicle fails closed and receives no new report");
        require(unavailable.records().empty(),
                "a corrupt Chronicle exposes no partial history");
    }

    std::remove(path.c_str());
    std::remove((path + ".lock").c_str());
    std::remove(corrupt_path.c_str());
    std::remove((corrupt_path + ".lock").c_str());
    return 0;
}
