#include "ngl/world.hpp"

#include <iostream>
#include <stdexcept>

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

    std::cout << "world runtime tests passed\n";
    return 0;
}
