#include "ngl/world.hpp"
#include "ngl/world_history.hpp"
#include "ngl/world_history_view.hpp"
#include "ngl/world_navigation.hpp"
#include "ngl/world_submission.hpp"
#include "ngl/world_submission_inbox.hpp"
#include "ngl/rgba_surface.hpp"

#include <android_native_app_glue.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/input.h>
#include <android/looper.h>
#include <jni.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstddef>
#include <ctime>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#define LOG_TAG "NGL-WORLD"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace {
using ngl::world::InstitutionalWorldPack;
using ngl::world::LocationDefinition;
using ngl::world::WorldNavigation;
using ngl::world::DurableObjectiveReportInbox;
using ngl::world::ObjectiveReportInboxStatus;
using ngl::world::PendingObjectiveReport;

constexpr uint32_t BG = 0xFF0C0D0B;
constexpr uint32_t PANEL = 0xFF141512;
constexpr uint32_t INK = 0xFFE8E6DC;
constexpr uint32_t MUTED = 0xFF9AA39A;
constexpr uint32_t LINE = 0xFF394039;
constexpr uint32_t ACCENT = 0xFFC5CDD4;

const uint8_t* glyph(char c) {
    static const uint8_t blank[7] = {};
    static const uint8_t letters[26][7] = {
        {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
        {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
        {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
        {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
        {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
        {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
        {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
        {17,17,10,4,4,4,4},{31,1,2,4,8,16,31}
    };
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return letters[c - 'A'];
    static const uint8_t dash[7] = {0,0,0,31,0,0,0};
    static const uint8_t colon[7] = {0,4,4,0,4,4,0};
    static const uint8_t dot[7] = {0,0,0,0,0,12,12};
    static const uint8_t zero[7] = {14,17,19,21,25,17,14};
    static const uint8_t one[7] = {4,12,4,4,4,4,14};
    static const uint8_t two[7] = {14,17,1,2,4,8,31};
    static const uint8_t three[7] = {30,1,1,14,1,1,30};
    if (c == '-') return dash;
    if (c == ':') return colon;
    if (c == '.') return dot;
    if (c == '0') return zero;
    if (c == '1') return one;
    if (c == '2') return two;
    if (c == '3') return three;
    return blank;
}

struct Surface {
    uint32_t* pixels = nullptr;
    int width = 0;
    int height = 0;
    int stride = 0;

    void rect(int x, int y, int w, int h, uint32_t color) {
        ngl::world::fill_rgba8888_rect(
            pixels, width, height, stride, x, y, w, h, color);
    }

    void text(int x, int y, const std::string& value, int scale, uint32_t color) {
        int cursor = x;
        for (char c : value) {
            const uint8_t* rows = glyph(c);
            for (int gy = 0; gy < 7; ++gy) {
                for (int gx = 0; gx < 5; ++gx) {
                    if (rows[gy] & (1 << (4 - gx))) {
                        rect(cursor + gx * scale, y + gy * scale, scale, scale, color);
                    }
                }
            }
            cursor += 6 * scale;
        }
    }
};

constexpr std::size_t kNoHistoryRecord = static_cast<std::size_t>(-1);

struct ObjectiveHitbox {
    std::string quest_id;
    std::string objective_id;
    std::string title;
    std::string acceptance_criteria;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

struct AppState {
    jlong state_handle = 0;
    std::unique_ptr<ngl::world::FileWorldHistoryStore> inbox_store;
    std::unique_ptr<DurableObjectiveReportInbox> pending_reports;
    std::atomic<bool> submission_queue_full{false};
    std::atomic<bool> submission_inbox_error{false};
    android_app* app = nullptr;
    std::atomic<bool> redraw_requested{false};
    bool surface_error_logged = false;
    std::vector<ObjectiveHitbox> objective_hitboxes;
    std::string last_notice;
    InstitutionalWorldPack pack;
    std::vector<const LocationDefinition*> locations;
    std::unique_ptr<WorldNavigation> navigation;
    std::unique_ptr<ngl::world::FileWorldPositionStore> position_store;
    bool position_saved = false;
    int selected_location = -1;
    std::size_t history_page = 0;
    std::size_t selected_history_record = kNoHistoryRecord;
    std::unique_ptr<ngl::world::FileWorldHistoryStore> history_store;
    std::unique_ptr<ngl::world::WorldChronicle> chronicle;
};

std::mutex g_active_state_mutex;
std::atomic<jlong> g_next_state_handle{1};
AppState* g_active_state = nullptr;
jlong g_active_state_handle = 0;

int ui_scale(int width, int height) {
    return std::max(1, std::min(width / 360, height / 640));
}

std::string clean_text(const std::string& input) {
    std::string result;
    result.reserve(input.size());
    bool last_space = true;
    for (unsigned char raw : input) {
        if (std::isalnum(raw)) {
            result.push_back(static_cast<char>(std::toupper(raw)));
            last_space = false;
        } else if (!last_space) {
            result.push_back(' ');
            last_space = true;
        }
    }
    while (!result.empty() && result.back() == ' ') result.pop_back();
    return result;
}

std::vector<std::string> wrap_text(const std::string& value, int max_chars, int max_lines) {
    const std::string clean = clean_text(value);
    std::vector<std::string> lines;
    std::string line;
    std::size_t start = 0;
    while (start < clean.size() && static_cast<int>(lines.size()) < max_lines) {
        const auto end = clean.find(' ', start);
        const std::string word = clean.substr(start, end == std::string::npos
            ? std::string::npos : end - start);
        if (!line.empty() && static_cast<int>(line.size() + 1 + word.size()) > max_chars) {
            lines.push_back(line);
            line.clear();
            if (static_cast<int>(lines.size()) >= max_lines) break;
        }
        if (!line.empty()) line += ' ';
        if (static_cast<int>(word.size()) > max_chars) {
            line += word.substr(0, static_cast<std::size_t>(max_chars));
        } else {
            line += word;
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (!line.empty() && static_cast<int>(lines.size()) < max_lines) lines.push_back(line);
    return lines;
}

void draw_header(Surface& s, int unit, bool detail) {
    const int pad = 10 * unit;
    s.rect(0, 0, s.width, 62 * unit, PANEL);
    s.text(pad, 10 * unit, detail ? "NGL WORLD / LOCATION" : "NO GAS LABS WORLD",
           2 * unit, INK);
    s.text(pad, 36 * unit, detail ? "TAP TOP BAR TO RETURN" : "WALKABLE INSTITUTIONAL WORLD / NATIVE",
           unit, MUTED);
    s.rect(pad, 70 * unit, s.width - 2 * pad, unit, LINE);
}

void draw_footer(Surface& s, const AppState& state, int unit) {
    const int footer_y = s.height - 48 * unit;
    s.rect(0, footer_y, s.width, 48 * unit, PANEL);
    const std::string first_line = state.last_notice.empty()
        ? (state.position_saved ? "POSITION SAVED / NOT VISIT EVIDENCE"
                                : "POSITION NOT SAVED / SESSION ONLY")
        : state.last_notice;
    s.text(10 * unit, footer_y + 8 * unit, first_line, unit, MUTED);
    s.text(10 * unit, footer_y + 26 * unit, "REPORTS DO NOT COMPLETE QUESTS OR AWARD XP", unit, ACCENT);
}

void draw_world_map(Surface& s, const AppState& state, int unit) {
    draw_header(s, unit, false);
    if (!state.navigation) return;
    const int pad = 8 * unit;
    const int top = 98 * unit;
    const int footer_y = s.height - 48 * unit;
    const int available_h = footer_y - top - 8 * unit;
    const int gap = 6 * unit;
    const int card_w = (s.width - 2 * pad - 2 * gap) / 3;
    const int card_h = (available_h - 2 * gap) / 3;
    const int font = unit;
    const int max_chars = std::max(8, card_w / (6 * font) - 2);
    const auto center_x = [&](int column) {
        return pad + column * (card_w + gap) + card_w / 2;
    };
    const auto center_y = [&](int row) {
        return top + row * (card_h + gap) + card_h / 2;
    };

    s.text(pad, 78 * unit,
           "YOU ARE AT " + clean_text(state.navigation->current_location()),
           unit, ACCENT);

    // Draw only the corridors that exist in the deterministic world graph.
    for (const auto* location : state.locations) {
        const auto position = state.navigation->position_for(location->id);
        if (!position) continue;
        for (const auto& neighbor_id : state.navigation->adjacent_locations(location->id)) {
            const auto neighbor = state.navigation->position_for(neighbor_id);
            if (!neighbor) continue;
            if (neighbor->row < position->row ||
                (neighbor->row == position->row &&
                 neighbor->column < position->column)) continue;
            if (neighbor->row == position->row) {
                const int left = std::min(center_x(position->column),
                                          center_x(neighbor->column));
                const int width = std::max(center_x(position->column), center_x(neighbor->column)) -
                                 std::min(center_x(position->column), center_x(neighbor->column));
                s.rect(left, center_y(position->row) - unit,
                       width, 2 * unit, LINE);
            } else {
                const int top_y = std::min(center_y(position->row),
                                           center_y(neighbor->row));
                const int height = std::max(center_y(position->row), center_y(neighbor->row)) -
                                  std::min(center_y(position->row), center_y(neighbor->row));
                s.rect(center_x(position->column) - unit, top_y,
                       2 * unit, height, LINE);
            }
        }
    }

    for (const auto* location : state.locations) {
        const auto position = state.navigation->position_for(location->id);
        if (!position) continue;
        const int x = pad + position->column * (card_w + gap);
        const int y = top + position->row * (card_h + gap);
        const bool current = location->id == state.navigation->current_location();
        const bool reachable = state.navigation->can_move_to(location->id);
        s.rect(x, y, card_w, card_h, PANEL);
        s.rect(x, y, 3 * unit, card_h, current ? ACCENT : (reachable ? MUTED : LINE));
        const auto title_lines = wrap_text(location->display_name, max_chars, 3);
        int text_y = y + 10 * unit;
        for (const auto& line : title_lines) {
            s.text(x + 8 * unit, text_y, line, font, current ? INK : ACCENT);
            text_y += 12 * unit;
        }
        const auto quest_ids = state.pack.world.quest_ids_at(location->id);
        const std::string status = current ? "YOU ARE HERE" :
            (reachable ? "WALK HERE" : (quest_ids.empty() ? "NO QUEST" : "BEYOND PATH"));
        s.text(x + 8 * unit, y + card_h - 30 * unit, status, font, MUTED);
    }
    draw_footer(s, state, unit);
}

const char* history_kind_label(ngl::world::WorldHistoryKind kind);
const char* provenance_label(ngl::world::WorldHistoryProvenance provenance);

struct ArchiveLayout {
    int list_top = 0;
    int controls_top = 0;
    int row_gap = 0;
    int row_height = 0;
};

ArchiveLayout archive_layout(int height, int unit) {
    ArchiveLayout layout;
    layout.list_top = 112 * unit;
    layout.controls_top = height - 48 * unit - 42 * unit;
    layout.row_gap = 6 * unit;
    layout.row_height = std::max(1, (layout.controls_top - layout.list_top -
                                     layout.row_gap) / 2);
    return layout;
}

void draw_archive_header(Surface& s, int unit, bool report_detail) {
    const int pad = 10 * unit;
    s.rect(0, 0, s.width, 62 * unit, PANEL);
    s.text(pad, 10 * unit,
           report_detail ? "EVIDENCE ARCHIVE / REPORT" : "EVIDENCE ARCHIVE",
           2 * unit, INK);
    s.text(pad, 36 * unit,
           report_detail ? "TAP TOP BAR TO RETURN TO REPORT LIST"
                         : "TAP TOP BAR TO RETURN TO WORLD",
           unit, MUTED);
    s.rect(pad, 70 * unit, s.width - 2 * pad, unit, LINE);
}

std::string reference_preview(const std::vector<std::string>& values,
                              std::size_t maximum) {
    std::string result;
    const std::size_t count = std::min(values.size(), maximum);
    for (std::size_t i = 0; i < count; ++i) {
        if (!result.empty()) result += " / ";
        result += values[i];
    }
    if (values.size() > count) {
        result += " / +";
        result += std::to_string(values.size() - count);
        result += " MORE";
    }
    return result.empty() ? "NONE RECORDED" : result;
}

void draw_chronicle_archive(Surface& s, const AppState& state, int unit) {
    const int pad = 12 * unit;
    const int max_chars = std::max(12, (s.width - 2 * pad) / (6 * unit));
    const int bottom = s.height - 54 * unit;

    if (!state.chronicle) {
        draw_archive_header(s, unit, false);
        s.text(pad, 100 * unit, "LOCAL HISTORY STORE UNAVAILABLE", unit, MUTED);
        return;
    }
    if (state.chronicle->restore_status() !=
        ngl::world::WorldHistoryStoreStatus::ok) {
        draw_archive_header(s, unit, false);
        s.text(pad, 100 * unit, "INTEGRITY ERROR", 2 * unit, INK);
        for (const auto& line : wrap_text(
                 "NO PARTIAL HISTORY EXPOSED. RESTORE OR REPAIR IS REQUIRED BEFORE INSPECTION.",
                 max_chars, 4)) {
            s.text(pad, 130 * unit, line, unit, MUTED);
        }
        return;
    }

    const auto& records = state.chronicle->records();
    if (state.selected_history_record != kNoHistoryRecord) {
        draw_archive_header(s, unit, true);
        if (state.selected_history_record >= records.size()) {
            s.text(pad, 100 * unit, "SELECTED REPORT IS NO LONGER AVAILABLE",
                   unit, MUTED);
            return;
        }
        const auto& record = records[state.selected_history_record];
        int y = 88 * unit;
        const auto write_field = [&](const std::string& label,
                                     const std::string& value,
                                     uint32_t color, int max_lines) {
            if (y + 18 * unit >= bottom) return;
            s.text(pad, y, label, unit, ACCENT);
            y += 13 * unit;
            for (const auto& line : wrap_text(value, max_chars, max_lines)) {
                if (y + 9 * unit >= bottom) break;
                s.text(pad, y, line, unit, color);
                y += 11 * unit;
            }
            y += 4 * unit;
        };
        write_field("REPORT TYPE", history_kind_label(record.kind), INK, 1);
        write_field("EVENT ID", record.event_id, ACCENT, 2);
        write_field("SUBJECT ID", record.subject_id, INK, 2);
        write_field("ACTOR LABEL / NOT AUTHENTICATED", record.actor_id, MUTED, 2);
        write_field("REPORTED SUMMARY", record.summary, INK, 5);
        write_field("RELATED EVENT REFERENCES",
                    reference_preview(record.related_event_ids, 2U), MUTED, 2);
        write_field("EVIDENCE REFERENCES / NOT VERIFIED",
                    reference_preview(record.evidence_refs, 2U), MUTED, 2);
        write_field("DECLARED PROVENANCE / NOT AUTHENTICATED",
                    std::string(provenance_label(record.declared_provenance)),
                    ACCENT, 1);
        write_field("SUBMITTER TIME CLAIM / NOT TRUSTED",
                    record.declared_at, MUTED, 1);
        return;
    }

    draw_archive_header(s, unit, false);
    if (records.empty()) {
        s.text(pad, 112 * unit, "NO RETAINED REPORTS", 2 * unit, INK);
        s.text(pad, 144 * unit, "THE ARCHIVE DOES NOT INVENT HISTORY", unit, MUTED);
        return;
    }

    const auto page = ngl::world::chronicle_page(records.size(),
                                                  state.history_page, 2U);
    s.text(pad, 88 * unit,
           std::to_string(records.size()) + " RETAINED REPORTS / APPEND ORDER",
           unit, MUTED);
    const auto layout = archive_layout(s.height, unit);
    const int row_width = s.width - 2 * pad;
    for (std::size_t i = page.begin; i < page.end; ++i) {
        const std::size_t row = i - page.begin;
        const int y = layout.list_top +
            static_cast<int>(row) * (layout.row_height + layout.row_gap);
        const auto& record = records[i];
        s.rect(pad, y, row_width, layout.row_height, PANEL);
        s.rect(pad, y, 3 * unit, layout.row_height, LINE);
        int text_y = y + 8 * unit;
        const std::string heading = record.event_id + " / " +
                                    history_kind_label(record.kind);
        for (const auto& line : wrap_text(heading, max_chars, 1)) {
            s.text(pad + 8 * unit, text_y, line, unit, ACCENT);
            text_y += 11 * unit;
        }
        for (const auto& line : wrap_text(record.summary, max_chars, 3)) {
            if (text_y + 9 * unit >= y + layout.row_height - 30 * unit) break;
            s.text(pad + 8 * unit, text_y, line, unit, INK);
            text_y += 11 * unit;
        }
        const std::string attribution = "ACTOR " + record.actor_id +
                                        " / SUBJECT " + record.subject_id;
        for (const auto& line : wrap_text(attribution, max_chars, 1)) {
            if (text_y + 9 * unit >= y + layout.row_height - 16 * unit) break;
            s.text(pad + 8 * unit, text_y, line, unit, MUTED);
            text_y += 11 * unit;
        }
        s.text(pad + 8 * unit, y + layout.row_height - 14 * unit,
               std::string(provenance_label(record.declared_provenance)) +
                   " / DECLARED ONLY",
               unit, MUTED);
    }

    const int controls_y = layout.controls_top;
    const int button_width = std::max(66 * unit, s.width / 4);
    const auto button = [&](int x, const std::string& label, bool enabled) {
        s.rect(x, controls_y, button_width, 34 * unit, PANEL);
        s.rect(x, controls_y, button_width, unit, enabled ? ACCENT : LINE);
        s.text(x + 6 * unit, controls_y + 12 * unit, label, unit,
               enabled ? INK : MUTED);
    };
    button(pad, "OLDER", page.has_previous());
    button(s.width - pad - button_width, "NEWER", page.has_next());
    s.text(s.width / 2 - 34 * unit, controls_y + 12 * unit,
           "PAGE " + std::to_string(page.page_index + 1U) + " OF " +
               std::to_string(page.page_count),
           unit, MUTED);
}

void draw_location(Surface& s, AppState& state, int unit) {
    if (state.selected_location < 0 ||
        state.selected_location >= static_cast<int>(state.locations.size())) return;
    const auto* location = state.locations[static_cast<std::size_t>(state.selected_location)];
    state.objective_hitboxes.clear();
    if (location->id == "evidence_archive") {
        draw_chronicle_archive(s, state, unit);
        draw_footer(s, state, unit);
        return;
    }
    draw_header(s, unit, true);
    const int pad = 12 * unit;
    const int max_chars = std::max(12, (s.width - 2 * pad) / (6 * unit));
    const int bottom = s.height - 54 * unit;
    int y = 88 * unit;
    s.text(pad, y, clean_text(location->display_name), 2 * unit, INK);
    y += 28 * unit;

    const auto write_section = [&](const std::string& label, const std::string& value,
                                   uint32_t color, int max_lines) {
        if (y + 18 * unit >= bottom) return;
        s.text(pad, y, label, unit, ACCENT);
        y += 13 * unit;
        for (const auto& line : wrap_text(value, max_chars, max_lines)) {
            if (y + 9 * unit >= bottom) break;
            s.text(pad, y, line, unit, color);
            y += 11 * unit;
        }
        y += 5 * unit;
    };

    write_section("INSTITUTIONAL FUNCTION", location->institutional_function, INK, 3);
    write_section("WHY THIS PLACE EXISTS", location->description, MUTED, 3);

    const auto quest_ids = state.pack.world.quest_ids_at(location->id);
    if (quest_ids.empty()) {
        write_section("QUESTS", "NO CATALOG QUEST IS BOUND HERE", MUTED, 1);
    } else {
        for (const auto& quest_id : quest_ids) {
            const auto* quest = state.pack.quests.find(quest_id);
            if (!quest) continue;
            write_section("QUEST", quest->id, ACCENT, 1);
            for (const auto& objective : quest->objectives) {
                if (y + 18 * unit >= bottom) break;
                const std::string objective_text = objective.title.empty()
                    ? objective.id : objective.title;
                write_section("OBJECTIVE", objective_text, INK, 2);
                if (!objective.acceptance_criteria.empty()) {
                    write_section("ACCEPTANCE CRITERIA",
                                   objective.acceptance_criteria, MUTED, 3);
                }
                if (y + 22 * unit < bottom) {
                    const int button_y = y;
                    const int button_width = s.width - 2 * pad;
                    s.rect(pad, button_y, button_width, 20 * unit, PANEL);
                    s.rect(pad, button_y, button_width, unit, ACCENT);
                    s.text(pad + 8 * unit, button_y + 7 * unit,
                           "TAP TO SUBMIT WORK REPORT", unit, INK);
                    state.objective_hitboxes.push_back({
                        quest->id, objective.id, objective.title,
                        objective.acceptance_criteria, pad, button_y,
                        button_width, 20 * unit
                    });
                    y += 24 * unit;
                }
                write_section("CATALOG REWARD",
                               std::to_string(objective.reward.xp) + " XP / " +
                                   objective.reward.item_id,
                               ACCENT, 1);
            }
        }
    }

    const auto npcs = state.pack.world.npcs_at(location->id);
    if (npcs.empty()) {
        write_section("NPCS", "NO BOUND NPC", MUTED, 1);
    } else {
        for (const auto* npc : npcs) {
            const std::string role = npc->disposition ==
                ngl::world::NpcDisposition::collaborator ? "COLLABORATOR" : "ADVERSARY";
            write_section("BOUNDED NPC", npc->display_name + " " + role, ACCENT, 1);
        }
    }
    draw_footer(s, state, unit);
}

const char* history_kind_label(ngl::world::WorldHistoryKind kind) {
    using ngl::world::WorldHistoryKind;
    switch (kind) {
        case WorldHistoryKind::proposal_submitted: return "PROPOSAL";
        case WorldHistoryKind::dissent_submitted: return "DISSENT";
        case WorldHistoryKind::contradiction_reported: return "CONTRADICTION";
        case WorldHistoryKind::claim_rejection_reported: return "REJECTION REPORTED";
        case WorldHistoryKind::experiment_failure_reported: return "EXPERIMENT FAILURE";
        case WorldHistoryKind::action_cancellation_reported: return "CANCELLATION";
        case WorldHistoryKind::correction_submitted: return "CORRECTION";
        case WorldHistoryKind::objective_report_pending: return "REPORT PENDING";
        case WorldHistoryKind::objective_report_acknowledged: return "REPORT ACKNOWLEDGED";
    }
    return "UNKNOWN REPORT";
}

const char* provenance_label(ngl::world::WorldHistoryProvenance provenance) {
    using ngl::world::WorldHistoryProvenance;
    switch (provenance) {
        case WorldHistoryProvenance::founder_provided: return "FOUNDER PROVIDED";
        case WorldHistoryProvenance::claimed_observation: return "CLAIMED OBSERVATION";
        case WorldHistoryProvenance::derived: return "DERIVED";
        case WorldHistoryProvenance::assistant_generated: return "ASSISTANT GENERATED";
        case WorldHistoryProvenance::unknown: return "UNKNOWN";
    }
    return "UNKNOWN";
}

void draw(android_app* app, AppState& state) {
    if (!app->window) return;
    ANativeWindow_Buffer buffer{};
    const int32_t lock_result = ANativeWindow_lock(app->window, &buffer, nullptr);
    if (lock_result != 0) {
        LOGI("Native surface lock failed: %d", lock_result);
        return;
    }
    const bool format_ok = buffer.format == WINDOW_FORMAT_RGBA_8888;
    const bool layout_ok = ngl::world::rgba8888_surface_metadata_valid(
        buffer.bits, buffer.width, buffer.height, buffer.stride);
    if (!format_ok || !layout_ok) {
        if (!state.surface_error_logged) {
            LOGI("Native surface rejected: bits=%p width=%d height=%d stride=%d format=%d",
                 buffer.bits, buffer.width, buffer.height, buffer.stride, buffer.format);
            state.surface_error_logged = true;
        }
        const int32_t post_result = ANativeWindow_unlockAndPost(app->window);
        if (post_result != 0) LOGI("Native surface release failed: %d", post_result);
        return;
    }
    state.surface_error_logged = false;
    Surface surface{static_cast<uint32_t*>(buffer.bits), buffer.width, buffer.height,
                    buffer.stride};
    surface.rect(0, 0, surface.width, surface.height, BG);
    const int unit = ui_scale(surface.width, surface.height);
    if (state.selected_location < 0) draw_world_map(surface, state, unit);
    else draw_location(surface, state, unit);
    const int32_t post_result = ANativeWindow_unlockAndPost(app->window);
    if (post_result != 0) LOGI("Native surface post failed: %d", post_result);
}

std::string java_string_to_utf8(JNIEnv* env, jstring value) {
    if (!value) return {};
    const jsize length = env->GetStringLength(value);
    const jchar* chars = env->GetStringChars(value, nullptr);
    if (!chars) return {};
    std::string result;
    result.reserve(static_cast<std::size_t>(length) * 3U);
    const auto append_codepoint = [&](std::uint32_t cp) {
        if (cp <= 0x7fU) {
            result.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7ffU) {
            result.push_back(static_cast<char>(0xc0U | (cp >> 6U)));
            result.push_back(static_cast<char>(0x80U | (cp & 0x3fU)));
        } else if (cp <= 0xffffU) {
            result.push_back(static_cast<char>(0xe0U | (cp >> 12U)));
            result.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3fU)));
            result.push_back(static_cast<char>(0x80U | (cp & 0x3fU)));
        } else {
            result.push_back(static_cast<char>(0xf0U | (cp >> 18U)));
            result.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3fU)));
            result.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3fU)));
            result.push_back(static_cast<char>(0x80U | (cp & 0x3fU)));
        }
    };
    bool valid = true;
    for (jsize i = 0; i < length; ++i) {
        std::uint32_t cp = chars[i];
        if (cp >= 0xd800U && cp <= 0xdbffU) {
            if (i + 1 >= length) { valid = false; break; }
            const std::uint32_t low = chars[++i];
            if (low < 0xdc00U || low > 0xdfffU) { valid = false; break; }
            cp = 0x10000U + ((cp - 0xd800U) << 10U) + (low - 0xdc00U);
        } else if (cp >= 0xdc00U && cp <= 0xdfffU) {
            valid = false;
            break;
        }
        append_codepoint(cp);
    }
    env->ReleaseStringChars(value, chars);
    return valid ? result : std::string{};
}

std::string device_time_claim() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
    if (::gmtime_r(&seconds, &utc) == nullptr) return "unknown-device-time";
    char buffer[32]{};
    if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc) == 0) {
        return "unknown-device-time";
    }
    return buffer;
}

std::string next_local_report_id() {
    static std::atomic<std::uint64_t> sequence{0};
    const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    return "local-report-" + std::to_string(micros) + "-" +
           std::to_string(sequence.fetch_add(1, std::memory_order_relaxed));
}

bool request_objective_entry(android_app* app, AppState* state,
                             const ObjectiveHitbox& hitbox) {
    if (!app || !app->activity || !state || !app->activity->vm) return false;
    JavaVM* vm = app->activity->vm;
    JNIEnv* env = nullptr;
    bool attached = false;
    const jint get_env = vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (get_env == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return false;
        attached = true;
    } else if (get_env != JNI_OK) {
        return false;
    }

    bool success = false;
    jclass activity_class = env->GetObjectClass(app->activity->clazz);
    jmethodID method = activity_class ? env->GetMethodID(
        activity_class, "openObjectiveReport",
        "(JLjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V")
        : nullptr;
    if (method) {
        jstring quest = env->NewStringUTF(hitbox.quest_id.c_str());
        jstring objective = env->NewStringUTF(hitbox.objective_id.c_str());
        jstring title = env->NewStringUTF(hitbox.title.c_str());
        jstring criteria = env->NewStringUTF(hitbox.acceptance_criteria.c_str());
        if (quest && objective && title && criteria) {
            env->CallVoidMethod(app->activity->clazz, method,
                state->state_handle, quest, objective, title, criteria);
            success = !env->ExceptionCheck();
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (quest) env->DeleteLocalRef(quest);
        if (objective) env->DeleteLocalRef(objective);
        if (title) env->DeleteLocalRef(title);
        if (criteria) env->DeleteLocalRef(criteria);
    } else if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }
    if (activity_class) env->DeleteLocalRef(activity_class);
    if (attached) vm->DetachCurrentThread();
    return success;
}

void process_pending_reports(AppState& state) {
    bool should_redraw = false;
    if (state.submission_queue_full.exchange(false, std::memory_order_acq_rel)) {
        state.last_notice = "REPORT INBOX FULL / TRY AGAIN";
        should_redraw = true;
    }
    if (state.submission_inbox_error.exchange(false, std::memory_order_acq_rel)) {
        state.last_notice = "REPORT NOT SAVED / INBOX ERROR";
        should_redraw = true;
    }
    PendingObjectiveReport report;
    while (state.pending_reports) {
        bool found = false;
        const auto inbox_status = state.pending_reports->peek_front(report, found);
        if (inbox_status != ngl::world::WorldHistoryStoreStatus::ok) {
            state.last_notice = "REPORT INBOX UNAVAILABLE / FAIL CLOSED";
            should_redraw = true;
            break;
        }
        if (!found) break;
        if (!state.chronicle ||
            state.chronicle->restore_status() !=
                ngl::world::WorldHistoryStoreStatus::ok) {
            state.last_notice = "REPORT PENDING / ARCHIVE UNAVAILABLE";
            should_redraw = true;
            break;
        }
        const auto result = ngl::world::submit_objective_report(
            *state.chronicle, state.pack.quests,
            report.quest_id, report.objective_id,
            report.event_id, "local-device-session",
            report.content, report.declared_at);
        if (result.status ==
                ngl::world::ObjectiveReportSubmissionStatus::accepted ||
            result.status ==
                ngl::world::ObjectiveReportSubmissionStatus::replayed) {
            const auto acknowledgement = state.pending_reports->acknowledge(
                report.event_id, device_time_claim());
            if (acknowledgement == ObjectiveReportInboxStatus::accepted ||
                acknowledgement == ObjectiveReportInboxStatus::replayed) {
                state.last_notice = "REPORT RETAINED / UNVERIFIED / NO XP";
                should_redraw = true;
                continue;
            }
            // The Chronicle may already contain the report. Leave the durable
            // inbox item pending; exact Chronicle replay makes the next attempt safe.
            state.last_notice = "REPORT RETAINED / INBOX ACK PENDING";
            should_redraw = true;
            break;
        }
        state.last_notice = "REPORT PENDING / STORAGE ERROR / RETRY ON WAKE";
        should_redraw = true;
        break;
    }
    if (should_redraw) {
        state.redraw_requested.store(true, std::memory_order_release);
    }
}

int32_t handle_input(android_app* app, AInputEvent* event) {
    auto* state = static_cast<AppState*>(app->userData);
    if (!state || !app->window) return 0;
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_KEY &&
        AKeyEvent_getKeyCode(event) == AKEYCODE_BACK &&
        AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_UP) {
        if (state->selected_history_record != kNoHistoryRecord) {
            state->selected_history_record = kNoHistoryRecord;
        } else {
            state->selected_location = -1;
            state->history_page = 0;
        }
        draw(app, *state);
        return 1;
    }
    if (AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION ||
        AMotionEvent_getAction(event) != AMOTION_EVENT_ACTION_UP) return 0;

    const int width = ANativeWindow_getWidth(app->window);
    const int height = ANativeWindow_getHeight(app->window);
    const int unit = ui_scale(width, height);
    const int x = static_cast<int>(AMotionEvent_getX(event, 0));
    const int y = static_cast<int>(AMotionEvent_getY(event, 0));

    if (state->selected_location >= 0) {
        const auto* selected = state->locations[
            static_cast<std::size_t>(state->selected_location)];
        if (selected && selected->id == "evidence_archive") {
            if (y <= 76 * unit) {
                if (state->selected_history_record != kNoHistoryRecord) {
                    state->selected_history_record = kNoHistoryRecord;
                } else {
                    state->selected_location = -1;
                    state->history_page = 0;
                }
                draw(app, *state);
                return 1;
            }
            if (state->selected_history_record == kNoHistoryRecord &&
                state->chronicle &&
                state->chronicle->restore_status() ==
                    ngl::world::WorldHistoryStoreStatus::ok) {
                const auto& records = state->chronicle->records();
                const auto page = ngl::world::chronicle_page(
                    records.size(), state->history_page, 2U);
                const auto layout = archive_layout(height, unit);
                const int pad = 12 * unit;
                const int button_width = std::max(66 * unit, width / 4);
                if (y >= layout.controls_top &&
                    y < layout.controls_top + 34 * unit) {
                    if (x >= pad && x < pad + button_width &&
                        page.has_previous()) {
                        state->history_page = page.page_index - 1U;
                    } else if (x >= width - pad - button_width &&
                               x < width - pad && page.has_next()) {
                        state->history_page = page.page_index + 1U;
                    }
                } else if (y >= layout.list_top &&
                           y < layout.controls_top && page.page_count > 0U) {
                    const int first_bottom = layout.list_top + layout.row_height;
                    std::size_t row = kNoHistoryRecord;
                    if (y < first_bottom) {
                        row = 0U;
                    } else if (y >= first_bottom + layout.row_gap &&
                               y < first_bottom + layout.row_gap +
                                       layout.row_height) {
                        row = 1U;
                    }
                    if (row < page.end - page.begin) {
                        state->selected_history_record = page.begin + row;
                    }
                }
            }
            draw(app, *state);
            return 1;
        }
        if (y <= 76 * unit) {
            state->selected_location = -1;
            state->history_page = 0;
            state->selected_history_record = kNoHistoryRecord;
            state->objective_hitboxes.clear();
            draw(app, *state);
            return 1;
        }
        for (const auto& hitbox : state->objective_hitboxes) {
            if (x >= hitbox.x && x < hitbox.x + hitbox.width &&
                y >= hitbox.y && y < hitbox.y + hitbox.height) {
                if (!state->chronicle ||
                    state->chronicle->restore_status() !=
                        ngl::world::WorldHistoryStoreStatus::ok) {
                    state->last_notice = "ARCHIVE UNAVAILABLE / REPORT NOT SAVED";
                } else if (request_objective_entry(app, state, hitbox)) {
                    state->last_notice = "ENTRY OPEN / NOT YET RETAINED";
                } else {
                    state->last_notice = "ENTRY UNAVAILABLE / REPORT NOT SAVED";
                }
                draw(app, *state);
                return 1;
            }
        }
        return 1;
    }

    if (!state->navigation) return 1;
    const int pad = 8 * unit;
    const int top = 98 * unit;
    const int footer_y = height - 48 * unit;
    const int available_h = footer_y - top - 8 * unit;
    const int gap = 6 * unit;
    const int card_w = (width - 2 * pad - 2 * gap) / 3;
    const int card_h = (available_h - 2 * gap) / 3;
    if (x < pad || y < top || y >= footer_y) return 1;
    const int col = (x - pad) / (card_w + gap);
    const int row = (y - top) / (card_h + gap);
    if (col < 0 || col >= 3 || row < 0 || row >= 3) return 1;
    const int local_x = (x - pad) % (card_w + gap);
    const int local_y = (y - top) % (card_h + gap);
    if (local_x >= card_w || local_y >= card_h) return 1;

    for (std::size_t index = 0; index < state->locations.size(); ++index) {
        const auto* location = state->locations[index];
        const auto position = state->navigation->position_for(location->id);
        if (!position || position->column != col || position->row != row) continue;
        if (location->id == state->navigation->current_location()) {
            state->selected_location = static_cast<int>(index);
            state->history_page = 0;
            state->selected_history_record = kNoHistoryRecord;
        } else {
            // A tap on a distant node does nothing; the player must traverse
            // connected corridors one institutional location at a time.
            if (state->navigation->move_to(location->id)) {
                state->position_saved = state->position_store &&
                    state->position_store->write(
                        state->navigation->current_location(), state->pack.world) ==
                        ngl::world::WorldPositionStoreStatus::ok;
            }
        }
        draw(app, *state);
        return 1;
    }
    return 1;
}

void handle_command(android_app* app, int32_t command) {
    auto* state = static_cast<AppState*>(app->userData);
    if (!state) return;
    if (command == APP_CMD_INIT_WINDOW || command == APP_CMD_WINDOW_RESIZED) {
        if (app->window) {
            const int32_t geometry_result = ANativeWindow_setBuffersGeometry(
                app->window, 0, 0, WINDOW_FORMAT_RGBA_8888);
            if (geometry_result != 0) {
                LOGI("Could not request RGBA_8888 native surface: %d", geometry_result);
                return;
            }
        }
        draw(app, *state);
    }
}
} // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_nogaslabs_greenfield_ObjectiveEntryActivity_nativeSubmitObjectiveReport(
    JNIEnv* env, jclass, jlong state_handle, jstring quest_id,
    jstring objective_id, jstring report) {
    const std::string quest = java_string_to_utf8(env, quest_id);
    const std::string objective = java_string_to_utf8(env, objective_id);
    const std::string content = java_string_to_utf8(env, report);
    std::lock_guard<std::mutex> lock(g_active_state_mutex);
    auto* state = g_active_state;
    if (!state || state_handle == 0 ||
        state_handle != g_active_state_handle) return;

    const PendingObjectiveReport pending_report{
        next_local_report_id(), quest, objective, content, device_time_claim()};
    const auto queued = state->pending_reports
        ? state->pending_reports->enqueue(pending_report)
        : ObjectiveReportInboxStatus::storage_error;
    if (queued == ObjectiveReportInboxStatus::queue_full) {
        state->submission_queue_full.store(true, std::memory_order_release);
    } else if (queued != ObjectiveReportInboxStatus::accepted &&
               queued != ObjectiveReportInboxStatus::replayed) {
        state->submission_inbox_error.store(true, std::memory_order_release);
    }
    if (state->app && state->app->looper) ALooper_wake(state->app->looper);
}

void android_main(android_app* app) {
    auto pack = ngl::world::make_ngl_institutional_world_pack();
    if (!pack.has_value()) {
        LOGI("Institutional world pack failed closed");
        return;
    }
    AppState state;
    state.app = app;
    state.state_handle = g_next_state_handle.fetch_add(1, std::memory_order_relaxed);
    if (state.state_handle == 0) {
        LOGI("Native report callback handle exhausted");
        return;
    }
    state.pack = std::move(*pack);
    state.locations = state.pack.world.locations();
    std::string spawn_location = "guild_hall";
    if (app->activity && app->activity->internalDataPath) {
        const std::string app_data_path(app->activity->internalDataPath);
        state.position_store =
            std::make_unique<ngl::world::FileWorldPositionStore>(
                app_data_path + "/ngl-world-position.dat");
        const auto saved_position = state.position_store->read(state.pack.world);
        if (saved_position.status == ngl::world::WorldPositionStoreStatus::ok) {
            spawn_location = saved_position.location_id;
            state.position_saved = true;
        } else if (saved_position.status ==
                   ngl::world::WorldPositionStoreStatus::not_found) {
            state.position_saved =
                state.position_store->write(spawn_location, state.pack.world) ==
                ngl::world::WorldPositionStoreStatus::ok;
        } else {
            LOGI("Saved world position rejected; using Guild Hall without trusting the record");
        }

        const std::string history_path =
            app_data_path + "/ngl-world-chronicle.dat";
        state.history_store =
            std::make_unique<ngl::world::FileWorldHistoryStore>(history_path);
        state.chronicle =
            std::make_unique<ngl::world::WorldChronicle>(state.history_store.get());

        const std::string inbox_path =
            app_data_path + "/ngl-objective-inbox.dat";
        state.inbox_store =
            std::make_unique<ngl::world::FileWorldHistoryStore>(inbox_path);
        state.pending_reports =
            std::make_unique<DurableObjectiveReportInbox>(state.inbox_store.get());
    }
    auto navigation = WorldNavigation::create(state.pack.world, spawn_location);
    if (!navigation) {
        LOGI("Institutional world navigation failed closed");
        return;
    }
    state.navigation = std::make_unique<WorldNavigation>(std::move(*navigation));
    {
        std::lock_guard<std::mutex> lock(g_active_state_mutex);
        g_active_state = &state;
        g_active_state_handle = state.state_handle;
    }
    app->userData = &state;
    app->onInputEvent = handle_input;
    app->onAppCmd = handle_command;
    LOGI("Native institutional world started with %zu locations", state.locations.size());
    // Recover and attempt durable pending reports before waiting for new input.
    process_pending_reports(state);
    if (app->looper) ALooper_wake(app->looper);

    while (true) {
        int events = 0;
        android_poll_source* source = nullptr;
        const int ident = ALooper_pollOnce(-1, nullptr, &events,
                                           reinterpret_cast<void**>(&source));
        if (ident >= 0 && source) source->process(app, source);
        process_pending_reports(state);
        if (state.redraw_requested.exchange(false, std::memory_order_acq_rel)) {
            draw(app, state);
        }
        if (app->destroyRequested) break;
    }
    {
        std::lock_guard<std::mutex> lock(g_active_state_mutex);
        if (g_active_state == &state) {
            g_active_state = nullptr;
            g_active_state_handle = 0;
        }
    }
    app->userData = nullptr;
}
