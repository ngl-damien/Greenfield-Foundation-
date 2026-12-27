#include "ngl/world.hpp"

#include <cerrno>
#include <cstdint>
#include <fstream>
#include <fcntl.h>
#include <iterator>
#include <limits>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace ngl::world {
namespace {

constexpr char kMagic[8] = {'N', 'G', 'L', 'W', 'A', 'L', '2', '\n'};
constexpr std::uint32_t kRecordVersion = 2;
constexpr std::uint32_t kMaxRecordBytes = 1024U * 1024U;

class ScopedFileLock {
public:
    ScopedFileLock(const std::string& journal_path, int operation) {
        const std::string lock_path = journal_path + ".lock";
        fd_ = ::open(lock_path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (fd_ < 0) return;
        while (::flock(fd_, operation) != 0) {
            if (errno == EINTR) continue;
            ::close(fd_);
            fd_ = -1;
            return;
        }
    }

    ~ScopedFileLock() {
        if (fd_ >= 0) {
            ::flock(fd_, LOCK_UN);
            ::close(fd_);
        }
    }

    bool acquired() const noexcept { return fd_ >= 0; }

    ScopedFileLock(const ScopedFileLock&) = delete;
    ScopedFileLock& operator=(const ScopedFileLock&) = delete;

private:
    int fd_ = -1;
};

bool write_all(int fd, const unsigned char* bytes, std::size_t size) {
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

void put_u32(std::vector<unsigned char>& out, std::uint32_t value) {
    out.push_back(static_cast<unsigned char>(value & 0xffU));
    out.push_back(static_cast<unsigned char>((value >> 8U) & 0xffU));
    out.push_back(static_cast<unsigned char>((value >> 16U) & 0xffU));
    out.push_back(static_cast<unsigned char>((value >> 24U) & 0xffU));
}

bool get_u32(const std::vector<unsigned char>& bytes, std::size_t& offset,
             std::uint32_t& value) {
    if (offset > bytes.size() || bytes.size() - offset < 4U) return false;
    value = static_cast<std::uint32_t>(bytes[offset]) |
            (static_cast<std::uint32_t>(bytes[offset + 1U]) << 8U) |
            (static_cast<std::uint32_t>(bytes[offset + 2U]) << 16U) |
            (static_cast<std::uint32_t>(bytes[offset + 3U]) << 24U);
    offset += 4U;
    return true;
}

bool put_string(std::vector<unsigned char>& out, const std::string& value) {
    if (value.size() > kMaxRecordBytes) return false;
    put_u32(out, static_cast<std::uint32_t>(value.size()));
    out.insert(out.end(), value.begin(), value.end());
    return true;
}

bool get_string(const std::vector<unsigned char>& bytes, std::size_t& offset,
                std::string& value) {
    std::uint32_t length = 0;
    if (!get_u32(bytes, offset, length) || length > kMaxRecordBytes ||
        offset > bytes.size() || bytes.size() - offset < length) return false;
    value.assign(reinterpret_cast<const char*>(bytes.data() + offset), length);
    offset += length;
    return true;
}

std::uint32_t crc32(const std::vector<unsigned char>& bytes) {
    std::uint32_t crc = 0xffffffffU;
    for (const auto byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            const std::uint32_t mask = 0U - (crc & 1U);
            crc = (crc >> 1U) ^ (0xedb88320U & mask);
        }
    }
    return ~crc;
}

bool encode(const JournalRecord& record, std::vector<unsigned char>& payload) {
    const auto& e = record.event;
    if (e.event_id.empty() || e.player_id.empty() || e.quest_id.empty() ||
        e.objective_id.empty() || e.evidence_id.empty() || e.evidence_sha256.empty() ||
        e.evidence_source_uri.empty() ||
        record.reward.xp < 0 || record.reward.item_quantity < 0 ||
        (record.reward.item_quantity > 0 && record.reward.item_id.empty())) return false;

    put_u32(payload, kRecordVersion);
    if (!put_string(payload, e.event_id) ||
        !put_string(payload, e.player_id) ||
        !put_string(payload, e.quest_id) ||
        !put_string(payload, e.objective_id) ||
        !put_string(payload, e.evidence_id) ||
        !put_string(payload, e.evidence_sha256) ||
        !put_string(payload, e.evidence_source_uri)) return false;
    put_u32(payload, static_cast<std::uint32_t>(record.reward.xp));
    if (!put_string(payload, record.reward.item_id)) return false;
    put_u32(payload, static_cast<std::uint32_t>(record.reward.item_quantity));
    return payload.size() <= kMaxRecordBytes;
}

StoreStatus decode(const std::vector<unsigned char>& payload, JournalRecord& record) {
    std::size_t offset = 0;
    std::uint32_t version = 0;
    if (!get_u32(payload, offset, version)) return StoreStatus::invalid_record;
    if (version != kRecordVersion) return StoreStatus::unsupported_record_version;

    auto& e = record.event;
    if (!get_string(payload, offset, e.event_id) ||
        !get_string(payload, offset, e.player_id) ||
        !get_string(payload, offset, e.quest_id) ||
        !get_string(payload, offset, e.objective_id) ||
        !get_string(payload, offset, e.evidence_id) ||
        !get_string(payload, offset, e.evidence_sha256) ||
        !get_string(payload, offset, e.evidence_source_uri)) return StoreStatus::invalid_record;

    std::uint32_t xp = 0;
    std::uint32_t quantity = 0;
    if (!get_u32(payload, offset, xp) ||
        !get_string(payload, offset, record.reward.item_id) ||
        !get_u32(payload, offset, quantity) || offset != payload.size()) {
        return StoreStatus::invalid_record;
    }
    const auto max_int = static_cast<std::uint32_t>(std::numeric_limits<int>::max());
    if (xp > max_int || quantity > max_int) return StoreStatus::invalid_record;
    record.reward.xp = static_cast<int>(xp);
    record.reward.item_quantity = static_cast<int>(quantity);
    if (e.event_id.empty() || e.player_id.empty() || e.quest_id.empty() ||
        e.objective_id.empty() || e.evidence_id.empty() || e.evidence_sha256.empty() ||
        e.evidence_source_uri.empty() || record.reward.xp < 0 || record.reward.item_quantity < 0 ||
        (record.reward.item_quantity > 0 && record.reward.item_id.empty())) {
        return StoreStatus::invalid_record;
    }
    return StoreStatus::ok;
}

JournalReadResult read_all_unlocked(const std::string& path) {
    JournalReadResult result;
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::ifstream probe(path);
        result.status = probe.good() ? StoreStatus::io_error : StoreStatus::not_found;
        return result;
    }

    const std::vector<unsigned char> bytes(
        (std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (input.bad()) {
        result.status = StoreStatus::io_error;
        return result;
    }
    if (bytes.size() < sizeof(kMagic)) {
        result.status = StoreStatus::invalid_header;
        return result;
    }
    for (std::size_t i = 0; i < sizeof(kMagic); ++i) {
        if (bytes[i] != static_cast<unsigned char>(kMagic[i])) {
            result.status = StoreStatus::invalid_header;
            return result;
        }
    }

    std::size_t offset = sizeof(kMagic);
    result.valid_bytes = offset;
    while (offset < bytes.size()) {
        std::uint32_t payload_size = 0;
        if (!get_u32(bytes, offset, payload_size)) {
            result.status = StoreStatus::truncated_record;
            return result;
        }
        if (payload_size == 0 || payload_size > kMaxRecordBytes) {
            result.status = StoreStatus::record_too_large;
            return result;
        }
        if (offset > bytes.size() || bytes.size() - offset < payload_size + 4ULL) {
            result.status = StoreStatus::truncated_record;
            return result;
        }

        std::vector<unsigned char> payload(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
            bytes.begin() + static_cast<std::ptrdiff_t>(offset + payload_size));
        offset += payload_size;
        std::uint32_t stored_crc = 0;
        if (!get_u32(bytes, offset, stored_crc)) {
            result.status = StoreStatus::truncated_record;
            return result;
        }
        if (stored_crc != crc32(payload)) {
            result.status = StoreStatus::checksum_mismatch;
            return result;
        }

        JournalRecord record;
        const auto decoded = decode(payload, record);
        if (decoded != StoreStatus::ok) {
            result.status = decoded;
            return result;
        }
        result.records.push_back(std::move(record));
        result.valid_bytes = offset;
    }
    result.status = StoreStatus::ok;
    return result;
}

} // namespace

FileEventStore::FileEventStore(std::string path) : path_(std::move(path)) {}

JournalReadResult FileEventStore::read_all() const {
    ScopedFileLock lock(path_, LOCK_SH);
    if (!lock.acquired()) {
        JournalReadResult result;
        result.status = StoreStatus::io_error;
        return result;
    }
    return read_all_unlocked(path_);
}

StoreStatus FileEventStore::append(const JournalRecord& record) {
    ScopedFileLock lock(path_, LOCK_EX);
    if (!lock.acquired()) return StoreStatus::io_error;

    const auto existing = read_all_unlocked(path_);
    if (existing.status != StoreStatus::ok && existing.status != StoreStatus::not_found) {
        return existing.status;
    }
    for (const auto& prior : existing.records) {
        if (prior.event.event_id == record.event.event_id) return StoreStatus::invalid_record;
    }

    std::vector<unsigned char> payload;
    if (!encode(record, payload)) return StoreStatus::invalid_record;

    std::vector<unsigned char> frame;
    put_u32(frame, static_cast<std::uint32_t>(payload.size()));
    frame.insert(frame.end(), payload.begin(), payload.end());
    put_u32(frame, crc32(payload));

    const bool creating = existing.status == StoreStatus::not_found;
    const int flags = O_WRONLY | O_APPEND | O_CLOEXEC |
        (creating ? (O_CREAT | O_EXCL) : 0);
    const int fd = ::open(path_.c_str(), flags, 0600);
    if (fd < 0) return StoreStatus::io_error;

    bool written = true;
    if (creating) {
        written = write_all(fd, reinterpret_cast<const unsigned char*>(kMagic),
                            sizeof(kMagic));
    }
    if (written) written = write_all(fd, frame.data(), frame.size());

    int sync_result = -1;
    if (written) {
        do {
            sync_result = ::fsync(fd);
        } while (sync_result != 0 && errno == EINTR);
    }
    const int close_result = ::close(fd);
    if (!written || sync_result != 0 || close_result != 0) return StoreStatus::io_error;
    if (creating && !sync_parent_directory(path_)) return StoreStatus::io_error;
    return StoreStatus::ok;
}

} // namespace ngl::world
