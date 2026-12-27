#include "ngl/world.hpp"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <utility>

namespace ngl::world {
namespace {

constexpr char kMagic[8] = {'N', 'G', 'L', 'W', 'A', 'L', '2', '\n'};
constexpr std::uint32_t kRecordVersion = 2;
constexpr std::uint32_t kMaxRecordBytes = 1024U * 1024U;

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

} // namespace

FileEventStore::FileEventStore(std::string path) : path_(std::move(path)) {}

JournalReadResult FileEventStore::read_all() const {
    JournalReadResult result;
    std::ifstream input(path_, std::ios::binary);
    if (!input) {
        std::ifstream probe(path_);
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

StoreStatus FileEventStore::append(const JournalRecord& record) {
    const auto existing = read_all();
    if (existing.status != StoreStatus::ok && existing.status != StoreStatus::not_found) {
        return existing.status;
    }
    for (const auto& prior : existing.records) {
        if (prior.event.event_id == record.event.event_id) return StoreStatus::invalid_record;
    }

    std::vector<unsigned char> payload;
    if (!encode(record, payload)) return StoreStatus::invalid_record;

    std::ofstream output(path_, std::ios::binary | std::ios::app);
    if (!output) return StoreStatus::io_error;
    if (existing.status == StoreStatus::not_found) {
        output.write(kMagic, static_cast<std::streamsize>(sizeof(kMagic)));
    }
    std::vector<unsigned char> frame;
    put_u32(frame, static_cast<std::uint32_t>(payload.size()));
    frame.insert(frame.end(), payload.begin(), payload.end());
    put_u32(frame, crc32(payload));
    output.write(reinterpret_cast<const char*>(frame.data()),
                 static_cast<std::streamsize>(frame.size()));
    output.flush();
    return output ? StoreStatus::ok : StoreStatus::io_error;
}

} // namespace ngl::world
