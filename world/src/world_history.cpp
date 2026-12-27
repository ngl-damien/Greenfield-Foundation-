#include "ngl/world.hpp"

#include <cerrno>
#include <cstdint>
#include <fstream>
#include <fcntl.h>
#include <limits>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace ngl::world {
namespace {

constexpr char kHistoryMagic[8] = {'N', 'G', 'L', 'H', 'S', 'T', '1', '\n'};
constexpr std::uint32_t kHistoryVersion = 1;
constexpr std::uint32_t kMaxHistoryFrame = 256U * 1024U;
constexpr std::uint32_t kMaxHistoryField = 16U * 1024U;
constexpr std::uint32_t kMaxHistoryRefs = 64U;

class HistoryLock {
public:
    explicit HistoryLock(const std::string& path, int mode) {
        fd_ = ::open((path + ".lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (fd_ < 0) return;
        while (::flock(fd_, mode) != 0) {
            if (errno == EINTR) continue;
            ::close(fd_);
            fd_ = -1;
            return;
        }
    }
    ~HistoryLock() {
        if (fd_ >= 0) {
            ::flock(fd_, LOCK_UN);
            ::close(fd_);
        }
    }
    bool acquired() const noexcept { return fd_ >= 0; }
    HistoryLock(const HistoryLock&) = delete;
    HistoryLock& operator=(const HistoryLock&) = delete;
private:
    int fd_ = -1;
};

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
    if (value.size() > kMaxHistoryField) return false;
    put_u32(out, static_cast<std::uint32_t>(value.size()));
    out.insert(out.end(), value.begin(), value.end());
    return true;
}

bool get_string(const std::vector<unsigned char>& bytes, std::size_t& offset,
                std::string& value) {
    std::uint32_t length = 0;
    if (!get_u32(bytes, offset, length) || length > kMaxHistoryField ||
        offset > bytes.size() || bytes.size() - offset < length) return false;
    value.assign(reinterpret_cast<const char*>(bytes.data() + offset), length);
    offset += length;
    return true;
}

std::uint32_t history_crc32(const std::vector<unsigned char>& bytes) {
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

bool valid_kind(WorldHistoryKind kind) {
    switch (kind) {
        case WorldHistoryKind::proposal:
        case WorldHistoryKind::dissent:
        case WorldHistoryKind::contradiction:
        case WorldHistoryKind::rejected_claim:
        case WorldHistoryKind::experiment_failure:
        case WorldHistoryKind::action_cancelled:
            return true;
    }
    return false;
}

bool valid_record(const WorldHistoryRecord& record) {
    if (record.record_id.empty() || record.actor_id.empty() ||
        record.subject.empty() || record.summary.empty() ||
        !valid_kind(record.kind) ||
        record.related_event_ids.size() > kMaxHistoryRefs ||
        record.evidence_refs.size() > kMaxHistoryRefs) return false;
    for (const auto& value : record.related_event_ids) if (value.empty()) return false;
    for (const auto& value : record.evidence_refs) if (value.empty()) return false;
    return true;
}

bool same_record(const WorldHistoryRecord& a, const WorldHistoryRecord& b) {
    return a.record_id == b.record_id && a.kind == b.kind &&
        a.actor_id == b.actor_id && a.subject == b.subject &&
        a.summary == b.summary && a.reported_at == b.reported_at &&
        a.related_event_ids == b.related_event_ids &&
        a.evidence_refs == b.evidence_refs &&
        a.authority_ref == b.authority_ref;
}

bool encode_history(const WorldHistoryRecord& record, std::vector<unsigned char>& payload) {
    if (!valid_record(record)) return false;
    put_u32(payload, kHistoryVersion);
    put_u32(payload, static_cast<std::uint32_t>(record.kind));
    if (!put_string(payload, record.record_id) ||
        !put_string(payload, record.actor_id) ||
        !put_string(payload, record.subject) ||
        !put_string(payload, record.summary) ||
        !put_string(payload, record.reported_at) ||
        !put_string(payload, record.authority_ref)) return false;
    put_u32(payload, static_cast<std::uint32_t>(record.related_event_ids.size()));
    for (const auto& value : record.related_event_ids) if (!put_string(payload, value)) return false;
    put_u32(payload, static_cast<std::uint32_t>(record.evidence_refs.size()));
    for (const auto& value : record.evidence_refs) if (!put_string(payload, value)) return false;
    return payload.size() <= kMaxHistoryFrame;
}

bool decode_history(const std::vector<unsigned char>& payload, WorldHistoryRecord& record) {
    std::size_t offset = 0;
    std::uint32_t version = 0, kind = 0, count = 0;
    if (!get_u32(payload, offset, version) || version != kHistoryVersion ||
        !get_u32(payload, offset, kind)) return false;
    record.kind = static_cast<WorldHistoryKind>(kind);
    if (!get_string(payload, offset, record.record_id) ||
        !get_string(payload, offset, record.actor_id) ||
        !get_string(payload, offset, record.subject) ||
        !get_string(payload, offset, record.summary) ||
        !get_string(payload, offset, record.reported_at) ||
        !get_string(payload, offset, record.authority_ref) ||
        !get_u32(payload, offset, count) || count > kMaxHistoryRefs) return false;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string value;
        if (!get_string(payload, offset, value)) return false;
        record.related_event_ids.push_back(std::move(value));
    }
    if (!get_u32(payload, offset, count) || count > kMaxHistoryRefs) return false;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string value;
        if (!get_string(payload, offset, value)) return false;
        record.evidence_refs.push_back(std::move(value));
    }
    return offset == payload.size() && valid_record(record);
}

bool write_all(int fd, const unsigned char* data, std::size_t size) {
    std::size_t offset = 0;
    while (offset < size) {
        const auto written = ::write(fd, data + offset, size - offset);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return false;
        offset += static_cast<std::size_t>(written);
    }
    return true;
}

bool sync_parent(const std::string& path) {
    const auto slash = path.find_last_of('/');
    const std::string directory = slash == std::string::npos
        ? "." : (slash == 0 ? "/" : path.substr(0, slash));
    const int fd = ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return false;
    int result;
    do { result = ::fsync(fd); } while (result != 0 && errno == EINTR);
    const int close_result = ::close(fd);
    return result == 0 && close_result == 0;
}

WorldHistoryReadResult read_history_unlocked(const std::string& path) {
    WorldHistoryReadResult result;
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        struct stat info {};
        result.status = (::stat(path.c_str(), &info) == 0 || errno != ENOENT)
            ? WorldHistoryStatus::io_error : WorldHistoryStatus::not_found;
        return result;
    }
    unsigned char magic[sizeof(kHistoryMagic)]{};
    input.read(reinterpret_cast<char*>(magic), sizeof(magic));
    if (input.gcount() != static_cast<std::streamsize>(sizeof(magic))) {
        result.status = WorldHistoryStatus::invalid_header;
        return result;
    }
    for (std::size_t i = 0; i < sizeof(kHistoryMagic); ++i) {
        if (magic[i] != static_cast<unsigned char>(kHistoryMagic[i])) {
            result.status = WorldHistoryStatus::invalid_header;
            return result;
        }
    }
    std::vector<WorldHistoryRecord> parsed_records;
    for (;;) {
        unsigned char length_bytes[4]{};
        input.read(reinterpret_cast<char*>(length_bytes), sizeof(length_bytes));
        const auto count = input.gcount();
        if (count == 0 && input.eof() && !input.bad()) break;
        if (count != static_cast<std::streamsize>(sizeof(length_bytes))) {
            result.status = WorldHistoryStatus::truncated_record;
            return result;
        }
        const std::uint32_t size =
            static_cast<std::uint32_t>(length_bytes[0]) |
            (static_cast<std::uint32_t>(length_bytes[1]) << 8U) |
            (static_cast<std::uint32_t>(length_bytes[2]) << 16U) |
            (static_cast<std::uint32_t>(length_bytes[3]) << 24U);
        if (size == 0 || size > kMaxHistoryFrame) {
            result.status = WorldHistoryStatus::record_too_large;
            return result;
        }
        std::vector<unsigned char> payload(size);
        input.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(size));
        if (input.gcount() != static_cast<std::streamsize>(size)) {
            result.status = WorldHistoryStatus::truncated_record;
            return result;
        }
        unsigned char checksum[4]{};
        input.read(reinterpret_cast<char*>(checksum), sizeof(checksum));
        if (input.gcount() != static_cast<std::streamsize>(sizeof(checksum))) {
            result.status = WorldHistoryStatus::truncated_record;
            return result;
        }
        const std::uint32_t stored =
            static_cast<std::uint32_t>(checksum[0]) |
            (static_cast<std::uint32_t>(checksum[1]) << 8U) |
            (static_cast<std::uint32_t>(checksum[2]) << 16U) |
            (static_cast<std::uint32_t>(checksum[3]) << 24U);
        if (stored != history_crc32(payload)) {
            result.status = WorldHistoryStatus::checksum_mismatch;
            return result;
        }
        WorldHistoryRecord record;
        if (!decode_history(payload, record)) {
            result.status = WorldHistoryStatus::invalid_record;
            return result;
        }
        parsed_records.push_back(std::move(record));
    }
    result.status = input.bad() ? WorldHistoryStatus::io_error : WorldHistoryStatus::ok;
    if (result.status == WorldHistoryStatus::ok) {
        result.records = std::move(parsed_records);
    }
    return result;
}

} // namespace

FileWorldHistoryStore::FileWorldHistoryStore(std::string path) : path_(std::move(path)) {}

WorldHistoryReadResult FileWorldHistoryStore::read_all() const {
    HistoryLock lock(path_, LOCK_SH);
    if (!lock.acquired()) return {WorldHistoryStatus::io_error, {}};
    return read_history_unlocked(path_);
}

WorldHistoryStatus FileWorldHistoryStore::append(const WorldHistoryRecord& record) {
    std::vector<unsigned char> payload;
    if (!encode_history(record, payload)) return WorldHistoryStatus::invalid_record;
    HistoryLock lock(path_, LOCK_EX);
    if (!lock.acquired()) return WorldHistoryStatus::io_error;
    const auto current = read_history_unlocked(path_);
    if (current.status != WorldHistoryStatus::ok &&
        current.status != WorldHistoryStatus::not_found) return current.status;
    for (const auto& prior : current.records) {
        if (prior.record_id != record.record_id) continue;
        return same_record(prior, record) ? WorldHistoryStatus::replayed
                                          : WorldHistoryStatus::record_id_conflict;
    }

    std::vector<unsigned char> frame;
    put_u32(frame, static_cast<std::uint32_t>(payload.size()));
    frame.insert(frame.end(), payload.begin(), payload.end());
    put_u32(frame, history_crc32(payload));
    const bool creating = current.status == WorldHistoryStatus::not_found;
    const int fd = ::open(path_.c_str(), O_CREAT | O_WRONLY | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0) return WorldHistoryStatus::io_error;
    bool ok = true;
    if (creating) ok = write_all(fd, reinterpret_cast<const unsigned char*>(kHistoryMagic),
                                sizeof(kHistoryMagic));
    if (ok) ok = write_all(fd, frame.data(), frame.size());
    if (ok) {
        int result;
        do { result = ::fsync(fd); } while (result != 0 && errno == EINTR);
        ok = result == 0;
    }
    const int close_result = ::close(fd);
    if (close_result != 0) ok = false;
    if (ok && creating) ok = sync_parent(path_);
    return ok ? WorldHistoryStatus::ok : WorldHistoryStatus::io_error;
}

} // namespace ngl::world
