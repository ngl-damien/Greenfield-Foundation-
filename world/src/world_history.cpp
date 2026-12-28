#include "ngl/world_history.hpp"

#include <cerrno>
#include <cstdint>
#include <fstream>
#include <set>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace ngl::world {
namespace {

constexpr char kMagic[8] = {'N', 'G', 'L', 'C', 'H', 'R', '2', '\n'};
constexpr std::uint32_t kRecordVersion = 2;
constexpr std::uint32_t kMaxRecordBytes = 64U * 1024U;
constexpr std::uint32_t kMaxReferences = 32U;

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

bool has_nul(const std::string& value) {
    return value.find('\0') != std::string::npos;
}

bool valid_event(const WorldHistoryEvent& event) {
    const auto kind = static_cast<std::uint32_t>(event.kind);
    const auto provenance = static_cast<std::uint32_t>(event.declared_provenance);
    if (kind > static_cast<std::uint32_t>(WorldHistoryKind::objective_report_acknowledged) ||
        provenance > static_cast<std::uint32_t>(WorldHistoryProvenance::unknown) ||
        event.event_id.empty() || event.event_id.size() > 128U || has_nul(event.event_id) ||
        event.actor_id.empty() || event.actor_id.size() > 128U || has_nul(event.actor_id) ||
        event.subject_id.empty() || event.subject_id.size() > 256U || has_nul(event.subject_id) ||
        event.summary.empty() || event.summary.size() > 4096U || has_nul(event.summary) ||
        event.declared_at.empty() || event.declared_at.size() > 64U || has_nul(event.declared_at) ||
        event.related_event_ids.size() > kMaxReferences ||
        event.evidence_refs.size() > kMaxReferences) {
        return false;
    }

    std::set<std::string> related;
    for (const auto& id : event.related_event_ids) {
        if (id.empty() || id.size() > 128U || has_nul(id) || !related.insert(id).second) {
            return false;
        }
    }
    std::set<std::string> evidence;
    for (const auto& ref : event.evidence_refs) {
        if (ref.empty() || ref.size() > 2048U || has_nul(ref) || !evidence.insert(ref).second) {
            return false;
        }
    }
    return true;
}

bool same_event(const WorldHistoryEvent& a, const WorldHistoryEvent& b) {
    return a.event_id == b.event_id && a.actor_id == b.actor_id &&
           a.subject_id == b.subject_id && a.kind == b.kind &&
           a.summary == b.summary && a.related_event_ids == b.related_event_ids &&
           a.evidence_refs == b.evidence_refs && a.declared_at == b.declared_at &&
           a.declared_provenance == b.declared_provenance;
}

bool put_string(std::vector<unsigned char>& out, const std::string& value,
                std::size_t maximum) {
    if (value.size() > maximum || value.size() > kMaxRecordBytes) return false;
    put_u32(out, static_cast<std::uint32_t>(value.size()));
    out.insert(out.end(), value.begin(), value.end());
    return true;
}

bool get_string(const std::vector<unsigned char>& bytes, std::size_t& offset,
                std::string& value, std::size_t maximum) {
    std::uint32_t length = 0;
    if (!get_u32(bytes, offset, length) || length > maximum ||
        offset > bytes.size() || bytes.size() - offset < length) return false;
    value.assign(reinterpret_cast<const char*>(bytes.data() + offset), length);
    offset += length;
    return !has_nul(value);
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

bool encode(const WorldHistoryEvent& event, std::vector<unsigned char>& payload) {
    if (!valid_event(event)) return false;
    put_u32(payload, kRecordVersion);
    put_u32(payload, static_cast<std::uint32_t>(event.kind));
    put_u32(payload, static_cast<std::uint32_t>(event.declared_provenance));
    if (!put_string(payload, event.declared_at, 64U) ||
        !put_string(payload, event.event_id, 128U) ||
        !put_string(payload, event.actor_id, 128U) ||
        !put_string(payload, event.subject_id, 256U) ||
        !put_string(payload, event.summary, 4096U)) return false;

    put_u32(payload, static_cast<std::uint32_t>(event.related_event_ids.size()));
    for (const auto& id : event.related_event_ids) {
        if (!put_string(payload, id, 128U)) return false;
    }
    put_u32(payload, static_cast<std::uint32_t>(event.evidence_refs.size()));
    for (const auto& ref : event.evidence_refs) {
        if (!put_string(payload, ref, 2048U)) return false;
    }
    return payload.size() <= kMaxRecordBytes;
}

WorldHistoryStoreStatus decode(const std::vector<unsigned char>& payload,
                               WorldHistoryEvent& event) {
    std::size_t offset = 0;
    std::uint32_t version = 0;
    std::uint32_t kind = 0;
    std::uint32_t provenance = 0;
    if (!get_u32(payload, offset, version)) return WorldHistoryStoreStatus::invalid_record;
    if (version != kRecordVersion) return WorldHistoryStoreStatus::unsupported_record_version;
    if (!get_u32(payload, offset, kind) ||
        kind > static_cast<std::uint32_t>(WorldHistoryKind::objective_report_acknowledged) ||
        !get_u32(payload, offset, provenance) ||
        provenance > static_cast<std::uint32_t>(WorldHistoryProvenance::unknown)) {
        return WorldHistoryStoreStatus::invalid_record;
    }
    event.kind = static_cast<WorldHistoryKind>(kind);
    event.declared_provenance = static_cast<WorldHistoryProvenance>(provenance);
    if (!get_string(payload, offset, event.declared_at, 64U) ||
        !get_string(payload, offset, event.event_id, 128U) ||
        !get_string(payload, offset, event.actor_id, 128U) ||
        !get_string(payload, offset, event.subject_id, 256U) ||
        !get_string(payload, offset, event.summary, 4096U)) {
        return WorldHistoryStoreStatus::invalid_record;
    }

    std::uint32_t related_count = 0;
    if (!get_u32(payload, offset, related_count) || related_count > kMaxReferences) {
        return WorldHistoryStoreStatus::invalid_record;
    }
    for (std::uint32_t i = 0; i < related_count; ++i) {
        std::string id;
        if (!get_string(payload, offset, id, 128U)) return WorldHistoryStoreStatus::invalid_record;
        event.related_event_ids.push_back(std::move(id));
    }

    std::uint32_t evidence_count = 0;
    if (!get_u32(payload, offset, evidence_count) || evidence_count > kMaxReferences) {
        return WorldHistoryStoreStatus::invalid_record;
    }
    for (std::uint32_t i = 0; i < evidence_count; ++i) {
        std::string ref;
        if (!get_string(payload, offset, ref, 2048U)) return WorldHistoryStoreStatus::invalid_record;
        event.evidence_refs.push_back(std::move(ref));
    }
    if (offset != payload.size() || !valid_event(event)) {
        return WorldHistoryStoreStatus::invalid_record;
    }
    return WorldHistoryStoreStatus::ok;
}

WorldHistoryReadResult scan_unlocked(const std::string& path) {
    WorldHistoryReadResult result;
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        struct stat info {};
        errno = 0;
        result.status = (::stat(path.c_str(), &info) == 0 || errno != ENOENT)
            ? WorldHistoryStoreStatus::io_error : WorldHistoryStoreStatus::not_found;
        return result;
    }

    unsigned char magic[sizeof(kMagic)]{};
    input.read(reinterpret_cast<char*>(magic), static_cast<std::streamsize>(sizeof(magic)));
    if (input.gcount() != static_cast<std::streamsize>(sizeof(magic))) {
        result.status = input.bad() ? WorldHistoryStoreStatus::io_error
                                   : WorldHistoryStoreStatus::invalid_header;
        return result;
    }
    for (std::size_t i = 0; i < sizeof(kMagic); ++i) {
        if (magic[i] != static_cast<unsigned char>(kMagic[i])) {
            result.status = WorldHistoryStoreStatus::invalid_header;
            return result;
        }
    }

    std::set<std::string> event_ids;
    std::vector<WorldHistoryEvent> parsed_records;
    for (;;) {
        unsigned char length_bytes[4]{};
        input.read(reinterpret_cast<char*>(length_bytes), sizeof(length_bytes));
        const auto length_read = input.gcount();
        if (length_read == 0 && input.eof() && !input.bad()) break;
        if (length_read != static_cast<std::streamsize>(sizeof(length_bytes))) {
            result.status = input.bad() ? WorldHistoryStoreStatus::io_error
                                       : WorldHistoryStoreStatus::truncated_record;
            return result;
        }
        const std::uint32_t payload_size =
            static_cast<std::uint32_t>(length_bytes[0]) |
            (static_cast<std::uint32_t>(length_bytes[1]) << 8U) |
            (static_cast<std::uint32_t>(length_bytes[2]) << 16U) |
            (static_cast<std::uint32_t>(length_bytes[3]) << 24U);
        if (payload_size == 0 || payload_size > kMaxRecordBytes) {
            result.status = WorldHistoryStoreStatus::record_too_large;
            return result;
        }

        std::vector<unsigned char> payload(payload_size);
        input.read(reinterpret_cast<char*>(payload.data()),
                   static_cast<std::streamsize>(payload.size()));
        if (input.gcount() != static_cast<std::streamsize>(payload.size())) {
            result.status = input.bad() ? WorldHistoryStoreStatus::io_error
                                       : WorldHistoryStoreStatus::truncated_record;
            return result;
        }

        unsigned char checksum_bytes[4]{};
        input.read(reinterpret_cast<char*>(checksum_bytes), sizeof(checksum_bytes));
        if (input.gcount() != static_cast<std::streamsize>(sizeof(checksum_bytes))) {
            result.status = input.bad() ? WorldHistoryStoreStatus::io_error
                                       : WorldHistoryStoreStatus::truncated_record;
            return result;
        }
        const std::uint32_t stored_crc =
            static_cast<std::uint32_t>(checksum_bytes[0]) |
            (static_cast<std::uint32_t>(checksum_bytes[1]) << 8U) |
            (static_cast<std::uint32_t>(checksum_bytes[2]) << 16U) |
            (static_cast<std::uint32_t>(checksum_bytes[3]) << 24U);
        if (stored_crc != crc32(payload)) {
            result.status = WorldHistoryStoreStatus::checksum_mismatch;
            return result;
        }

        WorldHistoryEvent event;
        const auto decoded = decode(payload, event);
        if (decoded != WorldHistoryStoreStatus::ok) {
            result.status = decoded;
            return result;
        }
        if (!event_ids.insert(event.event_id).second) {
            result.status = WorldHistoryStoreStatus::invalid_record;
            return result;
        }
        parsed_records.push_back(std::move(event));
    }

    result.status = input.bad() ? WorldHistoryStoreStatus::io_error
                               : WorldHistoryStoreStatus::ok;
    if (result.status == WorldHistoryStoreStatus::ok) {
        result.records = std::move(parsed_records);
    }
    return result;
}

} // namespace

FileWorldHistoryStore::FileWorldHistoryStore(std::string path) : path_(std::move(path)) {}

WorldHistoryReadResult FileWorldHistoryStore::read_all() const {
    ScopedFileLock lock(path_, LOCK_SH);
    if (!lock.acquired()) {
        WorldHistoryReadResult result;
        result.status = WorldHistoryStoreStatus::io_error;
        return result;
    }
    return scan_unlocked(path_);
}

WorldHistoryStoreAppendStatus FileWorldHistoryStore::append(const WorldHistoryEvent& event) {
    std::vector<unsigned char> payload;
    if (!encode(event, payload)) return WorldHistoryStoreAppendStatus::invalid_record;

    ScopedFileLock lock(path_, LOCK_EX);
    if (!lock.acquired()) return WorldHistoryStoreAppendStatus::io_error;

    const auto existing = scan_unlocked(path_);
    if (existing.status != WorldHistoryStoreStatus::ok &&
        existing.status != WorldHistoryStoreStatus::not_found) {
        return WorldHistoryStoreAppendStatus::io_error;
    }
    for (const auto& prior : existing.records) {
        if (prior.event_id == event.event_id) {
            return same_event(prior, event)
                ? WorldHistoryStoreAppendStatus::replayed
                : WorldHistoryStoreAppendStatus::event_id_conflict;
        }
    }

    std::vector<unsigned char> frame;
    put_u32(frame, static_cast<std::uint32_t>(payload.size()));
    frame.insert(frame.end(), payload.begin(), payload.end());
    put_u32(frame, crc32(payload));

    const int fd = ::open(path_.c_str(), O_CREAT | O_WRONLY | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0) return WorldHistoryStoreAppendStatus::io_error;
    struct stat info {};
    bool ok = ::fstat(fd, &info) == 0;
    const bool first_creation = existing.status == WorldHistoryStoreStatus::not_found;
    if (ok && info.st_size == 0) {
        ok = first_creation && write_all(fd, reinterpret_cast<const unsigned char*>(kMagic),
                                         sizeof(kMagic));
    }
    if (ok) ok = write_all(fd, frame.data(), frame.size());
    if (ok) {
        int result;
        do {
            result = ::fsync(fd);
        } while (result != 0 && errno == EINTR);
        ok = result == 0;
    }
    const int close_result = ::close(fd);
    if (close_result != 0) ok = false;
    if (ok && first_creation) ok = sync_parent_directory(path_);
    return ok ? WorldHistoryStoreAppendStatus::appended
              : WorldHistoryStoreAppendStatus::io_error;
}

WorldChronicle::WorldChronicle(WorldHistoryStore* store) : store_(store) {
    restore_status_ = restore();
}

WorldHistoryStoreStatus WorldChronicle::restore() {
    records_.clear();
    by_event_id_.clear();
    if (!store_) return WorldHistoryStoreStatus::ok;

    const auto loaded = store_->read_all();
    if (loaded.status == WorldHistoryStoreStatus::not_found) return WorldHistoryStoreStatus::ok;
    if (loaded.status != WorldHistoryStoreStatus::ok) return loaded.status;

    for (const auto& event : loaded.records) {
        if (!valid_event(event) || by_event_id_.count(event.event_id)) {
            records_.clear();
            by_event_id_.clear();
            return WorldHistoryStoreStatus::invalid_record;
        }
        by_event_id_.emplace(event.event_id, event);
        records_.push_back(event);
    }
    return WorldHistoryStoreStatus::ok;
}

WorldChronicleAppendStatus WorldChronicle::append(const WorldHistoryEvent& event) {
    if (restore_status_ != WorldHistoryStoreStatus::ok) {
        return WorldChronicleAppendStatus::storage_error;
    }
    if (!valid_event(event)) return WorldChronicleAppendStatus::invalid_event;

    const auto existing = by_event_id_.find(event.event_id);
    if (existing != by_event_id_.end()) {
        return same_event(existing->second, event)
            ? WorldChronicleAppendStatus::replayed
            : WorldChronicleAppendStatus::event_id_conflict;
    }

    if (store_) {
        const auto stored = store_->append(event);
        if (stored == WorldHistoryStoreAppendStatus::replayed) {
            restore_status_ = restore();
            return restore_status_ == WorldHistoryStoreStatus::ok
                ? WorldChronicleAppendStatus::replayed
                : WorldChronicleAppendStatus::storage_error;
        }
        if (stored == WorldHistoryStoreAppendStatus::event_id_conflict) {
            return WorldChronicleAppendStatus::event_id_conflict;
        }
        if (stored == WorldHistoryStoreAppendStatus::invalid_record) {
            return WorldChronicleAppendStatus::invalid_event;
        }
        if (stored != WorldHistoryStoreAppendStatus::appended) {
            restore_status_ = WorldHistoryStoreStatus::io_error;
            return WorldChronicleAppendStatus::storage_error;
        }
    }

    records_.push_back(event);
    by_event_id_.emplace(event.event_id, event);
    return WorldChronicleAppendStatus::accepted;
}

} // namespace ngl::world
