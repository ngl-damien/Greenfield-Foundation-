#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace ngl::world {

class InstitutionalWorldCatalog;

struct WorldMapPosition {
    int column = 0;
    int row = 0;
};

// Session-local movement through the institutional world. Movement is UI state:
// it is not evidence of a physical visit, quest activity, XP, or authority.
class WorldNavigation {
public:
    static std::optional<WorldNavigation> create(
        const InstitutionalWorldCatalog& world,
        const std::string& spawn_location = "guild_hall");

    const std::string& current_location() const noexcept { return current_location_; }
    bool can_move_to(const std::string& location_id) const;
    bool move_to(const std::string& location_id);
    std::optional<WorldMapPosition> position_for(
        const std::string& location_id) const;
    std::vector<std::string> adjacent_locations(
        const std::string& location_id) const;

private:
    std::string current_location_;
    std::map<std::string, WorldMapPosition> positions_;
    std::map<std::string, std::set<std::string>> adjacency_;
};

} // namespace ngl::world
