#include "ngl/world.hpp"
#include "ngl/world_history.hpp"

#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <sys/wait.h>
#include <unistd.h>

using namespace ngl::world;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static WorldHistoryEvent make_event(const std::string& id, WorldHistoryKind kind,
                                    const std::string& summary,
                                    WorldHistoryProvenance provenance =
                                        WorldHistoryProvenance::claimed_observation) {
    return {id, "founder-session-1", "moonshot-001", kind, summary,
            {"proposal-001"}, {"https://evidence.invalid/receipt-001"},
            "2026-12-27T19:20:00Z", provenance};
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
                   "A moonshot proposal was submitted.", WorldHistoryProvenance::founder_provided),
        make_event("history-002", WorldHistoryKind::dissent_submitted,
                   "A collaborator submitted a dissenting view.", WorldHistoryProvenance::assistant_generated),
        make_event("history-003", WorldHistoryKind::contradiction_reported,
                   "Two retained claims appear incompatible.", WorldHistoryProvenance::derived),
        make_event("history-004", WorldHistoryKind::claim_rejection_reported,
                   "A participant reports that a claim was rejected."),
        make_event("history-005", WorldHistoryKind::experiment_failure_reported,
                   "An experiment was reported as failed."),
        make_event("history-006", WorldHistoryKind::action_cancellation_reported,
                   "An attempted action was reported as cancelled.", WorldHistoryProvenance::unknown),
        make_event("history-007", WorldHistoryKind::correction_submitted,
                   "A correction was submitted against an earlier record.", WorldHistoryProvenance::founder_provided)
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
            require(chronicle.records()[i].declared_at == events[i].declared_at &&
                        chronicle.records()[i].declared_provenance == events[i].declared_provenance,
                    "chronicle preserves declared time and provenance without adjudicating them");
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
        invalid.declared_at.clear();
        require(chronicle.append(invalid) == WorldChronicleAppendStatus::invalid_event,
                "missing declared time is rejected");
        invalid = events.front();
        invalid.declared_provenance = static_cast<WorldHistoryProvenance>(99);
        require(chronicle.append(invalid) == WorldChronicleAppendStatus::invalid_event,
                "unknown provenance enum values are rejected");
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
        altered = events.front();
        altered.declared_provenance = WorldHistoryProvenance::assistant_generated;
        require(independent.append(altered) == WorldChronicleAppendStatus::event_id_conflict,
                "cross-instance event-ID reuse with changed provenance is rejected");
    }

#if defined(__unix__) || defined(__APPLE__) || defined(__ANDROID__)
    // Multiple processes may create the chronicle together. The sidecar lock
    // must serialize first-open and preserve every unique report.
    {
        const std::string concurrent_path = path + ".concurrent";
        std::remove(concurrent_path.c_str());
        std::remove((concurrent_path + ".lock").c_str());
        constexpr int process_count = 8;
        int gate[2];
        require(::pipe(gate) == 0, "concurrent chronicle start gate is created");
        std::vector<pid_t> children;
        for (int i = 0; i < process_count; ++i) {
            const pid_t child = ::fork();
            require(child >= 0, "concurrent chronicle worker is forked");
            if (child == 0) {
                ::close(gate[1]);
                char signal = 0;
                if (::read(gate[0], &signal, 1) != 1) ::_exit(10);
                ::close(gate[0]);
                FileWorldHistoryStore child_store(concurrent_path);
                WorldChronicle child_chronicle(&child_store);
                const auto event = make_event("parallel-" + std::to_string(i),
                    WorldHistoryKind::dissent_submitted, "Concurrent dissent record.");
                ::_exit(child_chronicle.append(event) == WorldChronicleAppendStatus::accepted
                    ? 0 : 11);
            }
            children.push_back(child);
        }
        ::close(gate[0]);
        const std::string signals(static_cast<std::size_t>(process_count), 'G');
        require(::write(gate[1], signals.data(), signals.size()) ==
                    static_cast<ssize_t>(signals.size()),
                "concurrent chronicle workers are released together");
        ::close(gate[1]);
        for (const auto child : children) {
            int status = 0;
            require(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
                        WEXITSTATUS(status) == 0,
                    "concurrent unique chronicle append succeeds");
        }
        FileWorldHistoryStore concurrent_store(concurrent_path);
        const auto concurrent_read = concurrent_store.read_all();
        require(concurrent_read.status == WorldHistoryStoreStatus::ok &&
                    concurrent_read.records.size() == process_count,
                "all concurrent first-open reports survive as complete records");
        std::remove(concurrent_path.c_str());
        std::remove((concurrent_path + ".lock").c_str());
    }

    // Racing delivery of one stable event ID must create exactly one logical
    // record; all later processes receive an idempotent replay result.
    {
        const std::string duplicate_path = path + ".duplicate";
        std::remove(duplicate_path.c_str());
        std::remove((duplicate_path + ".lock").c_str());
        constexpr int process_count = 8;
        const auto shared_event = make_event("one-racing-event",
            WorldHistoryKind::proposal_submitted, "One proposal delivered repeatedly.");
        int gate[2];
        require(::pipe(gate) == 0, "duplicate chronicle start gate is created");
        std::vector<pid_t> children;
        for (int i = 0; i < process_count; ++i) {
            const pid_t child = ::fork();
            require(child >= 0, "duplicate chronicle worker is forked");
            if (child == 0) {
                ::close(gate[1]);
                char signal = 0;
                if (::read(gate[0], &signal, 1) != 1) ::_exit(20);
                ::close(gate[0]);
                FileWorldHistoryStore child_store(duplicate_path);
                WorldChronicle child_chronicle(&child_store);
                const auto result = child_chronicle.append(shared_event);
                ::_exit(result == WorldChronicleAppendStatus::accepted ? 0 :
                        (result == WorldChronicleAppendStatus::replayed ? 2 : 21));
            }
            children.push_back(child);
        }
        ::close(gate[0]);
        const std::string signals(static_cast<std::size_t>(process_count), 'R');
        require(::write(gate[1], signals.data(), signals.size()) ==
                    static_cast<ssize_t>(signals.size()),
                "duplicate chronicle workers are released together");
        ::close(gate[1]);
        int accepted = 0;
        int replayed = 0;
        for (const auto child : children) {
            int status = 0;
            require(::waitpid(child, &status, 0) == child && WIFEXITED(status),
                    "duplicate chronicle worker exits");
            if (WEXITSTATUS(status) == 0) ++accepted;
            else if (WEXITSTATUS(status) == 2) ++replayed;
            else require(false, "duplicate chronicle worker reports no storage error");
        }
        FileWorldHistoryStore duplicate_store(duplicate_path);
        const auto duplicate_read = duplicate_store.read_all();
        require(accepted == 1 && replayed == process_count - 1,
                "racing duplicate delivery is accepted once and replayed thereafter");
        require(duplicate_read.status == WorldHistoryStoreStatus::ok &&
                    duplicate_read.records.size() == 1,
                "racing duplicate delivery leaves exactly one retained record");
        std::remove(duplicate_path.c_str());
        std::remove((duplicate_path + ".lock").c_str());
    }
#endif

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
        require(read.records.empty(),
                "a failed store scan does not expose a valid prefix as complete history");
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
