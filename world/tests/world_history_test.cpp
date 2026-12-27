#include "ngl/world.hpp"

#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace ngl::world;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    const std::string path = "ngl-world-history-test.wal";
    std::remove(path.c_str());
    std::remove((path + ".lock").c_str());

    const auto pack = make_ngl_institutional_world_pack();
    require(pack.has_value(), "institutional world pack is available");
    EventLedger progression(pack->quests);

    FileWorldHistoryStore history(path);
    require(history.read_all().status == WorldHistoryStatus::not_found,
            "a new chronicle is absent, not implicitly populated");

    const WorldHistoryRecord dissent{
        "history-dissent-1", WorldHistoryKind::dissent, "founder-session-1",
        "decision-packet-7", "Counterargument: the evidence does not support the proposed conclusion.",
        "founder-reported-time:2026-12-27T14:00:00-06:00",
        {"proposal-7"}, {"https://evidence.invalid/counterargument-7"},
        "decision-ref:pending-human-adjudication"
    };
    require(history.append(dissent) == WorldHistoryStatus::ok,
            "dissent is durably appended as non-progression history");
    require(history.append(dissent) == WorldHistoryStatus::replayed,
            "an identical record retry is idempotent");

    auto conflict = dissent;
    conflict.summary = "Changed after submission";
    require(history.append(conflict) == WorldHistoryStatus::record_id_conflict,
            "reusing a history ID with different content is rejected");

    const WorldHistoryRecord failure{
        "history-failure-1", WorldHistoryKind::experiment_failure, "researcher-1",
        "hypothesis-3", "Replication failed: measured output contradicted the predicted range.",
        "reported-time:untrusted",
        {"experiment-3", "hypothesis-3"},
        {"https://evidence.invalid/experiment-3-run-1"},
        ""
    };
    const WorldHistoryRecord rejected{
        "history-rejected-1", WorldHistoryKind::rejected_claim, "reviewer-2",
        "claim-9", "Claim rejected pending independent source verification.",
        "", {"claim-9"}, {}, "review-ref:unverified"
    };
    require(history.append(failure) == WorldHistoryStatus::ok,
            "failed experiment is retained");
    require(history.append(rejected) == WorldHistoryStatus::ok,
            "rejected claim is retained");
    const WorldHistoryRecord proposal{
        "history-proposal-1", WorldHistoryKind::proposal, "prometheus",
        "research-dossier-4", "Proposed a falsifiable follow-up experiment.",
        "", {}, {}, ""
    };
    const WorldHistoryRecord contradiction{
        "history-contradiction-1", WorldHistoryKind::contradiction, "bob",
        "claim-10", "The new measurement contradicts the prior summary.",
        "", {"claim-10", "experiment-4"}, {"https://evidence.invalid/measurement-4"}, ""
    };
    const WorldHistoryRecord cancelled{
        "history-cancelled-1", WorldHistoryKind::action_cancelled, "carrier",
        "handoff-5", "Transfer was cancelled before execution.",
        "", {"offer-5"}, {}, "authorization-ref:not-issued"
    };
    require(history.append(proposal) == WorldHistoryStatus::ok,
            "proposal is retained without implying approval");
    require(history.append(contradiction) == WorldHistoryStatus::ok,
            "contradiction is retained");
    require(history.append(cancelled) == WorldHistoryStatus::ok,
            "cancelled action is retained");

    require(history.append({}) == WorldHistoryStatus::invalid_record,
            "empty or malformed history records are rejected");

    const auto records = history.read_all();
    require(records.status == WorldHistoryStatus::ok && records.records.size() == 6,
            "chronicle returns all retained records in append order");
    require(records.records[0].kind == WorldHistoryKind::dissent &&
                records.records[0].evidence_refs.size() == 1 &&
                records.records[0].authority_ref == "decision-ref:pending-human-adjudication",
            "evidence and authority references survive without being adjudicated");
    require(records.records[1].kind == WorldHistoryKind::experiment_failure,
            "negative experimental outcome remains in history");
    require(records.records[2].kind == WorldHistoryKind::rejected_claim,
            "rejected claims remain in history");
    require(records.records[3].kind == WorldHistoryKind::proposal &&
                records.records[4].kind == WorldHistoryKind::contradiction &&
                records.records[5].kind == WorldHistoryKind::action_cancelled,
            "proposals, contradictions, and cancellations remain distinct world events");

    // The Chronicle has no progression API. Recording any history leaves the
    // independent deterministic progression projection unchanged.
    const auto player = progression.project("founder-session-1");
    require(player.xp == 0 && player.inventory.empty() &&
                player.completed_objectives.empty() && player.completed_quests.empty(),
            "history records cannot award XP, items, or quest completion");

    {
        FileWorldHistoryStore reopened(path);
        const auto recovered = reopened.read_all();
        require(recovered.status == WorldHistoryStatus::ok && recovered.records.size() == 6,
                "history survives store destruction and reopening");
        require(reopened.append(dissent) == WorldHistoryStatus::replayed,
                "idempotency survives reopening");
    }

    // A damaged checksum makes the complete history unavailable; no valid
    // prefix is returned as if it were the full canonical history.
    {
        std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
        require(static_cast<bool>(file), "history file opens for corruption fixture");
        file.seekg(-1, std::ios::end);
        char byte = 0;
        file.read(&byte, 1);
        file.seekp(-1, std::ios::end);
        byte = static_cast<char>(byte ^ 0x01);
        file.write(&byte, 1);
        file.flush();
        require(static_cast<bool>(file), "checksum corruption fixture is written");
    }
    {
        FileWorldHistoryStore corrupted(path);
        const auto result = corrupted.read_all();
        require(result.status == WorldHistoryStatus::checksum_mismatch &&
                    result.records.empty(),
                "corrupted history fails closed without exposing a partial prefix");
        require(corrupted.append({
                    "history-after-corruption", WorldHistoryKind::proposal, "actor",
                    "subject", "must not append after corrupt history", "", {}, {}, ""
                }) == WorldHistoryStatus::checksum_mismatch,
                "corrupt history cannot be extended");
    }

    std::remove(path.c_str());
    std::remove((path + ".lock").c_str());
    return 0;
}
