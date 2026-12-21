/* The cheats of the running game: the F1 panel and the rows for other screens. See zdbg_cheats.h. */
#include "zohar/zdbg_cheats.h"

#include "zohar/zdbg.h"
#include "zohar/zlog.h"
#include "zohar/zstr.h"

#include <imgui.h>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

int log_channel() {
    static const int ch = zlog_channel("cheats");
    return ch;
}

std::string copy_str(const char *s) {
    return s ? std::string(s) : std::string();
}

const char *text_of(const std::string &key) {
    return key.empty() ? "" : zstr_get(key.c_str());
}

struct ToggleEntry {
    std::string id;
    std::string label_key;
    std::string help_key;
    ZdbgCheatSection section = ZDBG_CHEAT_COMBAT;
    bool (*get)(void *user) = nullptr;
    void (*set)(void *user, bool enabled) = nullptr;
};

struct MultiplierEntry {
    std::string id;
    std::string label_key;
    std::string help_key;
    int min_value = 1;
    int max_value = 10;
    int (*get)(void *user) = nullptr;
    void (*set)(void *user, int value) = nullptr;
};

struct GlobalEntry {
    std::string id;
    std::string label_key;
    std::string help_key;
    int64_t min_value = 0;
    int64_t max_value = 0;
    int step = 1000;
    bool (*read)(void *user, int64_t *out_value) = nullptr;
    bool (*adjust)(void *user, int64_t delta) = nullptr;
};

struct MemberValueEntry {
    std::string id;
    std::string label_key;
    std::string help_key;
    bool add_only = false;
    int64_t min_value = 0;
    int64_t max_value = 0;
    int step = 1000;
    bool (*read)(void *user, int member_id, int64_t *out_value) = nullptr;
    bool (*adjust)(void *user, int member_id, int64_t delta) = nullptr;
};

struct StatEntry {
    std::string id;
    std::string label_key;
    int min_value = 1;
    int max_value = 999;
    int step = 10;
    bool (*read)(void *user, int member_id, int *out_value) = nullptr;
    bool (*adjust)(void *user, int member_id, int delta) = nullptr;
};

struct CheatsPanelState {
    std::string panel_id;
    std::string title_key;
    std::string help_key;
    void *user = nullptr;
    ZdbgUnavailable values_unavailable = nullptr;
    int (*list_members)(void *user, ZdbgCheatMember *out, int max) = nullptr;
    bool (*heal_available)(void *user) = nullptr;
    bool (*heal_party)(void *user) = nullptr;

    std::vector<ToggleEntry> toggles;
    std::vector<MultiplierEntry> multipliers;
    std::vector<GlobalEntry> globals;
    std::vector<MemberValueEntry> member_values;
    std::vector<StatEntry> stats;

    int selected_member_id = -1; /* -1 = all party */
};

std::unordered_map<std::string, std::unique_ptr<CheatsPanelState>> &panels_store() {
    static std::unordered_map<std::string, std::unique_ptr<CheatsPanelState>> store;
    return store;
}

/* The cheats registered last: those of the running game. */
CheatsPanelState *&current_state() {
    static CheatsPanelState *current = nullptr;
    return current;
}

/* ---- What the panel and the rows both do ---- */

void set_toggle(CheatsPanelState &st, const ToggleEntry &t, bool enabled) {
    t.set(st.user, enabled);
    zdbg_note_session_change();
    zlog_write(log_channel(), ZLOG_INFO, "cheat %s: %s", t.id.c_str(), enabled ? "on" : "off");
}

void disable_toggles(CheatsPanelState &st) {
    for (const auto &t : st.toggles) {
        if (t.get && t.set && t.get(st.user))
            t.set(st.user, false);
    }
    zlog_write(log_channel(), ZLOG_INFO, "cheats: all toggles disabled");
}

int multiplier_value(const CheatsPanelState &st, const MultiplierEntry &m) {
    return std::clamp(m.get(st.user), m.min_value, m.max_value);
}

void set_multiplier(CheatsPanelState &st, const MultiplierEntry &m, int value) {
    m.set(st.user, value);
    zdbg_note_session_change();
    zlog_write(log_channel(), ZLOG_INFO, "cheat multiplier %s: x%d", m.id.c_str(), value);
}

void reset_multipliers(CheatsPanelState &st) {
    for (const auto &m : st.multipliers) {
        if (m.get && m.set && m.get(st.user) != 1)
            m.set(st.user, 1);
    }
    zlog_write(log_channel(), ZLOG_INFO, "cheats: multipliers reset to x1");
}

bool can_heal(const CheatsPanelState &st) {
    return st.heal_party && (!st.heal_available || st.heal_available(st.user));
}

void heal_party(CheatsPanelState &st) {
    if (st.heal_party(st.user)) {
        zdbg_note_session_change();
        zlog_write(log_channel(), ZLOG_INFO, "cheat value: full party heal");
    }
}

void adjust_global(CheatsPanelState &st, const GlobalEntry &g, int64_t delta) {
    if (g.adjust(st.user, delta)) {
        zdbg_note_session_change();
        zlog_write(log_channel(), ZLOG_INFO, "cheat value %s: %+lld", g.id.c_str(), static_cast<long long>(delta));
    }
}

struct Members {
    ZdbgCheatMember list[32] = {};
    int count = 0;
};

const char *member_name(const ZdbgCheatMember &m) {
    return (m.name && m.name[0]) ? m.name : "?";
}

/* The members now. A target that is gone goes back to all of them. */
Members read_members(CheatsPanelState &st) {
    Members members;
    if (st.list_members)
        members.count = std::clamp(st.list_members(st.user, members.list, 32), 0, 32);
    const auto end = members.list + members.count;
    if (std::none_of(members.list, end, [&](const ZdbgCheatMember &m) { return m.id == st.selected_member_id; }))
        st.selected_member_id = -1;
    return members;
}

/* Whether the entry can be read for the target. *out is the target's own value, or with all of them the first one's. */
template <class Entry, class Value>
bool read_target(const CheatsPanelState &st, const Entry &e, const Members &members, Value *out) {
    if (st.selected_member_id != -1)
        return e.read(st.user, st.selected_member_id, out);
    return std::any_of(members.list, members.list + members.count,
                       [&](const ZdbgCheatMember &m) { return e.read(st.user, m.id, out); });
}

/* Adjusts the entry for the target. Value is the type its read gives. */
template <class Value, class Entry, class Delta>
void adjust_target(CheatsPanelState &st, const Entry &e, const Members &members, Delta delta, const char *what) {
    bool any_ok = false;
    if (st.selected_member_id == -1) {
        for (int i = 0; i < members.count; i++) {
            Value dummy = 0;
            if (e.read(st.user, members.list[i].id, &dummy) && e.adjust(st.user, members.list[i].id, delta))
                any_ok = true;
        }
    } else {
        any_ok = e.adjust(st.user, st.selected_member_id, delta);
    }
    if (any_ok) {
        zdbg_note_session_change();
        zlog_write(log_channel(), ZLOG_INFO, "cheat %s %s (target %d): %+lld", what, e.id.c_str(),
                   st.selected_member_id, static_cast<long long>(delta));
    }
}

/* ---- The panel ---- */

void draw_help(const std::string &help_key) {
    if (!help_key.empty()) {
        ImGui::SameLine();
        zdbg_help_mark(text_of(help_key));
    }
}

void draw_toggles_tab(CheatsPanelState &st) {
    static const struct {
        ZdbgCheatSection section;
        const char *header_key;
    } kSections[] = {
        {ZDBG_CHEAT_COMBAT, "cheats.section.combat"},
        {ZDBG_CHEAT_LOOT, "cheats.section.loot"},
        {ZDBG_CHEAT_FIELD, "cheats.section.field"},
    };

    bool any_on = false;
    for (const auto &t : st.toggles) {
        if (t.get && t.get(st.user))
            any_on = true;
    }

    for (const auto &sec : kSections) {
        bool has_any = false;
        for (const auto &t : st.toggles) {
            if (t.section == sec.section) {
                has_any = true;
                break;
            }
        }
        if (!has_any)
            continue;
        ImGui::SeparatorText(zstr_get(sec.header_key));
        for (size_t i = 0; i < st.toggles.size(); i++) {
            const ToggleEntry &t = st.toggles[i];
            if (t.section != sec.section || !t.get || !t.set)
                continue;
            ImGui::PushID(static_cast<int>(i));
            bool enabled = t.get(st.user);
            if (ImGui::Checkbox(text_of(t.label_key), &enabled))
                set_toggle(st, t, enabled);
            draw_help(t.help_key);
            ImGui::PopID();
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::BeginDisabled(!any_on);
    if (ImGui::Button(zstr_get("cheats.action.disable_all")))
        disable_toggles(st);
    ImGui::EndDisabled();
}

void draw_multipliers_tab(CheatsPanelState &st) {
    bool any_non_one = false;
    for (size_t i = 0; i < st.multipliers.size(); i++) {
        const MultiplierEntry &m = st.multipliers[i];
        if (!m.get || !m.set)
            continue;
        const int cur = multiplier_value(st, m);
        if (cur != 1)
            any_non_one = true;

        ImGui::PushID(static_cast<int>(i));
        ImGui::TextUnformatted(text_of(m.label_key));
        draw_help(m.help_key);

        int value = cur;
        ImGui::SetNextItemWidth(160.0f);
        if (ImGui::SliderInt("##slider", &value, m.min_value, m.max_value, "x%d")) {
            value = std::clamp(value, m.min_value, m.max_value);
            if (value != cur)
                set_multiplier(st, m, value);
        }
        static const int kPresets[] = {1, 2, 5, 10};
        for (int p : kPresets) {
            if (p < m.min_value || p > m.max_value)
                continue;
            ImGui::SameLine();
            char btn[16];
            std::snprintf(btn, sizeof(btn), "x%d", p);
            if (ImGui::SmallButton(btn) && p != cur)
                set_multiplier(st, m, p);
        }
        ImGui::Spacing();
        ImGui::PopID();
    }

    ImGui::Separator();
    ImGui::BeginDisabled(!any_non_one);
    if (ImGui::Button(zstr_get("cheats.action.reset_multipliers")))
        reset_multipliers(st);
    ImGui::EndDisabled();
}

void draw_values_tab(CheatsPanelState &st) {
    if (st.values_unavailable) {
        if (const char *reason = st.values_unavailable(st.user)) {
            ImGui::TextWrapped("%s", zstr_get(reason));
            return;
        }
    }

    if (st.heal_party) {
        ImGui::BeginDisabled(!can_heal(st));
        if (ImGui::Button(zstr_get("cheats.action.heal_party")))
            heal_party(st);
        ImGui::EndDisabled();
        ImGui::Spacing();
    }

    if (!st.globals.empty()) {
        ImGui::SeparatorText(zstr_get("cheats.section.global"));
        for (size_t i = 0; i < st.globals.size(); i++) {
            GlobalEntry &g = st.globals[i];
            if (!g.read || !g.adjust)
                continue;
            ImGui::PushID(static_cast<int>(i));
            int64_t current = 0;
            const bool available = g.read(st.user, &current);
            if (available)
                ImGui::Text("%s: %lld", text_of(g.label_key), static_cast<long long>(current));
            else
                ImGui::TextDisabled("%s: --", text_of(g.label_key));
            draw_help(g.help_key);

            ImGui::BeginDisabled(!available);
            ImGui::SetNextItemWidth(110.0f);
            if (ImGui::InputInt("##step", &g.step, 100, 1000))
                g.step = std::clamp(g.step, 1, INT_MAX);
            ImGui::SameLine();
            if (ImGui::Button(zstr_get("cheats.action.subtract")))
                adjust_global(st, g, -static_cast<int64_t>(g.step));
            ImGui::SameLine();
            if (ImGui::Button(zstr_get("cheats.action.add")))
                adjust_global(st, g, g.step);
            static const int kQuickGlobal[] = {-1000, 1000, 10000};
            for (int q : kQuickGlobal) {
                ImGui::SameLine();
                char btn[24];
                std::snprintf(btn, sizeof(btn), "%+d", q);
                if (ImGui::SmallButton(btn))
                    adjust_global(st, g, q);
            }
            ImGui::EndDisabled();
            ImGui::Spacing();
            ImGui::PopID();
        }
    }

    if (st.list_members && (!st.member_values.empty() || !st.stats.empty())) {
        const Members members = read_members(st);

        ImGui::SeparatorText(zstr_get("cheats.section.party"));
        if (members.count == 0) {
            ImGui::TextDisabled("%s", zstr_get("cheats.values.no_members"));
            return;
        }

        const char *preview = zstr_get("cheats.target.all_party");
        for (int i = 0; i < members.count; i++) {
            if (members.list[i].id == st.selected_member_id)
                preview = member_name(members.list[i]);
        }
        ImGui::SetNextItemWidth(200.0f);
        if (ImGui::BeginCombo(zstr_get("cheats.target.label"), preview)) {
            const bool all_sel = st.selected_member_id == -1;
            if (ImGui::Selectable(zstr_get("cheats.target.all_party"), all_sel))
                st.selected_member_id = -1;
            if (all_sel)
                ImGui::SetItemDefaultFocus();
            for (int i = 0; i < members.count; i++) {
                ImGui::PushID(i);
                const bool sel = st.selected_member_id == members.list[i].id;
                if (ImGui::Selectable(member_name(members.list[i]), sel))
                    st.selected_member_id = members.list[i].id;
                if (sel)
                    ImGui::SetItemDefaultFocus();
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::Spacing();

        auto apply_member_value = [&](const MemberValueEntry &mv, int64_t delta) {
            adjust_target<int64_t>(st, mv, members, delta, "value");
        };

        for (size_t i = 0; i < st.member_values.size(); i++) {
            MemberValueEntry &mv = st.member_values[i];
            if (!mv.read || !mv.adjust)
                continue;
            ImGui::PushID(1000 + static_cast<int>(i));

            int64_t current = 0;
            const bool available = read_target(st, mv, members, &current);
            if (!available)
                ImGui::TextDisabled("%s: --", text_of(mv.label_key));
            else if (st.selected_member_id == -1)
                ImGui::Text("%s (%s)", text_of(mv.label_key), zstr_get("cheats.target.all_party"));
            else
                ImGui::Text("%s: %lld", text_of(mv.label_key), static_cast<long long>(current));
            draw_help(mv.help_key);

            ImGui::BeginDisabled(!available);
            ImGui::SetNextItemWidth(110.0f);
            if (ImGui::InputInt("##step", &mv.step, 100, 1000))
                mv.step = std::clamp(mv.step, 1, INT_MAX);
            if (!mv.add_only) {
                ImGui::SameLine();
                if (ImGui::Button(zstr_get("cheats.action.subtract")))
                    apply_member_value(mv, -static_cast<int64_t>(mv.step));
            }
            ImGui::SameLine();
            if (ImGui::Button(zstr_get("cheats.action.add")))
                apply_member_value(mv, static_cast<int64_t>(mv.step));
            if (mv.add_only) {
                static const int kQuickExp[] = {1000, 10000};
                for (int q : kQuickExp) {
                    ImGui::SameLine();
                    char btn[24];
                    std::snprintf(btn, sizeof(btn), "+%d", q);
                    if (ImGui::SmallButton(btn))
                        apply_member_value(mv, static_cast<int64_t>(q));
                }
            } else {
                static const int kQuickPts[] = {-100, 100, 1000};
                for (int q : kQuickPts) {
                    ImGui::SameLine();
                    char btn[24];
                    std::snprintf(btn, sizeof(btn), "%+d", q);
                    if (ImGui::SmallButton(btn))
                        apply_member_value(mv, static_cast<int64_t>(q));
                }
            }
            ImGui::EndDisabled();
            ImGui::Spacing();
            ImGui::PopID();
        }

        if (!st.stats.empty() && ImGui::CollapsingHeader(zstr_get("cheats.section.stats"))) {
            auto apply_stat = [&](const StatEntry &se, int delta) {
                adjust_target<int>(st, se, members, delta, "stat");
            };

            if (ImGui::BeginTable("##cheat_stats", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit)) {
                ImGui::TableSetupColumn(zstr_get("cheats.stats.col_stat"), ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn(zstr_get("cheats.stats.col_value"), ImGuiTableColumnFlags_WidthFixed, 68.0f);
                ImGui::TableSetupColumn(zstr_get("cheats.stats.col_step"), ImGuiTableColumnFlags_WidthFixed, 82.0f);
                ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed, 68.0f);
                ImGui::TableHeadersRow();

                for (size_t i = 0; i < st.stats.size(); i++) {
                    StatEntry &se = st.stats[i];
                    if (!se.read || !se.adjust)
                        continue;
                    ImGui::PushID(2000 + static_cast<int>(i));
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(text_of(se.label_key));

                    int current = 0;
                    const bool available = read_target(st, se, members, &current);
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    if (available && st.selected_member_id != -1)
                        ImGui::Text("%d", current);
                    else
                        ImGui::TextDisabled("--");

                    ImGui::BeginDisabled(!available);
                    ImGui::TableNextColumn();
                    ImGui::SetNextItemWidth(76.0f);
                    if (ImGui::InputInt("##step", &se.step, 0, 0))
                        se.step = std::clamp(se.step, 1, 99999);

                    ImGui::TableNextColumn();
                    if (ImGui::SmallButton("-"))
                        apply_stat(se, -se.step);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("+"))
                        apply_stat(se, se.step);
                    ImGui::EndDisabled();
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }
    }
}

void draw_cheats_panel(void *user) {
    CheatsPanelState *st = static_cast<CheatsPanelState *>(user);
    if (!st)
        return;

    if (ImGui::BeginTabBar("##cheats_tabs")) {
        if (!st->toggles.empty() && ImGui::BeginTabItem(zstr_get("cheats.tab.combat_field"))) {
            draw_toggles_tab(*st);
            ImGui::EndTabItem();
        }
        if (!st->multipliers.empty() && ImGui::BeginTabItem(zstr_get("cheats.tab.multipliers"))) {
            draw_multipliers_tab(*st);
            ImGui::EndTabItem();
        }
        if ((!st->globals.empty() || !st->member_values.empty() || !st->stats.empty() || st->heal_party) &&
            ImGui::BeginTabItem(zstr_get("cheats.tab.values"))) {
            draw_values_tab(*st);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

/* ---- The rows ---- */

template <class Entry> const Entry *entry_at(const std::vector<Entry> &list, int index) {
    return index >= 0 && index < static_cast<int>(list.size()) ? &list[static_cast<size_t>(index)] : nullptr;
}

bool values_ready(const CheatsPanelState &st) {
    return !st.values_unavailable || !st.values_unavailable(st.user);
}

/* A row of a value: where it stands, its limits and what a step adds. */
struct ValueRow {
    bool available = false;
    bool single = false; /* value is the target's; not with the whole party, whose values differ */
    bool add_only = false;
    int64_t value = 0, min = 0, max = 0;
    int step = 0;
};

bool value_row(CheatsPanelState &st, const ZdbgCheatRow &row, ValueRow *out) {
    const bool ready = values_ready(st);
    if (row.kind == ZDBG_CHEAT_ROW_GLOBAL) {
        const GlobalEntry *g = entry_at(st.globals, row.index);
        if (!g)
            return false;
        out->available = out->single = ready && g->read(st.user, &out->value);
        out->min = g->min_value;
        out->max = g->max_value;
        out->step = g->step;
        return true;
    }
    if (row.kind == ZDBG_CHEAT_ROW_MEMBER) {
        const MemberValueEntry *mv = entry_at(st.member_values, row.index);
        if (!mv)
            return false;
        out->available = ready && read_target(st, *mv, read_members(st), &out->value);
        out->add_only = mv->add_only;
        out->min = mv->min_value;
        out->max = mv->max_value;
        out->step = mv->step;
    } else if (row.kind == ZDBG_CHEAT_ROW_STAT) {
        const StatEntry *se = entry_at(st.stats, row.index);
        if (!se)
            return false;
        int value = 0;
        out->available = ready && read_target(st, *se, read_members(st), &value);
        out->value = value;
        out->min = se->min_value;
        out->max = se->max_value;
        out->step = se->step;
    } else {
        return false;
    }
    out->single = out->available && st.selected_member_id != -1;
    return true;
}

/* The place of the target among all of them (0) and the members (from 1). */
int target_place(const CheatsPanelState &st, const Members &members) {
    for (int i = 0; i < members.count; i++)
        if (members.list[i].id == st.selected_member_id)
            return i + 1;
    return 0;
}

} // namespace

bool zdbg_cheats_present(void) {
    return current_state() != nullptr;
}

int zdbg_cheats_rows(ZdbgCheatRow *out, int max) {
    CheatsPanelState *st = current_state();
    if (!st)
        return 0;
    int count = 0;
    const auto add = [&](ZdbgCheatRowKind kind, int index, const char *label, const std::string &help = "") {
        if (out && count < max)
            out[count] = {kind, index, label, help.empty() ? nullptr : help.c_str()};
        count++;
    };

    /* The values belong to a game that has been loaded. Why there are none comes first, where a list that
     * scrolls with the chosen row shows it. */
    const char *reason = st->values_unavailable ? st->values_unavailable(st->user) : nullptr;
    if (reason)
        add(ZDBG_CHEAT_ROW_NOTE, 0, reason);

    const std::pair<ZdbgCheatSection, const char *> sections[] = {{ZDBG_CHEAT_COMBAT, "cheats.section.combat"},
                                                                  {ZDBG_CHEAT_LOOT, "cheats.section.loot"},
                                                                  {ZDBG_CHEAT_FIELD, "cheats.section.field"}};
    bool any = false;
    for (const auto &section : sections) {
        bool head = false;
        for (size_t i = 0; i < st->toggles.size(); i++) {
            const ToggleEntry &t = st->toggles[i];
            if (t.section != section.first || !t.get || !t.set)
                continue;
            if (!head)
                add(ZDBG_CHEAT_ROW_HEAD, 0, section.second);
            head = any = true;
            add(ZDBG_CHEAT_ROW_TOGGLE, static_cast<int>(i), t.label_key.c_str(), t.help_key);
        }
    }
    if (any)
        add(ZDBG_CHEAT_ROW_TOGGLES_OFF, 0, "cheats.action.disable_all");

    any = false;
    for (size_t i = 0; i < st->multipliers.size(); i++) {
        const MultiplierEntry &m = st->multipliers[i];
        if (!m.get || !m.set)
            continue;
        if (!any)
            add(ZDBG_CHEAT_ROW_HEAD, 0, "cheats.tab.multipliers");
        any = true;
        add(ZDBG_CHEAT_ROW_MULTIPLIER, static_cast<int>(i), m.label_key.c_str(), m.help_key);
    }
    if (any)
        add(ZDBG_CHEAT_ROW_MULTIPLIERS_RESET, 0, "cheats.action.reset_multipliers");

    if (reason)
        return count;
    any = false;
    for (size_t i = 0; i < st->globals.size(); i++) {
        const GlobalEntry &g = st->globals[i];
        if (!g.read || !g.adjust)
            continue;
        if (!any)
            add(ZDBG_CHEAT_ROW_HEAD, 0, "cheats.section.global");
        any = true;
        add(ZDBG_CHEAT_ROW_GLOBAL, static_cast<int>(i), g.label_key.c_str(), g.help_key);
    }
    const bool members = st->list_members && (!st->member_values.empty() || !st->stats.empty());
    if (!members && !st->heal_party)
        return count;
    add(ZDBG_CHEAT_ROW_HEAD, 0, "cheats.section.party");
    const bool nobody = members && read_members(*st).count == 0;
    if (nobody)
        add(ZDBG_CHEAT_ROW_NOTE, 0, "cheats.values.no_members");
    if (st->heal_party)
        add(ZDBG_CHEAT_ROW_HEAL, 0, "cheats.action.heal_party");
    if (!members || nobody)
        return count;
    add(ZDBG_CHEAT_ROW_TARGET, 0, "cheats.target.label", "cheats.target.help");
    for (size_t i = 0; i < st->member_values.size(); i++) {
        const MemberValueEntry &mv = st->member_values[i];
        if (mv.read && mv.adjust)
            add(ZDBG_CHEAT_ROW_MEMBER, static_cast<int>(i), mv.label_key.c_str(), mv.help_key);
    }
    any = false;
    for (size_t i = 0; i < st->stats.size(); i++) {
        const StatEntry &se = st->stats[i];
        if (!se.read || !se.adjust)
            continue;
        if (!any)
            add(ZDBG_CHEAT_ROW_HEAD, 0, "cheats.section.stats");
        any = true;
        add(ZDBG_CHEAT_ROW_STAT, static_cast<int>(i), se.label_key.c_str());
    }
    return count;
}

bool zdbg_cheat_enabled(const ZdbgCheatRow *row) {
    CheatsPanelState *st = current_state();
    if (!st || !row)
        return false;
    ValueRow v;
    switch (row->kind) {
    case ZDBG_CHEAT_ROW_TOGGLE: return entry_at(st->toggles, row->index) != nullptr;
    case ZDBG_CHEAT_ROW_MULTIPLIER: return entry_at(st->multipliers, row->index) != nullptr;
    case ZDBG_CHEAT_ROW_TOGGLES_OFF:
    case ZDBG_CHEAT_ROW_MULTIPLIERS_RESET: return true;
    case ZDBG_CHEAT_ROW_HEAL: return values_ready(*st) && can_heal(*st);
    case ZDBG_CHEAT_ROW_TARGET: return values_ready(*st) && read_members(*st).count > 0;
    default: return value_row(*st, *row, &v) && v.available;
    }
}

bool zdbg_cheat_value(const ZdbgCheatRow *row, int64_t *out_value) {
    CheatsPanelState *st = current_state();
    if (!zdbg_cheat_enabled(row))
        return false;
    if (row->kind == ZDBG_CHEAT_ROW_TOGGLE) {
        *out_value = entry_at(st->toggles, row->index)->get(st->user);
        return true;
    }
    if (row->kind == ZDBG_CHEAT_ROW_MULTIPLIER) {
        *out_value = multiplier_value(*st, *entry_at(st->multipliers, row->index));
        return true;
    }
    ValueRow v;
    if (!value_row(*st, *row, &v) || !v.single)
        return false;
    *out_value = v.value;
    return true;
}

int zdbg_cheat_amount(const ZdbgCheatRow *row, bool *add_only) {
    CheatsPanelState *st = current_state();
    ValueRow v;
    if (!st || !row || !value_row(*st, *row, &v))
        return 0;
    if (add_only)
        *add_only = v.add_only;
    return v.step;
}

void zdbg_cheat_target_name(char *out, size_t size) {
    CheatsPanelState *st = current_state();
    if (!out || !size)
        return;
    out[0] = 0;
    if (!st)
        return;
    const Members members = read_members(*st);
    const int place = target_place(*st, members);
    std::snprintf(out, size, "%s", place ? member_name(members.list[place - 1]) : zstr_get("cheats.target.all_party"));
}

bool zdbg_cheat_can_step(const ZdbgCheatRow *row, int direction) {
    CheatsPanelState *st = current_state();
    if (!zdbg_cheat_enabled(row) || !direction)
        return false;
    int64_t value = 0;
    switch (row->kind) {
    case ZDBG_CHEAT_ROW_TOGGLE: return zdbg_cheat_value(row, &value) && (value != 0) != (direction > 0);
    case ZDBG_CHEAT_ROW_MULTIPLIER: {
        const MultiplierEntry &m = *entry_at(st->multipliers, row->index);
        return zdbg_cheat_value(row, &value) && (direction < 0 ? value > m.min_value : value < m.max_value);
    }
    case ZDBG_CHEAT_ROW_TARGET: {
        const Members members = read_members(*st);
        const int place = target_place(*st, members);
        return direction < 0 ? place > 0 : place < members.count;
    }
    default: break;
    }
    ValueRow v;
    if (!value_row(*st, *row, &v))
        return false;
    /* A value that is only added to has no limit here: its max can be that of one step. */
    if (v.add_only)
        return direction > 0;
    return !v.single || (direction < 0 ? v.value > v.min : v.value < v.max);
}

void zdbg_cheat_step(const ZdbgCheatRow *row, int direction) {
    CheatsPanelState *st = current_state();
    if (!zdbg_cheat_can_step(row, direction))
        return;
    switch (row->kind) {
    case ZDBG_CHEAT_ROW_TOGGLE: set_toggle(*st, *entry_at(st->toggles, row->index), direction > 0); return;
    case ZDBG_CHEAT_ROW_MULTIPLIER: {
        const MultiplierEntry &m = *entry_at(st->multipliers, row->index);
        set_multiplier(*st, m, std::clamp(multiplier_value(*st, m) + direction, m.min_value, m.max_value));
        return;
    }
    case ZDBG_CHEAT_ROW_TARGET: {
        const Members members = read_members(*st);
        const int place = std::clamp(target_place(*st, members) + direction, 0, members.count);
        st->selected_member_id = place ? members.list[place - 1].id : -1;
        return;
    }
    case ZDBG_CHEAT_ROW_GLOBAL: {
        const GlobalEntry &g = *entry_at(st->globals, row->index);
        adjust_global(*st, g, static_cast<int64_t>(g.step) * direction);
        return;
    }
    case ZDBG_CHEAT_ROW_MEMBER: {
        const MemberValueEntry &mv = *entry_at(st->member_values, row->index);
        adjust_target<int64_t>(*st, mv, read_members(*st), static_cast<int64_t>(mv.step) * direction, "value");
        return;
    }
    case ZDBG_CHEAT_ROW_STAT: {
        const StatEntry &se = *entry_at(st->stats, row->index);
        adjust_target<int>(*st, se, read_members(*st), se.step * direction, "stat");
        return;
    }
    default: return;
    }
}

bool zdbg_cheat_can_reset(const ZdbgCheatRow *row) {
    return row && (row->kind == ZDBG_CHEAT_ROW_TOGGLE || row->kind == ZDBG_CHEAT_ROW_MULTIPLIER ||
                   row->kind == ZDBG_CHEAT_ROW_TARGET);
}

void zdbg_cheat_reset(const ZdbgCheatRow *row) {
    CheatsPanelState *st = current_state();
    if (!zdbg_cheat_can_reset(row) || !zdbg_cheat_enabled(row))
        return;
    if (row->kind == ZDBG_CHEAT_ROW_TARGET) {
        st->selected_member_id = -1;
    } else if (row->kind == ZDBG_CHEAT_ROW_TOGGLE) {
        const ToggleEntry &t = *entry_at(st->toggles, row->index);
        if (t.get(st->user))
            set_toggle(*st, t, false);
    } else {
        const MultiplierEntry &m = *entry_at(st->multipliers, row->index);
        if (m.get(st->user) != 1)
            set_multiplier(*st, m, 1);
    }
}

void zdbg_cheat_run(const ZdbgCheatRow *row) {
    CheatsPanelState *st = current_state();
    if (!zdbg_cheat_enabled(row))
        return;
    if (row->kind == ZDBG_CHEAT_ROW_TOGGLES_OFF)
        disable_toggles(*st);
    else if (row->kind == ZDBG_CHEAT_ROW_MULTIPLIERS_RESET)
        reset_multipliers(*st);
    else if (row->kind == ZDBG_CHEAT_ROW_HEAL)
        heal_party(*st);
}

void zdbg_cheats_register(const ZdbgCheatsBackend *backend) {
    if (!backend || !backend->panel_id || !backend->panel_id[0])
        return;

    auto st = std::make_unique<CheatsPanelState>();
    st->panel_id = backend->panel_id;
    st->title_key = copy_str(backend->title_key ? backend->title_key : "cheats.panel.title");
    st->help_key = copy_str(backend->help_key ? backend->help_key : "cheats.panel.help");
    st->user = backend->user;
    st->values_unavailable = backend->values_unavailable;
    st->list_members = backend->list_members;
    st->heal_available = backend->heal_available;
    st->heal_party = backend->heal_party;

    for (int i = 0; i < backend->toggle_count && backend->toggles; i++) {
        const ZdbgCheatToggle &src = backend->toggles[i];
        ToggleEntry dst;
        dst.id = copy_str(src.id);
        dst.label_key = copy_str(src.label_key);
        dst.help_key = copy_str(src.help_key);
        dst.section = src.section;
        dst.get = src.get;
        dst.set = src.set;
        st->toggles.push_back(std::move(dst));
    }

    for (int i = 0; i < backend->multiplier_count && backend->multipliers; i++) {
        const ZdbgCheatMultiplier &src = backend->multipliers[i];
        MultiplierEntry dst;
        dst.id = copy_str(src.id);
        dst.label_key = copy_str(src.label_key);
        dst.help_key = copy_str(src.help_key);
        dst.min_value = src.min_value > 0 ? src.min_value : 1;
        dst.max_value = src.max_value >= dst.min_value ? src.max_value : dst.min_value;
        dst.get = src.get;
        dst.set = src.set;
        st->multipliers.push_back(std::move(dst));
    }

    for (int i = 0; i < backend->global_count && backend->globals; i++) {
        const ZdbgCheatGlobalValue &src = backend->globals[i];
        GlobalEntry dst;
        dst.id = copy_str(src.id);
        dst.label_key = copy_str(src.label_key);
        dst.help_key = copy_str(src.help_key);
        dst.min_value = src.min_value;
        dst.max_value = src.max_value;
        dst.step = src.default_step > 0 ? src.default_step : 1000;
        dst.read = src.read;
        dst.adjust = src.adjust;
        st->globals.push_back(std::move(dst));
    }

    for (int i = 0; i < backend->member_value_count && backend->member_values; i++) {
        const ZdbgCheatMemberValue &src = backend->member_values[i];
        MemberValueEntry dst;
        dst.id = copy_str(src.id);
        dst.label_key = copy_str(src.label_key);
        dst.help_key = copy_str(src.help_key);
        dst.add_only = src.add_only;
        dst.min_value = src.min_value;
        dst.max_value = src.max_value;
        dst.step = src.default_step > 0 ? src.default_step : 1000;
        dst.read = src.read;
        dst.adjust = src.adjust;
        st->member_values.push_back(std::move(dst));
    }

    for (int i = 0; i < backend->stat_count && backend->stats; i++) {
        const ZdbgCheatStat &src = backend->stats[i];
        StatEntry dst;
        dst.id = copy_str(src.id);
        dst.label_key = copy_str(src.label_key);
        dst.min_value = src.min_value;
        dst.max_value = src.max_value;
        dst.step = src.default_step > 0 ? std::clamp(src.default_step, 1, 99999) : 10;
        dst.read = src.read;
        dst.adjust = src.adjust;
        st->stats.push_back(std::move(dst));
    }

    CheatsPanelState *raw = st.get();
    panels_store()[raw->panel_id] = std::move(st);
    current_state() = raw;

    ZdbgPanelDesc panel = {};
    panel.id = raw->panel_id.c_str();
    panel.title_key = raw->title_key.c_str();
    panel.group = ZDBG_GROUP_CHEATS;
    panel.audience = ZDBG_FOR_TESTER;
    panel.help_key = raw->help_key.empty() ? nullptr : raw->help_key.c_str();
    panel.draw = draw_cheats_panel;
    panel.user = raw;
    panel.flags = 0; /* Player-facing: always visible in F1 -> Cheats without tester mode. */
    zdbg_add_panel(&panel);
}
