#include "ngl/world.hpp"
#include "ngl/world_navigation.hpp"

#include <cstdio>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

using namespace ngl::world;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    auto pack = make_ngl_institutional_world_pack();
    require(pack.has_value(), "the institutional world pack is valid");

    auto navigation = WorldNavigation::create(pack->world);
    require(navigation.has_value(), "the complete institutional catalog creates a walkable world");
    require(navigation->current_location() == "guild_hall",
            "the Founder starts in Guild Hall");
    require(navigation->position_for("guild_hall")->column == 1 &&
                navigation->position_for("guild_hall")->row == 0,
            "the spawn location has a stable map coordinate");

    std::set<std::pair<int, int>> occupied;
    for (const auto* location : pack->world.locations()) {
        const auto position = navigation->position_for(location->id);
        require(position.has_value(), "every institutional location has a map position");
        require(position->column >= 0 && position->column < 3 &&
                    position->row >= 0 && position->row < 3,
                "all map positions remain inside the 3-by-3 world");
        require(occupied.emplace(position->column, position->row).second,
                "two institutions cannot occupy the same map tile");
    }
    require(occupied.size() == 9U, "all nine institutions occupy unique world tiles");

    const auto neighbors = navigation->adjacent_locations("guild_hall");
    require(neighbors.size() == 3U,
            "Guild Hall connects to Observatory, TownSquare, and Evidence Archive");
    require(navigation->can_move_to("research_observatory") &&
                navigation->can_move_to("town_square") &&
                navigation->can_move_to("evidence_archive"),
            "only orthogonally connected locations are immediately reachable");
    require(!navigation->can_move_to("moonshot_field") &&
                !navigation->can_move_to("unknown_location"),
            "movement cannot jump across the map or enter an unknown location");

    require(navigation->move_to("evidence_archive"),
            "the player can walk from Guild Hall into the adjacent Archive");
    require(navigation->current_location() == "evidence_archive",
            "successful movement changes the current location");
    require(!navigation->move_to("moonshot_field") &&
                navigation->current_location() == "evidence_archive",
            "a rejected jump leaves the current location unchanged");
    require(navigation->move_to("armor_bearer_forge"),
            "the player can walk from Archive to the adjacent Forge");
    require(!navigation->move_to("research_observatory"),
            "the player cannot move diagonally across the world");
    require(navigation->move_to("evidence_archive") &&
                navigation->move_to("guild_hall"),
            "the player can retrace a valid route");

    require(!WorldNavigation::create(pack->world, "missing_spawn").has_value(),
            "an unknown spawn location fails closed");

    InstitutionalWorldCatalog incomplete;
    require(incomplete.add_location({"only", "Only", "Test", "Incomplete test world"}),
            "the incomplete fixture is valid");
    require(!WorldNavigation::create(incomplete).has_value(),
            "a partial catalog cannot silently become the canonical nine-location map");

    const std::string position_path =
        "/tmp/ngl-world-position-test-" +
        std::to_string(static_cast<long long>(::getpid())) + ".dat";
    std::remove(position_path.c_str());
    std::remove((position_path + ".tmp").c_str());
    FileWorldPositionStore position_store(position_path);
    const auto missing_position = position_store.read(pack->world);
    require(missing_position.status == WorldPositionStoreStatus::not_found,
            "a first launch has no saved location and uses the catalog spawn");

    auto resumable_navigation = WorldNavigation::create(pack->world);
    require(resumable_navigation.has_value(), "a fresh navigation session is available");
    require(position_store.write(resumable_navigation->current_location(), pack->world) ==
                WorldPositionStoreStatus::ok,
            "the initial spawn can be saved as a local resume preference");
    require(resumable_navigation->move_to("evidence_archive"),
            "the player can enter the adjacent Archive before saving position");
    require(position_store.write(resumable_navigation->current_location(), pack->world) ==
                WorldPositionStoreStatus::ok,
            "successful movement can update the local resume preference");

    const auto saved_position = position_store.read(pack->world);
    require(saved_position.status == WorldPositionStoreStatus::ok &&
                saved_position.location_id == "evidence_archive",
            "the store returns the last valid institutional location");
    {
        std::ifstream saved(position_path, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(saved)),
                                std::istreambuf_iterator<char>());
        require(bytes.rfind("NGLPOS2\n", 0) == 0 &&
                    bytes.size() > std::string("NGLPOS2\n").size() + 8U,
                "new position checkpoints carry the version-2 checksum envelope");
    }

    const std::string legacy_path = position_path + ".legacy";
    {
        std::ofstream legacy(legacy_path, std::ios::binary | std::ios::trunc);
        legacy << "NGLPOS1\nevidence_archive\n";
    }
    const auto legacy_position = FileWorldPositionStore(legacy_path).read(pack->world);
    require(legacy_position.status == WorldPositionStoreStatus::ok &&
                legacy_position.location_id == "evidence_archive",
            "version-1 local preferences remain readable during upgrade");
    std::remove(legacy_path.c_str());
    auto resumed_navigation =
        WorldNavigation::create(pack->world, saved_position.location_id);
    require(resumed_navigation.has_value() &&
                resumed_navigation->current_location() == "evidence_archive",
            "a new process can resume at the last saved location");
    require(position_store.write("unknown_location", pack->world) ==
                WorldPositionStoreStatus::invalid_record,
            "unknown locations cannot be persisted as a valid resume point");
    const auto after_rejected_write = position_store.read(pack->world);
    require(after_rejected_write.status == WorldPositionStoreStatus::ok &&
                after_rejected_write.location_id == "evidence_archive",
            "a rejected location write leaves the previous checkpoint intact");

#if defined(__unix__) || defined(__APPLE__) || defined(__ANDROID__)
    const std::string process_position_path = position_path + ".process";
    std::remove(process_position_path.c_str());
    std::remove((process_position_path + ".tmp").c_str());
    const pid_t writer = ::fork();
    require(writer >= 0, "a separate process can be started for restart persistence coverage");
    if (writer == 0) {
        FileWorldPositionStore child_store(process_position_path);
        const auto status = child_store.write("town_square", pack->world);
        ::_exit(status == WorldPositionStoreStatus::ok ? 0 : 1);
    }
    int writer_status = 0;
    require(::waitpid(writer, &writer_status, 0) == writer,
            "the position writer process exits before the simulated restart read");
    require(WIFEXITED(writer_status) && WEXITSTATUS(writer_status) == 0,
            "the separate process durably writes a valid location checkpoint");
    const auto after_process_restart =
        FileWorldPositionStore(process_position_path).read(pack->world);
    require(after_process_restart.status == WorldPositionStoreStatus::ok &&
                after_process_restart.location_id == "town_square",
            "a new process restores the location written by the previous process");
    std::remove(process_position_path.c_str());
    std::remove((process_position_path + ".tmp").c_str());
#endif

    {
        std::ofstream corrupt(position_path, std::ios::binary | std::ios::trunc);
        corrupt << "NGLPOS1\nnot_a_catalog_location\n";
        require(static_cast<bool>(corrupt), "the corrupt position fixture is written");
    }
    const auto corrupt_position = position_store.read(pack->world);
    require(corrupt_position.status == WorldPositionStoreStatus::invalid_record &&
                corrupt_position.location_id.empty(),
            "corrupt or unknown saved locations fail closed without a partial value");
    {
        std::ofstream corrupt_checksum(position_path, std::ios::binary | std::ios::trunc);
        corrupt_checksum << "NGLPOS2\nevidence_archive\n00000000\n";
    }
    const auto checksum_mismatch = position_store.read(pack->world);
    require(checksum_mismatch.status == WorldPositionStoreStatus::invalid_record &&
                checksum_mismatch.location_id.empty(),
            "a valid location with a corrupted checksum is rejected without a partial value");
    {
        std::ofstream empty(position_path, std::ios::binary | std::ios::trunc);
        require(static_cast<bool>(empty), "the empty-file corruption fixture is created");
    }
    const auto empty_position = position_store.read(pack->world);
    require(empty_position.status == WorldPositionStoreStatus::invalid_record &&
                empty_position.location_id.empty(),
            "an empty checkpoint is rejected safely without reading beyond its buffer");
    std::remove(position_path.c_str());
    std::remove((position_path + ".tmp").c_str());

    // Movement is deliberately independent of EventLedger and grants no reward.
    EventLedger ledger(pack->quests);
    const auto before = ledger.project("founder");
    require(navigation->move_to("research_observatory"),
            "a valid adjacent move remains available after returning to spawn");
    const auto after = ledger.project("founder");
    require(before.xp == after.xp && before.inventory == after.inventory &&
                before.completed_objectives == after.completed_objectives,
            "walking changes navigation only, never XP, inventory, or quest progress");
    return 0;
}
