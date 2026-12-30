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

std::optional<InstitutionalWorldPack> make_ngl_institutional_world_pack() {
    InstitutionalWorldPack pack;
    pack.world = make_ngl_institutional_world();

    // Objectives describe retained artifacts or demonstrations, not assertions
    // of approval, external publication, physical travel, or task completion.
    const std::vector<QuestDefinition> definitions = {
        {"guild_council", {
            {"position_brief", {15, "council-brief", 1}, "Write a position brief", "State the question, current position, supporting reasons, assumptions, and unresolved unknowns."},
            {"dissent_record", {20, "dissent-record", 1}, "Preserve a dissenting view", "Identify the challenged claim, strongest counterargument, supporting basis, and unresolved disagreement."}
        }},
        {"evidence-archive", {
            {"index-artifact", {25, "archive-token", 1}, "Index a source artifact", "Record a stable artifact identifier, resolving source URI, content digest, and declared provenance without treating the declaration as authentication."},
            {"cross-check-source", {40, "verified-seal", 1}, "Cross-check artifact against source", "Compare the artifact with its cited source and retain the method, matching passages, discrepancies, and limitations."}
        }},
        {"decision_packet", {
            {"decision_basis_packet", {20, "decision-dossier", 1}, "Prepare a decision basis", "Describe the issue, available options, evidence, uncertainty, and consequences without recording Founder approval."},
            {"counterargument_record", {25, "counterargument", 1}, "Record the strongest counterargument", "State the strongest objection, its assumptions, supporting evidence, and what observation could change the assessment."}
        }},
        {"rae_reproducibility", {
            {"artifact_manifest", {25, "artifact-manifest", 1}, "Create an artifact manifest", "List each artifact, source lineage, content digest, version, and reproduction dependency."},
            {"reproduction_receipt", {35, "reproducibility-seal", 1}, "Record a reproduction attempt", "Preserve steps, environment, expected result, observed result, and any failure without converting a report into verified success."}
        }},
        {"research_dossier", {
            {"prior_work_review", {20, "literature-map", 1}, "Review prior work", "Summarize relevant sources, methods, findings, dates, and limitations with resolving references."},
            {"falsifiable_hypothesis", {30, "hypothesis-card", 1}, "Write a falsifiable hypothesis", "State a testable prediction, measurable outcome, scope, and observation that would disconfirm it."}
        }},
        {"publication_draft", {
            {"publication_draft_artifact", {15, "publication-draft", 1}, "Prepare a publication draft", "Record title, intended audience, thesis, draft text, source references, and explicit draft status."},
            {"claim_check_record", {25, "fact-check", 1}, "Check publication claims", "List material factual claims with supporting sources, contrary evidence, and unresolved verification gaps."}
        }},
        {"moonshot_challenge", {
            {"moonshot_proposal", {25, "moonshot-blueprint", 1}, "Define a moonshot proposal", "State the ambitious outcome, assumptions, milestones, dependencies, risks, and cheapest meaningful falsification test."},
            {"disconfirmation_test", {40, "challenge-mark", 1}, "Design a disconfirmation test", "Specify a test that could show the proposal is wrong and retain both positive and negative observed outcomes."}
        }},
        {"fundamentals_study", {
            {"fundamentals_explanation", {15, "knowledge-notes", 1}, "Explain a fundamental concept", "Provide a plain-language explanation, precise technical definition, example, and stated limits."},
            {"demonstration_artifact", {30, "demonstration", 1}, "Produce a reproducible demonstration", "Retain the worked example or exercise, inputs, steps, outputs, and enough detail for independent reproduction."}
        }},
        {"capability_handoff", {
            {"capability_step_record", {20, "capability-token", 1}, "Record a capability step", "Describe the specific step attempted, required inputs, produced output, evidence reference, and known limitations."},
            {"handoff_evidence", {30, "handoff-kit", 1}, "Document a handoff attempt", "Link the exact artifact and transfer event, record any recipient acknowledgement as an attributed claim, and preserve refusal or failure outcomes."}
        }}
    };

    for (const auto& definition : definitions) {
        if (!pack.quests.add(definition)) return std::nullopt;
    }

    const std::pair<const char*, const char*> bindings[] = {
        {"guild_council", "guild_hall"},
        {"evidence-archive", "evidence_archive"},
        {"decision_packet", "decision_chamber"},
        {"rae_reproducibility", "rae_workbench"},
        {"research_dossier", "research_observatory"},
        {"publication_draft", "town_square"},
        {"moonshot_challenge", "moonshot_field"},
        {"fundamentals_study", "academy"},
        {"capability_handoff", "armor_bearer_forge"}
    };
    for (const auto& binding : bindings) {
        if (!pack.world.bind_quest(pack.quests, binding.first, binding.second)) {
            return std::nullopt;
        }
    }
    return pack;
}

} // namespace ngl::world
