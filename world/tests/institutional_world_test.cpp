#include "ngl/world.hpp"

#include <stdexcept>
#include <string>

using namespace ngl::world;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    auto world = make_ngl_institutional_world();
    require(world.locations().size() == 9,
            "the primary world catalog exposes all nine institutional locations");

    const auto* archive = world.find_location("evidence_archive");
    require(archive != nullptr, "Evidence Archive exists as a world location");
    require(archive->institutional_function.find("Provenance") != std::string::npos,
            "Evidence Archive declares its institutional function");
    const auto* chamber = world.find_location("decision_chamber");
    require(chamber != nullptr &&
                chamber->institutional_function.find("Founder") != std::string::npos,
            "Decision Chamber explicitly reserves Founder adjudication");
    require(world.npcs_at("decision_chamber").empty(),
            "no NPC is installed as an authority inside the human decision gate");

    const auto research_npcs = world.npcs_at("research_observatory");
    require(research_npcs.size() == 2, "Research Observatory has two bounded roles");
    const auto* prometheus = world.find_npc("prometheus");
    const auto* bob = world.find_npc("bob");
    require(prometheus && prometheus->disposition == NpcDisposition::collaborator,
            "Prometheus is classified as a collaborator");
    require(bob && bob->disposition == NpcDisposition::adversary,
            "Bob is classified as an adversary");
    require(bob->capabilities.size() == 1 &&
                bob->capabilities.front() == NpcCapability::critique,
            "Bob's adversarial role is bounded to critique");

    QuestCatalog quests;
    require(quests.add({"evidence-archive", {
        {"index-artifact", {25, "archive-token", 1}},
        {"cross-check-source", {40, "verified-seal", 1}}
    }}), "test quest is accepted");
    require(world.bind_quest(quests, "evidence-archive", "evidence_archive"),
            "a real catalog quest binds to an institutional location");
    const auto archive_quests = world.quest_ids_at("evidence_archive");
    require(archive_quests.size() == 1 && archive_quests.front() == "evidence-archive",
            "a location exposes its bound real quest IDs for native rendering");
    require(world.quest_ids_at("guild_hall").empty(),
            "a location exposes no quest until a real catalog quest is bound");
    require(!world.bind_quest(quests, "missing-quest", "evidence_archive"),
            "unknown quests cannot be installed as world objectives");
    require(!world.bind_quest(quests, "evidence-archive", "missing-location"),
            "quests cannot bind to unknown locations");
    require(!world.bind_quest(quests, "evidence-archive", "guild_hall"),
            "a quest cannot be rebound to a second location");

    EvidenceVerifier verifier([](const EvidenceCandidate& candidate, const std::string& scope) {
        return candidate.source_uri.rfind("https://evidence.invalid/", 0) == 0 &&
               candidate.scope_id == scope;
    });
    EventLedger ledger(quests);
    const auto empty_activity = ledger.evidence_linked_activity("player-1");
    require(world.project(empty_activity).evidence_linked_locations.empty(),
            "opening the world does not manufacture a evidence-linked location context");

    const auto evidence = verifier.verify(
        {"archive-proof", "player-1", "evidence-archive/index-artifact",
         "sha256:archive-proof", "https://evidence.invalid/archive-proof"},
        "player-1", "evidence-archive/index-artifact");
    require(evidence.has_value(), "test evidence passes the injected verifier fixture");
    const ActivityEvent event{"archive-event", "player-1", "evidence-archive", "index-artifact",
        evidence->evidence_id(), evidence->artifact_sha256(), evidence->source_uri()};
    require(ledger.append(event, *evidence) == AppendStatus::accepted,
            "an independently admitted activity event is accepted");
    const auto before_world_projection = ledger.project("player-1");
    const auto evidence_world = world.project(ledger.evidence_linked_activity("player-1"));
    const auto after_world_projection = ledger.project("player-1");
    require(evidence_world.evidence_linked_locations.count("evidence_archive") == 1,
            "accepted quest activity projects its bound location as visited");
    require(evidence_world.evidence_linked_locations.count("guild_hall") == 0,
            "unrelated locations do not become visited");
    require(before_world_projection.xp == after_world_projection.xp &&
                before_world_projection.inventory == after_world_projection.inventory,
            "world projection is read-only and cannot grant XP or inventory");

    require(!world.add_npc({"unplaced", "Unplaced NPC", "missing-location",
                NpcDisposition::collaborator, {NpcCapability::summarize}}),
            "NPCs cannot be installed outside a defined location");
    require(!world.add_npc({"duplicate-capability", "Bad Profile", "guild_hall",
                NpcDisposition::collaborator,
                {NpcCapability::critique, NpcCapability::critique}}),
            "NPC capability lists reject duplicate entries");

    return 0;
}
