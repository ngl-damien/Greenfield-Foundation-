#include "ngl/world_navigation.hpp"
#include "ngl/world.hpp"

#include <cstdlib>
#include <utility>

namespace ngl::world {

std::optional<WorldNavigation> WorldNavigation::create(
    const InstitutionalWorldCatalog& world, const std::string& spawn_location) {
    const std::pair<const char*, WorldMapPosition> nodes[] = {
        {"research_observatory", {0, 0}},
        {"guild_hall", {1, 0}},
        {"town_square", {2, 0}},
        {"rae_workbench", {0, 1}},
        {"evidence_archive", {1, 1}},
        {"decision_chamber", {2, 1}},
        {"academy", {0, 2}},
        {"armor_bearer_forge", {1, 2}},
        {"moonshot_field", {2, 2}}
    };

    if (world.locations().size() != sizeof(nodes) / sizeof(nodes[0])) {
        return std::nullopt;
    }

    WorldNavigation navigation;
    for (const auto& node : nodes) {
        if (!world.find_location(node.first) ||
            !navigation.positions_.emplace(node.first, node.second).second) {
            return std::nullopt;
        }
        navigation.adjacency_.emplace(node.first, std::set<std::string>{});
    }
    if (!navigation.positions_.count(spawn_location)) return std::nullopt;

    for (const auto& left : navigation.positions_) {
        for (const auto& right : navigation.positions_) {
            const int distance =
                std::abs(left.second.column - right.second.column) +
                std::abs(left.second.row - right.second.row);
            if (distance == 1) {
                navigation.adjacency_.at(left.first).insert(right.first);
            }
        }
    }
    navigation.current_location_ = spawn_location;
    return navigation;
}

bool WorldNavigation::can_move_to(const std::string& location_id) const {
    const auto current = adjacency_.find(current_location_);
    return current != adjacency_.end() && current->second.count(location_id) == 1U;
}

bool WorldNavigation::move_to(const std::string& location_id) {
    if (!can_move_to(location_id)) return false;
    current_location_ = location_id;
    return true;
}

std::optional<WorldMapPosition> WorldNavigation::position_for(
    const std::string& location_id) const {
    const auto found = positions_.find(location_id);
    if (found == positions_.end()) return std::nullopt;
    return found->second;
}

std::vector<std::string> WorldNavigation::adjacent_locations(
    const std::string& location_id) const {
    std::vector<std::string> result;
    const auto found = adjacency_.find(location_id);
    if (found == adjacency_.end()) return result;
    result.assign(found->second.begin(), found->second.end());
    return result;
}

} // namespace ngl::world
