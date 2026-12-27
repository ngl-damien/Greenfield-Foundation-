#include "ngl/world.hpp"

#include <stdexcept>
#include <string>

using namespace ngl::world;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    auto world = make_ngl_institutional_world();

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
    require(!world.bind_quest(quests, "missing-quest", "evidence_archive"),
            "unknown quests cannot be installed as world objectives");
    require(!world.bind_quest(quests, "evidence-archive", "missing-location"),
            "quests cannot bind to unknown locations");
    require(!world.bind_quest(quests, "evidence-archive", "guild_hall"),
            "a quest cannot be rebound to a second location");

    PlayerProjection untouched;
    const auto empty_world = world.project(untouched);
    require(empty_world.visited_locations.empty(),
            "opening the world does not manufacture a visited location");

    untouched.demonstrated_quests.insert("evidence-archive");
    const auto demonstrated_world = world.project(untouched);
    require(demonstrated_world.visited_locations.count("evidence_archive") == 1,
            "accepted quest activity projects its bound location as visited");
    require(demonstrated_world.visited_locations.count("guild_hall") == 0,
            "unrelated locations do not become visited");
    require(untouched.xp == 0 && untouched.inventory.empty(),
            "world projection does not grant XP or inventory");

    require(!world.add_npc({"unplaced", "Unplaced NPC", "missing-location",
                NpcDisposition::collaborator, {NpcCapability::summarize}}),
            "NPCs cannot be installed outside a defined location");
    require(!world.add_npc({"duplicate-capability", "Bad Profile", "guild_hall",
                NpcDisposition::collaborator,
                {NpcCapability::critique, NpcCapability::critique}}),
            "NPC capability lists reject duplicate entries");

    return 0;
}
