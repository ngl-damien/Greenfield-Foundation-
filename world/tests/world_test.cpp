#include "ngl/world.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace ngl::world;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static QuestCatalog make_catalog() {
    QuestCatalog catalog;
    require(catalog.add({"evidence-archive", {
        {"index-artifact", {25, "archive-token", 1}},
        {"cross-check-source", {40, "verified-seal", 1}}
    }}), "catalog definition rejected");
    return catalog;
}

static EvidenceCandidate candidate(const std::string& id, const std::string& scope) {
    return {id, "player-1", scope, "sha256:artifact-" + id, "https://evidence.invalid/" + id};
}

int main() {
    const auto catalog = make_catalog();
    EvidenceVerifier verifier([](const EvidenceCandidate& item, const std::string& expected_scope) {
        return item.source_uri.rfind("https://evidence.invalid/", 0) == 0 &&
               item.scope_id == expected_scope && item.artifact_sha256.rfind("sha256:", 0) == 0;
    });
    EventLedger ledger(catalog);

    // An unverified claim cannot produce a VerifiedEvidence capability or XP.
    EvidenceVerifier reject_all([](const EvidenceCandidate&, const std::string&) { return false; });
    require(!reject_all.verify(candidate("no-proof", "evidence-archive/index-artifact"),
                               "player-1", "evidence-archive/index-artifact"), "reject unverified evidence");
    require(ledger.project("player-1").xp == 0, "unverified evidence awards no XP");

    const auto proof1 = verifier.verify(candidate("artifact-1", "evidence-archive/index-artifact"),
                                        "player-1", "evidence-archive/index-artifact");
    require(proof1.has_value(), "first evidence receipt is valid");
    const ActivityEvent first{"event-1", "player-1", "evidence-archive", "index-artifact",
                              proof1->evidence_id(), proof1->artifact_sha256()};
    require(ledger.append(first, *proof1) == AppendStatus::accepted, "first event accepted");
    require(ledger.append(first, *proof1) == AppendStatus::replayed, "same event replay is idempotent");
    require(ledger.size() == 1, "replay does not duplicate ledger entry");
    auto projection = ledger.project("player-1");
    require(projection.xp == 25, "catalog reward determines XP");
    require(projection.inventory.at("archive-token") == 1, "catalog reward determines inventory");
    require(projection.completed_quests.empty(), "quest remains incomplete until all objectives");

    // Reusing an event ID with different content is a conflict, not an update.
    auto conflict = first;
    conflict.objective_id = "cross-check-source";
    require(ledger.append(conflict, *proof1) == AppendStatus::event_id_conflict,
            "event ID reuse with changed content is rejected");

    // Evidence for a different objective cannot authorize this event.
    auto mismatch = first;
    mismatch.event_id = "event-mismatch";
    mismatch.objective_id = "cross-check-source";
    require(ledger.append(mismatch, *proof1) == AppendStatus::evidence_mismatch,
            "evidence scope mismatch is rejected");

    // A second event cannot award the same objective twice.
    const auto proof1b = verifier.verify(candidate("artifact-1b", "evidence-archive/index-artifact"),
                                         "player-1", "evidence-archive/index-artifact");
    require(proof1b.has_value(), "second receipt for same objective is valid");
    auto duplicate_objective = first;
    duplicate_objective.event_id = "event-duplicate-objective";
    duplicate_objective.evidence_id = proof1b->evidence_id();
    duplicate_objective.evidence_sha256 = proof1b->artifact_sha256();
    require(ledger.append(duplicate_objective, *proof1b) == AppendStatus::objective_already_completed,
            "completed objective cannot award twice");

    const auto proof2 = verifier.verify(candidate("artifact-2", "evidence-archive/cross-check-source"),
                                        "player-1", "evidence-archive/cross-check-source");
    require(proof2.has_value(), "second objective evidence receipt is valid");
    const ActivityEvent second{"event-2", "player-1", "evidence-archive", "cross-check-source",
                               proof2->evidence_id(), proof2->artifact_sha256()};
    require(ledger.append(second, *proof2) == AppendStatus::accepted, "second objective accepted");
    projection = ledger.project("player-1");
    require(projection.xp == 65, "XP is the sum of accepted catalog rewards");
    require(projection.inventory.at("archive-token") == 1, "first item reward remains");
    require(projection.inventory.at("verified-seal") == 1, "second item reward is projected");
    require(projection.completed_quests.count("evidence-archive") == 1, "all objectives complete the quest");
    require(ledger.project("another-player").xp == 0, "player projection is scoped to player");

    // Durable journal: accepted events and their catalog rewards survive process restart.
    const std::string journal_path = "ngl-world-runtime-test.wal";
    std::remove(journal_path.c_str());
    {
        FileEventStore store(journal_path);
        EventLedger persistent(catalog, &store);
        require(persistent.restore_status() == StoreStatus::ok, "new journal starts empty");
        require(persistent.append(first, *proof1) == AppendStatus::accepted,
                "first journal event is accepted");
        require(persistent.append(second, *proof2) == AppendStatus::accepted,
                "second journal event is accepted");
        require(persistent.project("player-1").xp == 65, "journal-backed projection is correct");
    }
    {
        FileEventStore reopened_store(journal_path);
        EventLedger recovered(catalog, &reopened_store);
        require(recovered.restore_status() == StoreStatus::ok, "journal reopens cleanly");
        require(recovered.size() == 2, "both accepted events recover");
        const auto recovered_projection = recovered.project("player-1");
        require(recovered_projection.xp == 65, "XP survives restart");
        require(recovered_projection.inventory.at("archive-token") == 1,
                "inventory survives restart");
        require(recovered_projection.completed_quests.count("evidence-archive") == 1,
                "quest completion survives restart");
        require(recovered.append(first, *proof1) == AppendStatus::replayed,
                "recovered event ID remains idempotent");
        require(recovered.size() == 2, "replay after restart adds no event");
    }

    // A torn trailing frame is detected; no partial projection is exposed or appended to.
    {
        std::ofstream damaged(journal_path, std::ios::binary | std::ios::app);
        damaged.put('\x01');
        damaged.flush();
        require(static_cast<bool>(damaged), "test corruption marker written");
    }
    {
        FileEventStore damaged_store(journal_path);
        const auto read = damaged_store.read_all();
        require(read.status == StoreStatus::truncated_record, "torn journal tail is detected");
        require(read.records.size() == 2, "valid prefix is identified for diagnosis");
        EventLedger fail_closed(catalog, &damaged_store);
        require(fail_closed.restore_status() == StoreStatus::truncated_record,
                "ledger refuses a journal with a torn tail");
        require(fail_closed.size() == 0, "corrupt journal exposes no partial canonical state");
        require(fail_closed.project("player-1").xp == 0,
                "corrupt journal cannot award recovered XP");
        require(fail_closed.append(first, *proof1) == AppendStatus::storage_error,
                "writes fail closed while journal is damaged");
    }
    std::remove(journal_path.c_str());

    std::cout << "world runtime tests passed\n";
    return 0;
}
