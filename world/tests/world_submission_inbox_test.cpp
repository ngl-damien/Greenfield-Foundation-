#include "ngl/world_submission_inbox.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <sys/wait.h>
#include <unistd.h>

using namespace ngl::world;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static std::string temporary_path() {
    char pattern[] = "/tmp/ngl-objective-inbox-XXXXXX";
    const int fd = ::mkstemp(pattern);
    if (fd < 0) throw std::runtime_error("temporary inbox path is created");
    ::close(fd);
    std::remove(pattern);
    return pattern;
}

static void remove_store(const std::string& path) {
    std::remove(path.c_str());
    std::remove((path + ".lock").c_str());
}

static PendingObjectiveReport report(std::string id, std::string content) {
    return {std::move(id), "research_dossier", "falsifiable_hypothesis",
            std::move(content), "2026-12-28T07:00:00Z"};
}

int main() {
    const auto path = temporary_path();
    const auto original = report("report-001", "A falsifiable hypothesis with a measurable outcome.");

    const pid_t writer = ::fork();
    require(writer >= 0, "a separate process is created for the durable enqueue");
    if (writer == 0) {
        FileWorldHistoryStore child_store(path);
        DurableObjectiveReportInbox child_inbox(&child_store);
        ::_exit(child_inbox.enqueue(original) == ObjectiveReportInboxStatus::accepted ? 0 : 11);
    }
    int writer_status = 0;
    require(::waitpid(writer, &writer_status, 0) == writer &&
                WIFEXITED(writer_status) && WEXITSTATUS(writer_status) == 0,
            "the child process durably enqueues the report and exits");

    // A new process/store/inbox reconstructs the pending report after the
    // writer has exited, preserving the exact retry payload.
    {
        FileWorldHistoryStore restarted_store(path);
        DurableObjectiveReportInbox restarted(&restarted_store);
        require(restarted.enqueue(original) == ObjectiveReportInboxStatus::replayed,
                "exact retry after process restart is idempotent");
        auto changed = original;
        changed.content = "Different payload under the same event ID.";
        require(restarted.enqueue(changed) == ObjectiveReportInboxStatus::event_id_conflict,
                "reusing an event ID with different content is a conflict");
        require(restarted.enqueue(report("whitespace-only", " \\n\\t")) ==
                    ObjectiveReportInboxStatus::invalid_input,
                "whitespace-only reports are rejected");
        require(restarted.enqueue(report("embedded-nul", std::string("bad\\0payload", 11U))) ==
                    ObjectiveReportInboxStatus::invalid_input,
                "embedded NUL bytes are rejected");
        PendingObjectiveReport restored;
        bool found = false;
        require(restarted.peek_front(restored, found) == WorldHistoryStoreStatus::ok && found,
                "pending report survives store and inbox reconstruction");
        require(restored.event_id == original.event_id &&
                    restored.quest_id == original.quest_id &&
                    restored.objective_id == original.objective_id &&
                    restored.content == original.content &&
                    restored.declared_at == original.declared_at,
                "restart preserves the exact retry payload");
        require(restarted.acknowledge(original.event_id, "2026-12-28T07:01:00Z") ==
                    ObjectiveReportInboxStatus::accepted,
                "only explicit Chronicle acknowledgement retires the pending report");
        require(restarted.acknowledge(original.event_id, "2026-12-28T07:01:00Z") ==
                    ObjectiveReportInboxStatus::replayed,
                "acknowledgement retry is idempotent");
        require(restarted.peek_front(restored, found) == WorldHistoryStoreStatus::ok && !found,
                "acknowledged report is no longer pending");
    }
    remove_store(path);

    const auto capacity_path = temporary_path();
    {
        FileWorldHistoryStore store(capacity_path);
        DurableObjectiveReportInbox inbox(&store);
        for (std::size_t i = 0; i < DurableObjectiveReportInbox::kMaxPending; ++i) {
            require(inbox.enqueue(report("capacity-" + std::to_string(i), "bounded report")) ==
                        ObjectiveReportInboxStatus::accepted,
                    "inbox accepts reports up to its fixed capacity");
        }
        require(inbox.enqueue(report("capacity-0", "bounded report")) ==
                    ObjectiveReportInboxStatus::replayed,
                "an exact retry remains replayable even when the inbox is full");
        require(inbox.enqueue(report("capacity-overflow", "one too many")) ==
                    ObjectiveReportInboxStatus::queue_full,
                "inbox rejects the report beyond its fixed capacity");
    }
    remove_store(capacity_path);

    const auto corrupt_path = temporary_path();
    {
        std::ofstream corrupt(corrupt_path, std::ios::binary);
        corrupt << "not-an-inbox-journal";
    }
    {
        FileWorldHistoryStore store(corrupt_path);
        DurableObjectiveReportInbox inbox(&store);
        PendingObjectiveReport restored;
        bool found = true;
        require(inbox.peek_front(restored, found) == WorldHistoryStoreStatus::invalid_header &&
                    !found,
                "corrupt inbox fails closed without exposing a partial queue");
        require(inbox.enqueue(original) == ObjectiveReportInboxStatus::storage_error,
                "corrupt inbox rejects new writes");
    }
    remove_store(corrupt_path);
    return 0;
}
