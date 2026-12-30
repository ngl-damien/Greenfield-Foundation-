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


enum class WorldPositionStoreStatus {
    ok,
    not_found,
    invalid_record,
    io_error
};

struct WorldPositionReadResult {
    WorldPositionStoreStatus status = WorldPositionStoreStatus::not_found;
    std::string location_id;
};

// Persists only the player's last selected map location for local resume.
// This is a UI preference, never proof of a physical visit or gameplay activity.
class FileWorldPositionStore {
public:
    explicit FileWorldPositionStore(std::string path);
    WorldPositionReadResult read(const InstitutionalWorldCatalog& world) const;
    WorldPositionStoreStatus write(
        const std::string& location_id,
        const InstitutionalWorldCatalog& world) const;

private:
    std::string path_;
};

} // namespace ngl::world
