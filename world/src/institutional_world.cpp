#include "ngl/world.hpp"

#include <algorithm>
#include <utility>

namespace ngl::world {
namespace {
bool non_empty(const std::string& value) { return !value.empty(); }
} // namespace

bool InstitutionalWorldCatalog::add_location(LocationDefinition location) {
    if (!non_empty(location.id) || !non_empty(location.display_name) ||
        !non_empty(location.institutional_function) || !non_empty(location.description) ||
        locations_.count(location.id)) {
        return false;
    }
    locations_.emplace(location.id, std::move(location));
    return true;
}

bool InstitutionalWorldCatalog::add_npc(NpcDefinition npc) {
    if (!non_empty(npc.id) || !non_empty(npc.display_name) ||
        !non_empty(npc.location_id) || !locations_.count(npc.location_id) ||
        npc.capabilities.empty() || npcs_.count(npc.id)) {
        return false;
    }
    std::set<NpcCapability> unique_capabilities;
    for (const auto capability : npc.capabilities) {
        if (!unique_capabilities.insert(capability).second) return false;
    }
    npcs_.emplace(npc.id, std::move(npc));
    return true;
}

bool InstitutionalWorldCatalog::bind_quest(const QuestCatalog& quests,
                                            const std::string& quest_id,
                                            const std::string& location_id) {
    if (!non_empty(quest_id) || !non_empty(location_id) ||
        !quests.find(quest_id) || !locations_.count(location_id) ||
        quest_locations_.count(quest_id)) {
        return false;
    }
    quest_locations_.emplace(quest_id, location_id);
    return true;
}

std::vector<const LocationDefinition*> InstitutionalWorldCatalog::locations() const {
    std::vector<const LocationDefinition*> result;
    result.reserve(locations_.size());
    for (const auto& entry : locations_) result.push_back(&entry.second);
    return result;
}

std::vector<std::string> InstitutionalWorldCatalog::quest_ids_at(
    const std::string& location_id) const {
    std::vector<std::string> result;
    if (!locations_.count(location_id)) return result;
    for (const auto& entry : quest_locations_) {
        if (entry.second == location_id) result.push_back(entry.first);
    }
    return result;
}

const LocationDefinition* InstitutionalWorldCatalog::find_location(
    const std::string& location_id) const {
    const auto it = locations_.find(location_id);
    return it == locations_.end() ? nullptr : &it->second;
}

const NpcDefinition* InstitutionalWorldCatalog::find_npc(const std::string& npc_id) const {
    const auto it = npcs_.find(npc_id);
    return it == npcs_.end() ? nullptr : &it->second;
}

std::vector<const NpcDefinition*> InstitutionalWorldCatalog::npcs_at(
    const std::string& location_id) const {
    std::vector<const NpcDefinition*> result;
    if (!locations_.count(location_id)) return result;
    for (const auto& entry : npcs_) {
        if (entry.second.location_id == location_id) result.push_back(&entry.second);
    }
    return result;
}

WorldProjection InstitutionalWorldCatalog::project(const EvidenceLinkedActivity& activity) const {
    WorldProjection result;
    for (const auto& quest_id : activity.quest_ids()) {
        const auto it = quest_locations_.find(quest_id);
        if (it != quest_locations_.end()) result.evidence_linked_locations.insert(it->second);
    }
    return result;
}

InstitutionalWorldCatalog make_ngl_institutional_world() {
    InstitutionalWorldCatalog world;
    world.add_location({"guild_hall", "Guild Hall",
        "Agent coordination, councils, and bounded collaboration",
        "The institution's meeting place. Collaborators can propose and challenge work; they cannot grant themselves authority."});
    world.add_location({"evidence_archive", "Evidence Archive",
        "Provenance, source artifacts, contradictions, dissent, and failure history",
        "Claims and counterclaims remain inspectable. Rejected and failed records are retained rather than erased."});
    world.add_location({"decision_chamber", "Decision Chamber",
        "Founder adjudication and consequential human authorization",
        "A reserved human gate. NPCs may prepare options and objections but cannot approve, reject, or execute Founder decisions."});
    world.add_location({"rae_workbench", "RAE Workbench",
        "Artifact construction, lineage, and reproducible verification",
        "Ideas become inspectable artifacts with source lineage, tests, receipts, and explicit limitations."});
    world.add_location({"research_observatory", "Research Observatory",
        "Literature, hypotheses, experiments, and cross-disciplinary investigation",
        "Research leads remain leads until independently checked; experiments preserve negative results and competing explanations."});
    world.add_location({"town_square", "TownSquare",
        "Publication, absurd social satire, civic discourse, and performance praxis",
        "Drafts, publications, public arguments, and satire are world objects; drafting is not external publication."});
    world.add_location({"moonshot_field", "Moonshot Field",
        "Speculative prototypes, radical possibilities, and explicit uncertainty",
        "High-ambition work is welcome, but hypotheses, feasibility, evidence, and unknowns remain distinct."});
    world.add_location({"academy", "Academy",
        "Polymathy training and fundamental knowledge",
        "Learning objectives connect disciplines to established concepts and preserve the difference between study and demonstrated skill."});
    world.add_location({"armor_bearer_forge", "Armor Bearer Forge",
        "Step-wise capability transfer, practical support, and repeatable handoffs",
        "A capability is earned through demonstrated steps and retained evidence, not through an NPC declaration."});

    world.add_npc({"prometheus", "Prometheus", "research_observatory",
        NpcDisposition::collaborator,
        {NpcCapability::propose, NpcCapability::research_lead, NpcCapability::synthesize}});
    world.add_npc({"bob", "Bob", "research_observatory",
        NpcDisposition::adversary, {NpcCapability::critique}});
    world.add_npc({"observer", "Observer", "evidence_archive",
        NpcDisposition::collaborator,
        {NpcCapability::observe_evidence, NpcCapability::summarize}});
    world.add_npc({"contradiction_clerk", "Contradiction Clerk", "evidence_archive",
        NpcDisposition::adversary, {NpcCapability::critique}});
    world.add_npc({"carrier", "Carrier", "guild_hall",
        NpcDisposition::collaborator, {NpcCapability::summarize}});
    world.add_npc({"cutter", "Cutter", "guild_hall",
        NpcDisposition::adversary, {NpcCapability::critique}});
    return world;
}

} // namespace ngl::world
