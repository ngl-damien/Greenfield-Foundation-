#include "ngl/world.hpp"
#include "ngl/world_history.hpp"

#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <unistd.h>

using namespace ngl::world;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static WorldHistoryEvent make_event(const std::string& id, WorldHistoryKind kind,
                                    const std::string& summary) {
    return {id, "founder-session-1", "moonshot-001", kind, summary,
            {"proposal-001"}, {"https://evidence.invalid/receipt-001"}};
}

int main() {
    const std::string path = "ngl-world-chronicle-" + std::to_string(::getpid()) + ".wal";
    std::remove(path.c_str());
    std::remove((path + ".lock").c_str());

    QuestCatalog empty_catalog;
    EventLedger progression(empty_catalog);
    const auto before = progression.project("founder-session-1");

    const std::vector<WorldHistoryEvent> events = {
        make_event("history-001", WorldHistoryKind::proposal_submitted,
                   "A moonshot proposal was submitted."),
        make_event("history-002", WorldHistoryKind::dissent_submitted,
                   "A collaborator submitted a dissenting view."),
        make_event("history-003", WorldHistoryKind::contradiction_reported,
                   "Two retained claims appear incompatible."),
        make_event("history-004", WorldHistoryKind::claim_rejection_reported,
                   "A participant reports that a claim was rejected."),
        make_event("history-005", WorldHistoryKind::experiment_failure_reported,
                   "An experiment was reported as failed."),
        make_event("history-006", WorldHistoryKind::action_cancellation_reported,
                   "An attempted action was reported as cancelled."),
        make_event("history-007", WorldHistoryKind::correction_submitted,
                   "A correction was submitted against an earlier record.")
    };

    {
        FileWorldHistoryStore store(path);
        WorldChronicle chronicle(&store);
        require(chronicle.restore_status() == WorldHistoryStoreStatus::ok,
                "a new chronicle starts as an empty valid history");
        require(chronicle.records().empty(),
                "opening a chronicle does not invent history");

        for (const auto& event : events) {
            require(chronicle.append(event) == WorldChronicleAppendStatus::accepted,
                    "each bounded institutional report is retained");
        }
        require(chronicle.records().size() == events.size(),
                "all submitted reports remain in append order");
        for (std::size_t i = 0; i < events.size(); ++i) {
            require(chronicle.records()[i].event_id == events[i].event_id,
                    "chronicle preserves event order and identity");
            require(chronicle.records()[i].kind == events[i].kind,
                    "chronicle preserves the reported event kind");
        }

        require(chronicle.append(events.front()) == WorldChronicleAppendStatus::replayed,
                "an exact retry is idempotent");
        auto altered = events.front();
        altered.summary += " altered";
        require(chronicle.append(altered) == WorldChronicleAppendStatus::event_id_conflict,
                "reusing an event ID with changed content is a conflict");

        auto invalid = events.front();
        invalid.summary.clear();
        require(chronicle.append(invalid) == WorldChronicleAppendStatus::invalid_event,
                "empty report content is rejected");
        invalid = events.front();
        invalid.related_event_ids.assign(33U, "related");
        require(chronicle.append(invalid) == WorldChronicleAppendStatus::invalid_event,
                "unbounded related-event lists are rejected");
        invalid = events.front();
        invalid.evidence_refs.push_back(invalid.evidence_refs.front());
        require(chronicle.append(invalid) == WorldChronicleAppendStatus::invalid_event,
                "duplicate evidence references are rejected");
    }

    // A second independent store/chronicle instance must observe the retained
    // history and safely replay an event already committed by the first.
    {
        FileWorldHistoryStore independent_store(path);
        WorldChronicle independent(&independent_store);
        require(independent.restore_status() == WorldHistoryStoreStatus::ok &&
                    independent.records().size() == events.size(),
                "a new chronicle instance reconstructs all retained history");
        require(independent.append(events.front()) == WorldChronicleAppendStatus::replayed,
                "cross-instance duplicate delivery is idempotent");
        require(independent.records().size() == events.size(),
                "cross-instance retry does not duplicate the logical event");
        auto altered = events.front();
        altered.actor_id = "different-actor";
        require(independent.append(altered) == WorldChronicleAppendStatus::event_id_conflict,
                "cross-instance event-ID reuse with changed attribution is rejected");
    }

    const auto after = progression.project("founder-session-1");
    require(before.xp == after.xp && before.inventory == after.inventory &&
                before.completed_objectives == after.completed_objectives &&
                before.completed_quests == after.completed_quests,
            "world-history records cannot grant XP, inventory, or quest progress");

    // Reopen after the independent writer and verify durable append order.
    {
        FileWorldHistoryStore reopened_store(path);
        WorldChronicle reopened(&reopened_store);
        require(reopened.restore_status() == WorldHistoryStoreStatus::ok &&
                    reopened.records().size() == events.size(),
                "history survives store and chronicle reconstruction");
        require(reopened.records().back().event_id == "history-007",
                "the latest correction remains visible rather than replacing history");
    }

    // A torn tail is preserved as a failure and exposes no partial chronicle.
    {
        std::ofstream damaged(path, std::ios::binary | std::ios::app);
        damaged.put('\x01');
        damaged.flush();
        require(static_cast<bool>(damaged), "test corruption marker is appended");
    }
    {
        FileWorldHistoryStore damaged_store(path);
        const auto read = damaged_store.read_all();
        require(read.status == WorldHistoryStoreStatus::truncated_record,
                "a torn chronicle tail is detected");
        WorldChronicle damaged(&damaged_store);
        require(damaged.restore_status() == WorldHistoryStoreStatus::truncated_record,
                "a damaged chronicle fails closed on restore");
        require(damaged.records().empty(),
                "a damaged chronicle exposes no partial canonical history");
        require(damaged.append(events.front()) == WorldChronicleAppendStatus::storage_error,
                "writes remain blocked while history integrity is unresolved");
    }

    std::remove(path.c_str());
    std::remove((path + ".lock").c_str());
    return 0;
}
