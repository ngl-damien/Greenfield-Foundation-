#include "ngl/world_submission_inbox.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace ngl::world {
namespace {

constexpr const char* kActor = "local-device-session";
constexpr const char* kPendingPrefix = "p:";
constexpr const char* kAcknowledgedPrefix = "a:";

bool valid_report(const PendingObjectiveReport& report) {
    const bool has_content = std::any_of(
        report.content.begin(), report.content.end(),
        [](unsigned char value) { return std::isspace(value) == 0; });
    return !report.event_id.empty() && report.event_id.size() <= 126U &&
           !report.quest_id.empty() && report.quest_id.size() <= 120U &&
           !report.objective_id.empty() && report.objective_id.size() <= 120U &&
           report.quest_id.find('|') == std::string::npos &&
           report.objective_id.find('|') == std::string::npos &&
           report.quest_id.size() + report.objective_id.size() + 1U <= 256U &&
           !report.content.empty() && report.content.size() <= 4096U &&
           report.content.find('\0') == std::string::npos && has_content &&
           !report.declared_at.empty() && report.declared_at.size() <= 64U;
}

std::string pending_id(const std::string& event_id) {
    return std::string(kPendingPrefix) + event_id;
}

std::string acknowledged_id(const std::string& event_id) {
    return std::string(kAcknowledgedPrefix) + event_id;
}

bool split_subject(const std::string& subject, std::string& quest_id,
                   std::string& objective_id) {
    const auto separator = subject.find('|');
    if (separator == std::string::npos || separator == 0U ||
        separator + 1U >= subject.size() ||
        subject.find('|', separator + 1U) != std::string::npos) return false;
    quest_id = subject.substr(0U, separator);
    objective_id = subject.substr(separator + 1U);
    return quest_id.size() <= 120U && objective_id.size() <= 120U;
}

WorldHistoryEvent pending_event(const PendingObjectiveReport& report) {
    WorldHistoryEvent event;
    event.event_id = pending_id(report.event_id);
    event.actor_id = kActor;
    event.subject_id = report.quest_id + "|" + report.objective_id;
    event.kind = WorldHistoryKind::objective_report_pending;
    event.summary = report.content;
    event.declared_at = report.declared_at;
    event.declared_provenance = WorldHistoryProvenance::unknown;
    return event;
}

} // namespace

ObjectiveReportInboxStatus DurableObjectiveReportInbox::enqueue(
    const PendingObjectiveReport& report) {
    if (!store_ || !valid_report(report)) return ObjectiveReportInboxStatus::invalid_input;
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<PendingObjectiveReport> pending;
    std::vector<WorldHistoryEvent> journal_records;
    const auto loaded = load_pending_unlocked(pending, &journal_records);
    if (loaded != WorldHistoryStoreStatus::ok &&
        loaded != WorldHistoryStoreStatus::not_found) {
        return ObjectiveReportInboxStatus::storage_error;
    }
    const auto candidate = pending_event(report);
    for (const auto& prior : journal_records) {
        if (prior.event_id == candidate.event_id) {
            const bool identical =
                prior.actor_id == candidate.actor_id &&
                prior.subject_id == candidate.subject_id &&
                prior.kind == candidate.kind &&
                prior.summary == candidate.summary &&
                prior.related_event_ids == candidate.related_event_ids &&
                prior.evidence_refs == candidate.evidence_refs &&
                prior.declared_at == candidate.declared_at &&
                prior.declared_provenance == candidate.declared_provenance;
            return identical ? ObjectiveReportInboxStatus::replayed
                             : ObjectiveReportInboxStatus::event_id_conflict;
        }
    }
    if (pending.size() >= kMaxPending) return ObjectiveReportInboxStatus::queue_full;

    const auto stored = store_->append(candidate);
    if (stored == WorldHistoryStoreAppendStatus::appended) {
        return ObjectiveReportInboxStatus::accepted;
    }
    if (stored == WorldHistoryStoreAppendStatus::replayed) {
        return ObjectiveReportInboxStatus::replayed;
    }
    if (stored == WorldHistoryStoreAppendStatus::event_id_conflict) {
        return ObjectiveReportInboxStatus::event_id_conflict;
    }
    if (stored == WorldHistoryStoreAppendStatus::invalid_record) {
        return ObjectiveReportInboxStatus::invalid_input;
    }
    return ObjectiveReportInboxStatus::storage_error;
}

WorldHistoryStoreStatus DurableObjectiveReportInbox::load_pending_unlocked(
    std::vector<PendingObjectiveReport>& pending,
    std::vector<WorldHistoryEvent>* journal_records,
    bool* journal_exists) const {
    pending.clear();
    if (journal_records) journal_records->clear();
    if (journal_exists) *journal_exists = false;
    if (!store_) return WorldHistoryStoreStatus::io_error;
    auto loaded = store_->read_all();
    if (loaded.status == WorldHistoryStoreStatus::not_found) {
        return WorldHistoryStoreStatus::ok;
    }
    if (loaded.status != WorldHistoryStoreStatus::ok) return loaded.status;
    if (journal_exists) *journal_exists = true;

    std::map<std::string, PendingObjectiveReport> by_pending_record;
    std::set<std::string> acknowledged;
    for (const auto& event : loaded.records) {
        if (event.actor_id != kActor ||
            event.declared_provenance != WorldHistoryProvenance::unknown) {
            return WorldHistoryStoreStatus::invalid_record;
        }
        if (event.kind == WorldHistoryKind::objective_report_pending) {
            if (event.event_id.rfind(kPendingPrefix, 0U) != 0U ||
                event.event_id.size() <= 2U || event.event_id.size() > 128U ||
                !event.related_event_ids.empty() || !event.evidence_refs.empty()) {
                return WorldHistoryStoreStatus::invalid_record;
            }
            PendingObjectiveReport report;
            report.event_id = event.event_id.substr(2U);
            if (!split_subject(event.subject_id, report.quest_id, report.objective_id) ||
                report.event_id.size() > 126U || event.summary.empty() ||
                event.summary.size() > 4096U || event.declared_at.empty()) {
                return WorldHistoryStoreStatus::invalid_record;
            }
            report.content = event.summary;
            report.declared_at = event.declared_at;
            if (!by_pending_record.emplace(event.event_id, std::move(report)).second) {
                return WorldHistoryStoreStatus::invalid_record;
            }
        } else if (event.kind == WorldHistoryKind::objective_report_acknowledged) {
            if (event.event_id.rfind(kAcknowledgedPrefix, 0U) != 0U ||
                event.event_id.size() <= 2U || event.related_event_ids.size() != 1U ||
                event.related_event_ids[0].rfind(kPendingPrefix, 0U) != 0U ||
                event.related_event_ids[0].size() <= 2U ||
                event.event_id != std::string(kAcknowledgedPrefix) +
                    event.related_event_ids[0].substr(2U) ||
                event.summary != "Chronicle acknowledgement recorded." ||
                !event.evidence_refs.empty() ||
                !acknowledged.insert(event.related_event_ids[0]).second) {
                return WorldHistoryStoreStatus::invalid_record;
            }
        } else {
            return WorldHistoryStoreStatus::invalid_record;
        }
    }

    for (const auto& id : acknowledged) {
        const auto pending_record = by_pending_record.find(id);
        if (pending_record == by_pending_record.end()) {
            return WorldHistoryStoreStatus::invalid_record;
        }
        const auto ack_record = std::find_if(
            loaded.records.begin(), loaded.records.end(),
            [&](const WorldHistoryEvent& event) {
                return event.kind == WorldHistoryKind::objective_report_acknowledged &&
                       event.related_event_ids.size() == 1U &&
                       event.related_event_ids[0] == id;
            });
        if (ack_record == loaded.records.end() ||
            ack_record->subject_id != pending_record->second.quest_id + "|" +
                                          pending_record->second.objective_id) {
            return WorldHistoryStoreStatus::invalid_record;
        }
    }
    // Reconstruct in journal append order, not map key order. Copy from the
    // validated map only once so no moved-from payload can enter the queue.
    std::vector<PendingObjectiveReport> ordered;
    ordered.reserve(by_pending_record.size());
    for (const auto& event : loaded.records) {
        if (event.kind != WorldHistoryKind::objective_report_pending ||
            acknowledged.find(event.event_id) != acknowledged.end()) continue;
        const auto found = by_pending_record.find(event.event_id);
        if (found == by_pending_record.end()) return WorldHistoryStoreStatus::invalid_record;
        ordered.push_back(found->second);
    }
    pending = std::move(ordered);
    if (journal_records) *journal_records = std::move(loaded.records);
    return WorldHistoryStoreStatus::ok;
}

WorldHistoryStoreStatus DurableObjectiveReportInbox::peek_front(
    PendingObjectiveReport& report, bool& found) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<PendingObjectiveReport> pending;
    const auto status = load_pending_unlocked(pending);
    found = false;
    if (status != WorldHistoryStoreStatus::ok) return status;
    if (pending.empty()) return WorldHistoryStoreStatus::ok;
    report = pending.front();
    found = true;
    return WorldHistoryStoreStatus::ok;
}

ObjectiveReportInboxStatus DurableObjectiveReportInbox::acknowledge(
    const std::string& event_id, const std::string& acknowledged_at) {
    if (!store_ || event_id.empty() || event_id.size() > 126U ||
        acknowledged_at.empty() || acknowledged_at.size() > 64U) {
        return ObjectiveReportInboxStatus::invalid_input;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<PendingObjectiveReport> current_pending;
    std::vector<WorldHistoryEvent> journal_records;
    bool journal_exists = false;
    const auto validated = load_pending_unlocked(
        current_pending, &journal_records, &journal_exists);
    if (validated != WorldHistoryStoreStatus::ok || !journal_exists) {
        return ObjectiveReportInboxStatus::storage_error;
    }
    const std::string wanted_pending = pending_id(event_id);
    const std::string wanted_ack = acknowledged_id(event_id);
    const WorldHistoryEvent* pending_event_ptr = nullptr;
    for (const auto& event : journal_records) {
        if (event.event_id == wanted_pending &&
            event.kind == WorldHistoryKind::objective_report_pending) {
            pending_event_ptr = &event;
        }
    }
    if (!pending_event_ptr) return ObjectiveReportInboxStatus::invalid_input;

    WorldHistoryEvent ack;
    ack.event_id = wanted_ack;
    ack.actor_id = kActor;
    ack.subject_id = pending_event_ptr->subject_id;
    ack.kind = WorldHistoryKind::objective_report_acknowledged;
    ack.summary = "Chronicle acknowledgement recorded.";
    ack.related_event_ids.push_back(wanted_pending);
    ack.declared_at = acknowledged_at;
    ack.declared_provenance = WorldHistoryProvenance::unknown;
    const auto stored = store_->append(ack);
    if (stored == WorldHistoryStoreAppendStatus::appended) {
        return ObjectiveReportInboxStatus::accepted;
    }
    if (stored == WorldHistoryStoreAppendStatus::replayed) {
        return ObjectiveReportInboxStatus::replayed;
    }
    if (stored == WorldHistoryStoreAppendStatus::event_id_conflict) {
        return ObjectiveReportInboxStatus::event_id_conflict;
    }
    return stored == WorldHistoryStoreAppendStatus::invalid_record
        ? ObjectiveReportInboxStatus::invalid_input
        : ObjectiveReportInboxStatus::storage_error;
}

} // namespace ngl::world
