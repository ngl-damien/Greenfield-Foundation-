#include "ngl/world.hpp"

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace ngl::world;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    auto pack = make_ngl_institutional_world_pack();
    require(pack.has_value(), "the institutional world and quest pack is internally consistent");
    auto& world = pack->world;
    auto& quests = pack->quests;
    require(world.locations().size() == 9,
            "the primary world catalog exposes all nine institutional locations");
    require(quests.size() == 9,
            "each institutional location has one concrete catalog quest");

    const std::vector<std::pair<std::string, std::string>> expected_quests = {
        {"guild_hall", "guild_council"},
        {"evidence_archive", "evidence-archive"},
        {"decision_chamber", "decision_packet"},
        {"rae_workbench", "rae_reproducibility"},
        {"research_observatory", "research_dossier"},
        {"town_square", "publication_draft"},
        {"moonshot_field", "moonshot_challenge"},
        {"academy", "fundamentals_study"},
        {"armor_bearer_forge", "capability_handoff"}
    };
    for (const auto& expected : expected_quests) {
        const auto* location = world.find_location(expected.first);
        require(location != nullptr, "every quest binding points to a real world location");
        const auto bound = world.quest_ids_at(expected.first);
        require(bound.size() == 1 && bound.front() == expected.second,
                "each institutional location exposes its one declared quest");
        const auto* quest = quests.find(expected.second);
        require(quest != nullptr && quest->objectives.size() == 2,
                "each institutional quest has two catalog-defined objectives");
        for (const auto& objective : quest->objectives) {
            require(objective.reward.xp > 0 && objective.reward.item_quantity == 1 &&
                        !objective.reward.item_id.empty(),
                    "objective rewards are fixed by the catalog, not by player input");
            require(!objective.title.empty() &&
                        objective.title != objective.id &&
                        !objective.acceptance_criteria.empty(),
                    "every playable objective has human-readable work and acceptance criteria");
        }
    }

    const auto* archive = world.find_location("evidence_archive");
    require(archive != nullptr, "Evidence Archive exists as a world location");
    require(archive->institutional_function.find("Provenance") != std::string::npos,
            "Evidence Archive declares its institutional function");
    const auto* chamber = world.find_location("decision_chamber");
    require(chamber != nullptr &&
                chamber->institutional_function.find("Founder") != std::string::npos,
            "Decision Chamber explicitly reserves Founder adjudication");
    const auto* decision_quest = quests.find("decision_packet");
    require(decision_quest != nullptr &&
                decision_quest->objectives.front().id == "decision_basis_packet" &&
                decision_quest->objectives.back().id == "counterargument_record",
            "Decision Chamber objectives prepare a decision packet without granting approval");
    require(decision_quest->objectives.front().acceptance_criteria.find("without recording Founder approval") != std::string::npos,
            "decision objective criteria explicitly preserve the Founder approval boundary");
    const auto* town_quest = quests.find("publication_draft");
    require(town_quest != nullptr &&
                town_quest->objectives.front().acceptance_criteria.find("draft status") != std::string::npos,
            "TownSquare drafting is not misrepresented as external publication");
    const auto* moonshot_quest = quests.find("moonshot_challenge");
    require(moonshot_quest != nullptr &&
                moonshot_quest->objectives.back().acceptance_criteria.find("negative observed outcomes") != std::string::npos,
            "Moonshot testing preserves disconfirmation and negative outcomes");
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

    require(world.quest_ids_at("unknown-location").empty(),
            "unknown locations expose no quests");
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
            "opening the world does not manufacture an evidence-linked location context");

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
            "accepted quest activity projects evidence-linked location context, not a physical visit");
    require(evidence_world.evidence_linked_locations.count("guild_hall") == 0,
            "unrelated locations do not acquire evidence-linked context");
    require(before_world_projection.xp == after_world_projection.xp &&
                before_world_projection.inventory == after_world_projection.inventory,
            "world projection is read-only and cannot grant XP or inventory");

    // A real Research Observatory objective flows through the same verified
    // evidence → retained event → catalog reward → location-context projection.
    EventLedger research_ledger(quests);
    const auto research_evidence = verifier.verify(
        {"literature-map-proof", "player-2", "research_dossier/prior_work_review",
         "sha256:literature-map-proof", "https://evidence.invalid/literature-map-proof"},
        "player-2", "research_dossier/prior_work_review");
    require(research_evidence.has_value(), "research evidence passes the injected verifier fixture");
    const ActivityEvent research_event{
        "research-event", "player-2", "research_dossier", "prior_work_review",
        research_evidence->evidence_id(), research_evidence->artifact_sha256(),
        research_evidence->source_uri()
    };
    require(research_ledger.append(research_event, *research_evidence) == AppendStatus::accepted,
            "a verified research artifact can complete its catalog-defined objective");
    const auto research_projection = research_ledger.project("player-2");
    require(research_projection.xp == 20 &&
                research_projection.inventory.at("literature-map") == 1,
            "research progression and inventory come only from the catalog reward");
    require(world.project(research_ledger.evidence_linked_activity("player-2"))
                .evidence_linked_locations.count("research_observatory") == 1,
            "accepted research activity is linked to its institutional location");

    require(!world.add_npc({"unplaced", "Unplaced NPC", "missing-location",
                NpcDisposition::collaborator, {NpcCapability::summarize}}),
            "NPCs cannot be installed outside a defined location");
    require(!world.add_npc({"duplicate-capability", "Bad Profile", "guild_hall",
                NpcDisposition::collaborator,
                {NpcCapability::critique, NpcCapability::critique}}),
            "NPC capability lists reject duplicate entries");

    return 0;
}
