#include "ngl/world.hpp"

#include <cstdio>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#if defined(__unix__) || defined(__APPLE__) || defined(__ANDROID__)
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace ngl::world;

static void require(bool condition, const char* message);

static void put_u32(std::vector<unsigned char>& out, std::uint32_t value) {
    out.push_back(static_cast<unsigned char>(value & 0xffU));
    out.push_back(static_cast<unsigned char>((value >> 8U) & 0xffU));
    out.push_back(static_cast<unsigned char>((value >> 16U) & 0xffU));
    out.push_back(static_cast<unsigned char>((value >> 24U) & 0xffU));
}

static void put_string(std::vector<unsigned char>& out, const std::string& value) {
    put_u32(out, static_cast<std::uint32_t>(value.size()));
    out.insert(out.end(), value.begin(), value.end());
}

static std::uint32_t test_crc32(const std::vector<unsigned char>& bytes) {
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

static void write_overflow_journal(const std::string& path) {
    std::vector<unsigned char> payload;
    put_u32(payload, 2U);
    put_string(payload, "overflow-event");
    put_string(payload, "player-1");
    put_string(payload, "evidence-archive");
    put_string(payload, "index-artifact");
    put_string(payload, "overflow-evidence");
    put_string(payload, "sha256:overflow");
    put_string(payload, "https://evidence.invalid/overflow");
    put_u32(payload, 0xffffffffU);
    put_string(payload, "archive-token");
    put_u32(payload, 1U);
    std::vector<unsigned char> frame;
    put_u32(frame, static_cast<std::uint32_t>(payload.size()));
    frame.insert(frame.end(), payload.begin(), payload.end());
    put_u32(frame, test_crc32(payload));
    std::ofstream output(path, std::ios::binary);
    const char magic[8] = {'N', 'G', 'L', 'W', 'A', 'L', '2', '\n'};
    output.write(magic, sizeof(magic));
    output.write(reinterpret_cast<const char*>(frame.data()),
                 static_cast<std::streamsize>(frame.size()));
    require(static_cast<bool>(output), "overflow journal fixture written");
}

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static QuestCatalog make_catalog() {
    QuestCatalog catalog;
    require(catalog.add({"evidence-archive", {
        {"index-artifact", {25, "archive-token", 1}},
        {"cross-check-source", {40, "verified-seal", 1}}
    }}), "catalog definition rejected");
    return catalog;
}

static EvidenceCandidate candidate(const std::string& id, const std::string& scope) {
    return {id, "player-1", scope, "sha256:artifact-" + id, "https://evidence.invalid/" + id};
}

int main() {
    const auto catalog = make_catalog();
    EvidenceVerifier verifier([](const EvidenceCandidate& item, const std::string& expected_scope) {
        return item.source_uri.rfind("https://evidence.invalid/", 0) == 0 &&
               item.scope_id == expected_scope && item.artifact_sha256.rfind("sha256:", 0) == 0;
    });
    EventLedger ledger(catalog);

    // An unverified claim cannot produce a VerifiedEvidence capability or XP.
    EvidenceVerifier reject_all([](const EvidenceCandidate&, const std::string&) { return false; });
    require(!reject_all.verify(candidate("no-proof", "evidence-archive/index-artifact"),
                               "player-1", "evidence-archive/index-artifact"), "reject unverified evidence");
    require(ledger.project("player-1").xp == 0, "unverified evidence awards no XP");

    const auto proof1 = verifier.verify(candidate("artifact-1", "evidence-archive/index-artifact"),
                                        "player-1", "evidence-archive/index-artifact");
    require(proof1.has_value(), "first evidence receipt is valid");
    const ActivityEvent first{"event-1", "player-1", "evidence-archive", "index-artifact",
                              proof1->evidence_id(), proof1->artifact_sha256(), proof1->source_uri()};
    require(ledger.append(first, *proof1) == AppendStatus::accepted, "first event accepted");
    require(ledger.append(first, *proof1) == AppendStatus::replayed, "same event replay is idempotent");
    require(ledger.size() == 1, "replay does not duplicate ledger entry");
    auto projection = ledger.project("player-1");
    require(projection.xp == 25, "catalog reward determines XP");
    require(projection.inventory.at("archive-token") == 1, "catalog reward determines inventory");
    require(ledger.evidence_linked_activity("player-1").quest_ids().count("evidence-archive") == 1,
            "only an accepted ledger event creates evidence-linked quest activity");
    require(projection.completed_quests.empty(), "quest remains incomplete until all objectives");

    // Reusing an event ID with different content is a conflict, not an update.
    auto conflict = first;
    conflict.objective_id = "cross-check-source";
    require(ledger.append(conflict, *proof1) == AppendStatus::event_id_conflict,
            "event ID reuse with changed content is rejected");

    // Evidence for a different objective cannot authorize this event.
    auto mismatch = first;
    mismatch.event_id = "event-mismatch";
    mismatch.objective_id = "cross-check-source";
    require(ledger.append(mismatch, *proof1) == AppendStatus::evidence_mismatch,
            "evidence scope mismatch is rejected");

    // A second event cannot award the same objective twice.
    const auto proof1b = verifier.verify(candidate("artifact-1b", "evidence-archive/index-artifact"),
                                         "player-1", "evidence-archive/index-artifact");
    require(proof1b.has_value(), "second receipt for same objective is valid");
    auto duplicate_objective = first;
    duplicate_objective.event_id = "event-duplicate-objective";
    duplicate_objective.evidence_id = proof1b->evidence_id();
    duplicate_objective.evidence_sha256 = proof1b->artifact_sha256();
    duplicate_objective.evidence_source_uri = proof1b->source_uri();
    require(ledger.append(duplicate_objective, *proof1b) == AppendStatus::objective_already_completed,
            "completed objective cannot award twice");

    const auto proof2 = verifier.verify(candidate("artifact-2", "evidence-archive/cross-check-source"),
                                        "player-1", "evidence-archive/cross-check-source");
    require(proof2.has_value(), "second objective evidence receipt is valid");
    const ActivityEvent second{"event-2", "player-1", "evidence-archive", "cross-check-source",
                               proof2->evidence_id(), proof2->artifact_sha256(), proof2->source_uri()};
    require(ledger.append(second, *proof2) == AppendStatus::accepted, "second objective accepted");
    projection = ledger.project("player-1");
    require(projection.xp == 65, "XP is the sum of accepted catalog rewards");
    require(projection.inventory.at("archive-token") == 1, "first item reward remains");
    require(projection.inventory.at("verified-seal") == 1, "second item reward is projected");
    require(projection.completed_quests.count("evidence-archive") == 1, "all objectives complete the quest");
    require(ledger.project("another-player").xp == 0, "player projection is scoped to player");

    // Durable journal: accepted events and their catalog rewards survive process restart.
    const std::string journal_path = "ngl-world-runtime-test.wal";
    std::remove(journal_path.c_str());
    {
        FileEventStore store(journal_path);
        EventLedger persistent(catalog, &store, &verifier);
        require(persistent.restore_status() == StoreStatus::ok, "new journal starts empty");
        require(persistent.append(first, *proof1) == AppendStatus::accepted,
                "first journal event is accepted");
        require(persistent.append(second, *proof2) == AppendStatus::accepted,
                "second journal event is accepted");
        require(store.append({first, {25, "archive-token", 1}}) == StoreStatus::invalid_record,
                "store-level streaming scan rejects an event ID already in the journal");
        require(persistent.project("player-1").xp == 65, "journal-backed projection is correct");
    }
    {
        FileEventStore reopened_store(journal_path);
        EventLedger recovered(catalog, &reopened_store, &verifier);
        require(recovered.restore_status() == StoreStatus::ok, "journal reopens cleanly");
        require(recovered.size() == 2, "both accepted events recover");
        const auto recovered_projection = recovered.project("player-1");
        require(recovered_projection.xp == 65, "XP survives restart");
        require(recovered_projection.inventory.at("archive-token") == 1,
                "inventory survives restart");
        require(recovered_projection.completed_quests.count("evidence-archive") == 1,
                "quest completion survives restart");
        require(recovered.append(first, *proof1) == AppendStatus::replayed,
                "recovered event ID remains idempotent");
        require(recovered.size() == 2, "replay after restart adds no event");
    }

    // Restoring a non-empty journal without a verifier fails closed.
    {
        FileEventStore no_verifier_store(journal_path);
        EventLedger no_verifier(catalog, &no_verifier_store);
        require(no_verifier.restore_status() == StoreStatus::evidence_verifier_unavailable,
                "restoration without an evidence verifier is unavailable");
        require(no_verifier.size() == 0 && no_verifier.project("player-1").xp == 0,
                "journal without verifier exposes no progression");
    }

    // A forged record with a valid CRC still cannot restore if the evidence policy rejects it.
    {
        const std::string forged_path = "ngl-world-runtime-forged-test.wal";
        std::remove(forged_path.c_str());
        FileEventStore forged_store(forged_path);
        auto forged_event = first;
        forged_event.evidence_source_uri = "https://attacker.invalid/forged";
        require(forged_store.append({forged_event, {25, "archive-token", 1}}) == StoreStatus::ok,
                "forged-but-well-formed journal frame is written with a valid CRC");
        EventLedger forged_recovery(catalog, &forged_store, &verifier);
        require(forged_recovery.restore_status() == StoreStatus::evidence_verification_failed,
                "restoration re-runs the evidence policy and rejects the forged source");
        require(forged_recovery.size() == 0 && forged_recovery.project("player-1").xp == 0,
                "forged CRC-valid record cannot award restored progression");
        std::remove(forged_path.c_str());
    }

    // A uint32 reward larger than int must be rejected before implementation-defined narrowing.
    {
        const std::string overflow_path = "ngl-world-runtime-overflow-test.wal";
        write_overflow_journal(overflow_path);
        FileEventStore overflow_store(overflow_path);
        require(overflow_store.read_all().status == StoreStatus::invalid_record,
                "out-of-range reward integer is rejected");
        std::remove(overflow_path.c_str());
    }

    // Streaming scans handle journals larger than the per-record bound while
    // retaining every decoded event in append order.
    {
        const std::string large_path = "ngl-world-runtime-large-test.wal";
        std::remove(large_path.c_str());
        std::remove((large_path + ".lock").c_str());
        FileEventStore large_store(large_path);
        const std::string large_uri = "https://evidence.invalid/" + std::string(64U * 1024U, 'x');
        constexpr int record_count = 24;
        for (int i = 0; i < record_count; ++i) {
            const std::string suffix = std::to_string(i);
            const JournalRecord record{
                {"large-event-" + suffix, "large-player-" + suffix,
                 "evidence-archive", "index-artifact", "large-evidence-" + suffix,
                 "sha256:large-" + suffix, large_uri},
                {25, "archive-token", 1}
            };
            require(large_store.append(record) == StoreStatus::ok,
                    "large multi-frame journal append succeeds");
        }
        const auto large_read = large_store.read_all();
        require(large_read.status == StoreStatus::ok &&
                    large_read.records.size() == record_count,
                "streaming recovery reads every record from a multi-megabyte journal");
        require(large_read.records.front().event.event_id == "large-event-0" &&
                    large_read.records.back().event.event_id == "large-event-23",
                "streaming recovery preserves append order");
        std::remove(large_path.c_str());
        std::remove((large_path + ".lock").c_str());
    }

    // A torn trailing frame is detected; no partial projection is exposed or appended to.
    {
        std::ofstream damaged(journal_path, std::ios::binary | std::ios::app);
        damaged.put('\x01');
        damaged.flush();
        require(static_cast<bool>(damaged), "test corruption marker written");
    }
    {
        FileEventStore damaged_store(journal_path);
        const auto read = damaged_store.read_all();
        require(read.status == StoreStatus::truncated_record, "torn journal tail is detected");
        require(read.records.size() == 2, "valid prefix is identified for diagnosis");
        EventLedger fail_closed(catalog, &damaged_store);
        require(fail_closed.restore_status() == StoreStatus::truncated_record,
                "ledger refuses a journal with a torn tail");
        require(fail_closed.size() == 0, "corrupt journal exposes no partial canonical state");
        require(fail_closed.project("player-1").xp == 0,
                "corrupt journal cannot award recovered XP");
        require(fail_closed.append(first, *proof1) == AppendStatus::storage_error,
                "writes fail closed while journal is damaged");
    }
    std::remove(journal_path.c_str());
    std::remove((journal_path + ".lock").c_str());

#if defined(__unix__) || defined(__APPLE__) || defined(__ANDROID__)
    // Independent processes append to one journal simultaneously. A stable
    // sidecar lock must serialize complete frames so no record is lost/corrupted.
    {
        const std::string concurrent_path = "ngl-world-runtime-concurrent-test.wal";
        std::remove(concurrent_path.c_str());
        std::remove((concurrent_path + ".lock").c_str());
        constexpr int process_count = 8;
        int gate[2];
        require(::pipe(gate) == 0, "concurrent append start gate created");
        std::vector<pid_t> children;
        for (int i = 0; i < process_count; ++i) {
            const pid_t child = ::fork();
            require(child >= 0, "concurrent append worker forked");
            if (child == 0) {
                ::close(gate[1]);
                char signal = 0;
                if (::read(gate[0], &signal, 1) != 1) ::_exit(10);
                ::close(gate[0]);
                FileEventStore child_store(concurrent_path);
                const std::string suffix = std::to_string(i);
                const JournalRecord record{
                    {"concurrent-event-" + suffix, "player-" + suffix,
                     "evidence-archive", "index-artifact", "concurrent-evidence-" + suffix,
                     "sha256:concurrent-" + suffix, "https://evidence.invalid/concurrent-" + suffix},
                    {25, "archive-token", 1}
                };
                ::_exit(child_store.append(record) == StoreStatus::ok ? 0 : 11);
            }
            children.push_back(child);
        }
        ::close(gate[0]);
        const std::string signals(static_cast<std::size_t>(process_count), 'G');
        require(::write(gate[1], signals.data(), signals.size()) ==
                    static_cast<ssize_t>(signals.size()),
                "concurrent append workers released together");
        ::close(gate[1]);
        for (const auto child : children) {
            int status = 0;
            require(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
                        WEXITSTATUS(status) == 0,
                    "concurrent unique append completed successfully");
        }
        FileEventStore concurrent_store(concurrent_path);
        const auto concurrent_read = concurrent_store.read_all();
        require(concurrent_read.status == StoreStatus::ok &&
                    concurrent_read.records.size() == process_count,
                "all concurrent appends are present as complete journal records");
        std::remove(concurrent_path.c_str());
        std::remove((concurrent_path + ".lock").c_str());
    }

    // The same event ID raced by independent processes may be accepted only
    // once; later writers must observe the retained ID under the exclusive lock.
    {
        const std::string duplicate_path = "ngl-world-runtime-concurrent-duplicate-test.wal";
        std::remove(duplicate_path.c_str());
        std::remove((duplicate_path + ".lock").c_str());
        constexpr int process_count = 8;
        int gate[2];
        require(::pipe(gate) == 0, "duplicate append start gate created");
        std::vector<pid_t> children;
        for (int i = 0; i < process_count; ++i) {
            const pid_t child = ::fork();
            require(child >= 0, "duplicate append worker forked");
            if (child == 0) {
                ::close(gate[1]);
                char signal = 0;
                if (::read(gate[0], &signal, 1) != 1) ::_exit(20);
                ::close(gate[0]);
                FileEventStore child_store(duplicate_path);
                const std::string suffix = std::to_string(i);
                const JournalRecord record{
                    {"one-shared-event-id", "player-1", "evidence-archive", "index-artifact",
                     "racing-evidence-" + suffix, "sha256:racing-" + suffix,
                     "https://evidence.invalid/racing-" + suffix},
                    {25, "archive-token", 1}
                };
                const auto result = child_store.append(record);
                ::_exit(result == StoreStatus::ok ? 0 :
                        (result == StoreStatus::invalid_record ? 2 : 21));
            }
            children.push_back(child);
        }
        ::close(gate[0]);
        const std::string signals(static_cast<std::size_t>(process_count), 'R');
        require(::write(gate[1], signals.data(), signals.size()) ==
                    static_cast<ssize_t>(signals.size()),
                "duplicate append workers released together");
        ::close(gate[1]);
        int accepted = 0;
        int rejected = 0;
        for (const auto child : children) {
            int status = 0;
            require(::waitpid(child, &status, 0) == child && WIFEXITED(status),
                    "duplicate append worker exited");
            if (WEXITSTATUS(status) == 0) ++accepted;
            else if (WEXITSTATUS(status) == 2) ++rejected;
            else require(false, "duplicate append worker returned a storage error");
        }
        FileEventStore duplicate_store(duplicate_path);
        const auto duplicate_read = duplicate_store.read_all();
        require(accepted == 1 && rejected == process_count - 1,
                "concurrent duplicate event ID is accepted exactly once");
        require(duplicate_read.status == StoreStatus::ok &&
                    duplicate_read.records.size() == 1,
                "duplicate race leaves exactly one complete journal record");
        std::remove(duplicate_path.c_str());
        std::remove((duplicate_path + ".lock").c_str());
    }
#endif

    std::cout << "world runtime tests passed\n";
    return 0;
}
