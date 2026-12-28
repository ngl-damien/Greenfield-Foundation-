#include "ngl/world_navigation.hpp"
#include "ngl/world.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <iterator>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace ngl::world {

namespace {
constexpr char kPositionMagic[] = {'N', 'G', 'L', 'P', 'O', 'S', '2', '\n'};
constexpr char kLegacyPositionMagic[] = {'N', 'G', 'L', 'P', 'O', 'S', '1', '\n'};
constexpr std::size_t kMaximumLocationIdBytes = 64U;
constexpr std::size_t kChecksumHexBytes = 8U;
constexpr std::size_t kMaximumPositionBytes =
    sizeof(kPositionMagic) + kMaximumLocationIdBytes + 1U +
    kChecksumHexBytes + 1U;

std::uint32_t position_checksum(const std::string& location_id) {
    // FNV-1a detects accidental record corruption; it is not authentication
    // and does not protect against a writer who can replace the private file.
    std::uint32_t value = 2166136261U;
    for (const unsigned char byte : location_id) {
        value ^= byte;
        value *= 16777619U;
    }
    return value;
}

std::string checksum_hex(const std::string& location_id) {
    static constexpr char digits[] = "0123456789abcdef";
    const std::uint32_t value = position_checksum(location_id);
    std::string result(kChecksumHexBytes, '0');
    for (std::size_t i = 0; i < kChecksumHexBytes; ++i) {
        const unsigned shift = static_cast<unsigned>((kChecksumHexBytes - 1U - i) * 4U);
        result[i] = digits[(value >> shift) & 0x0fU];
    }
    return result;
}

bool valid_location_id(const std::string& location_id,
                       const InstitutionalWorldCatalog& world) {
    return !location_id.empty() &&
        location_id.size() <= kMaximumLocationIdBytes &&
        location_id.find('\n') == std::string::npos &&
        location_id.find('\0') == std::string::npos &&
        world.find_location(location_id) != nullptr;
}

bool write_all(int fd, const char* bytes, std::size_t size) {
    std::size_t written = 0;
    while (written < size) {
        const auto count = ::write(fd, bytes + written, size - written);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        written += static_cast<std::size_t>(count);
    }
    return true;
}

bool sync_parent_directory(const std::string& path) {
    const auto slash = path.find_last_of('/');
    const std::string directory = slash == std::string::npos
        ? "." : (slash == 0 ? "/" : path.substr(0, slash));
    const int fd = ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return false;
    int result;
    do {
        result = ::fsync(fd);
    } while (result != 0 && errno == EINTR);
    const int close_result = ::close(fd);
    return result == 0 && close_result == 0;
}
} // namespace

FileWorldPositionStore::FileWorldPositionStore(std::string path)
    : path_(std::move(path)) {}

WorldPositionReadResult FileWorldPositionStore::read(
    const InstitutionalWorldCatalog& world) const {
    if (path_.empty()) return {WorldPositionStoreStatus::io_error, {}};
    const int fd = ::open(path_.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return {errno == ENOENT ? WorldPositionStoreStatus::not_found
                                : WorldPositionStoreStatus::io_error, {}};
    }

    std::vector<char> bytes;
    bytes.reserve(kMaximumPositionBytes + 1U);
    char buffer[32];
    while (true) {
        const auto count = ::read(fd, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) {
            ::close(fd);
            return {WorldPositionStoreStatus::io_error, {}};
        }
        if (count == 0) break;
        bytes.insert(bytes.end(), buffer, buffer + count);
        if (bytes.size() > kMaximumPositionBytes) {
            ::close(fd);
            return {WorldPositionStoreStatus::invalid_record, {}};
        }
    }
    if (::close(fd) != 0) return {WorldPositionStoreStatus::io_error, {}};

    if (bytes.empty() || bytes.back() != '\n') {
        return {WorldPositionStoreStatus::invalid_record, {}};
    }

    const bool current_format = bytes.size() > sizeof(kPositionMagic) +
            kChecksumHexBytes + 1U &&
        std::equal(std::begin(kPositionMagic), std::end(kPositionMagic), bytes.begin());
    const bool legacy_format = bytes.size() > sizeof(kLegacyPositionMagic) &&
        std::equal(std::begin(kLegacyPositionMagic), std::end(kLegacyPositionMagic),
                   bytes.begin());
    if (!current_format && !legacy_format) {
        return {WorldPositionStoreStatus::invalid_record, {}};
    }

    const std::size_t magic_size = current_format
        ? sizeof(kPositionMagic) : sizeof(kLegacyPositionMagic);
    const auto payload_begin = bytes.begin() + static_cast<std::ptrdiff_t>(magic_size);
    const auto payload_end = bytes.end() - 1;

    if (legacy_format) {
        const std::string location_id(payload_begin, payload_end);
        if (!valid_location_id(location_id, world)) {
            return {WorldPositionStoreStatus::invalid_record, {}};
        }
        return {WorldPositionStoreStatus::ok, location_id};
    }

    const auto separator = std::find(payload_begin, payload_end, '\\n');
    if (separator == payload_end) {
        return {WorldPositionStoreStatus::invalid_record, {}};
    }
    const std::string location_id(payload_begin, separator);
    const std::string supplied_checksum(separator + 1, payload_end);
    if (!valid_location_id(location_id, world) ||
        supplied_checksum.size() != kChecksumHexBytes ||
        supplied_checksum != checksum_hex(location_id)) {
        return {WorldPositionStoreStatus::invalid_record, {}};
    }
    return {WorldPositionStoreStatus::ok, location_id};
}

WorldPositionStoreStatus FileWorldPositionStore::write(
    const std::string& location_id,
    const InstitutionalWorldCatalog& world) const {
    if (path_.empty()) return WorldPositionStoreStatus::io_error;
    if (!valid_location_id(location_id, world)) {
        return WorldPositionStoreStatus::invalid_record;
    }

    std::string bytes(kPositionMagic, kPositionMagic + sizeof(kPositionMagic));
    bytes += location_id;
    bytes += '\n';
    bytes += checksum_hex(location_id);
    bytes += '\n';
    const std::string temporary_path = path_ + ".tmp";
    const int fd = ::open(temporary_path.c_str(),
                          O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return WorldPositionStoreStatus::io_error;
    bool success = write_all(fd, bytes.data(), bytes.size());
    if (success) {
        int result;
        do {
            result = ::fsync(fd);
        } while (result != 0 && errno == EINTR);
        success = result == 0;
    }
    const int close_result = ::close(fd);
    success = success && close_result == 0;
    if (!success) {
        std::remove(temporary_path.c_str());
        return WorldPositionStoreStatus::io_error;
    }
    if (std::rename(temporary_path.c_str(), path_.c_str()) != 0) {
        std::remove(temporary_path.c_str());
        return WorldPositionStoreStatus::io_error;
    }
    if (!sync_parent_directory(path_)) return WorldPositionStoreStatus::io_error;
    return WorldPositionStoreStatus::ok;
}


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
