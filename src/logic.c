#include "logic.h"

#include <stdio.h>
#include <string.h>

static int target_key(const Settings *settings, int target)
{
    if (target < 0 || target >= J2ME_TARGET_COUNT) return 0;
    return settings_target_keycode(settings, target);
}

static void add_effect(LogicEffects *effects, LogicEffectKind kind, int value, int pressed)
{
    if (!effects || effects->count >= LOGIC_MAX_EFFECTS) return;
    effects->items[effects->count].kind = kind;
    effects->items[effects->count].value = value;
    effects->items[effects->count].pressed = pressed;
    effects->count++;
}

static int wrap_index(int value, int count)
{
    if (count <= 0) return 0;
    value %= count;
    if (value < 0) value += count;
    return value;
}

static void release_all_keys(AppLogic *logic, LogicEffects *effects)
{
    for (int target = 0; target < J2ME_TARGET_COUNT; ++target) {
        if (logic->target_refs[target] > 0) {
            int key = target_key(logic->settings, target);
            if (key != 0 && effects) add_effect(effects, LOGIC_EFFECT_J2ME_EVENT, key, 0);
        }
        logic->target_refs[target] = 0;
    }
    memset(logic->mapped_source_down, 0, sizeof(logic->mapped_source_down));
    memset(logic->source_order, 0, sizeof(logic->source_order));
    memset(logic->target_order, 0, sizeof(logic->target_order));
    logic->next_source_order = 0;
}

/*
 * Recompute the complete set of J2ME keys from the physical buttons still
 * held while a MIDlet runs:
 *   - one key per distinct target, reference counted over every source;
 *   - orthogonal directions (DOWN+RIGHT) stay simultaneous;
 *   - opposite directions (LEFT vs RIGHT, UP vs DOWN) resolve by newest
 *     press and automatically restore the older held side on release;
 *   - a MIDlet that keeps only the latest key gets the older held key
 *     re-pressed when the newer one is released (key-stack fallback);
 *   - nothing is ever synthesized: only mapped targets are sent, so e.g. a
 *     stick diagonal holds exactly its two mapped keys.
 */
static unsigned int newest_in_group(const int *refs, const unsigned int *order, const int *targets, int count)
{
    unsigned int newest = 0;
    for (int i = 0; i < count; ++i) {
        int target = targets[i];
        if (refs[target] > 0 && order[target] > newest) newest = order[target];
    }
    return newest;
}

static void clear_group(int *refs, const int *targets, int count)
{
    for (int i = 0; i < count; ++i) refs[targets[i]] = 0;
}

static void recompute_program_targets(AppLogic *logic, LogicEffects *effects, bool allow_restore)
{
    int next_refs[J2ME_TARGET_COUNT] = {0};
    unsigned int newest_order[J2ME_TARGET_COUNT] = {0};
    for (int source = 0; source < MAP_SOURCE_COUNT; ++source) {
        if (!logic->mapped_source_down[source] || !logic->settings) continue;
        int target = settings_selected_mapping(logic->settings, source);
        if (target < 0 || target >= J2ME_TARGET_COUNT || target == J2ME_TARGET_NONE) continue;
        ++next_refs[target];
        if (logic->source_order[source] > newest_order[target]) newest_order[target] = logic->source_order[source];
    }

    static const int up_targets[] = {J2ME_TARGET_UP, J2ME_TARGET_KEY_2};
    static const int down_targets[] = {J2ME_TARGET_DOWN, J2ME_TARGET_KEY_8};
    static const int left_targets[] = {J2ME_TARGET_LEFT, J2ME_TARGET_KEY_4};
    static const int right_targets[] = {J2ME_TARGET_RIGHT, J2ME_TARGET_KEY_6};
    unsigned int up_order = newest_in_group(next_refs, newest_order, up_targets, 2);
    unsigned int down_order = newest_in_group(next_refs, newest_order, down_targets, 2);
    unsigned int left_order = newest_in_group(next_refs, newest_order, left_targets, 2);
    unsigned int right_order = newest_in_group(next_refs, newest_order, right_targets, 2);
    if (up_order && down_order) {
        if (up_order > down_order) {
            clear_group(next_refs, down_targets, 2);
            down_order = 0;
        } else {
            clear_group(next_refs, up_targets, 2);
            up_order = 0;
        }
    }
    if (left_order && right_order) {
        if (left_order > right_order) {
            clear_group(next_refs, right_targets, 2);
            right_order = 0;
        } else {
            clear_group(next_refs, left_targets, 2);
            left_order = 0;
        }
    }

    bool deactivated = false;
    unsigned int deactivated_order = 0;
    /* Releases first, then presses, so a conflicting change ends with the
     * newly active direction pressed last. */
    for (int target = 0; target < J2ME_TARGET_COUNT; ++target) {
        if (logic->target_refs[target] > 0 && next_refs[target] == 0) {
            int key = target_key(logic->settings, target);
            if (key != 0) add_effect(effects, LOGIC_EFFECT_J2ME_EVENT, key, 0);
            deactivated = true;
            if (logic->target_order[target] > deactivated_order) deactivated_order = logic->target_order[target];
        }
    }

    bool press_target[J2ME_TARGET_COUNT] = {false};
    for (int target = 0; target < J2ME_TARGET_COUNT; ++target) {
        if (logic->target_refs[target] == 0 && next_refs[target] > 0) press_target[target] = true;
    }
    if (allow_restore && deactivated && deactivated_order > 0) {
        int restore_target = -1;
        unsigned int best = 0;
        for (int target = 0; target < J2ME_TARGET_COUNT; ++target) {
            if (next_refs[target] == 0 || newest_order[target] > deactivated_order) continue;
            if (restore_target < 0 || newest_order[target] > best) {
                restore_target = target;
                best = newest_order[target];
            }
        }
        if (restore_target >= 0 && logic->target_refs[restore_target] > 0) press_target[restore_target] = true;
    }

    bool emitted[J2ME_TARGET_COUNT] = {false};
    for (;;) {
        int pick = -1;
        unsigned int pick_order = 0;
        for (int target = 0; target < J2ME_TARGET_COUNT; ++target) {
            if (!press_target[target] || emitted[target]) continue;
            if (pick < 0 || newest_order[target] < pick_order) {
                pick = target;
                pick_order = newest_order[target];
            }
        }
        if (pick < 0) break;
        emitted[pick] = true;
        int key = target_key(logic->settings, pick);
        if (key != 0) add_effect(effects, LOGIC_EFFECT_J2ME_EVENT, key, 1);
    }
    for (int target = 0; target < J2ME_TARGET_COUNT; ++target) {
        logic->target_refs[target] = next_refs[target];
        logic->target_order[target] = next_refs[target] > 0 ? newest_order[target] : 0;
    }
}

static void program_press(AppLogic *logic, int pad, LogicEffects *effects)
{
    if (pad < 0 || pad >= MAP_SOURCE_COUNT || logic->mapped_source_down[pad]) return;
    logic->mapped_source_down[pad] = true;
    if (++logic->next_source_order == 0) ++logic->next_source_order;
    logic->source_order[pad] = logic->next_source_order;
    recompute_program_targets(logic, effects, false);
}

static void program_release(AppLogic *logic, int pad, LogicEffects *effects)
{
    if (pad < 0 || pad >= MAP_SOURCE_COUNT || !logic->mapped_source_down[pad]) return;
    logic->mapped_source_down[pad] = false;
    logic->source_order[pad] = 0;
    recompute_program_targets(logic, effects, true);
}

void logic_init(AppLogic *logic, Settings *settings, int program_count, bool running)
{
    if (!logic) return;
    memset(logic, 0, sizeof(*logic));
    logic->settings = settings;
    logic->screen = running ? APP_SCREEN_RUNNING : APP_SCREEN_LIBRARY;
    logic->overlay = OVERLAY_NONE;
    logic->program_count = program_count > 0 ? program_count : 0;
    logic->program_focus = 0;
    logic->phone_focus = 0;
}

void logic_set_library(AppLogic *logic, int program_count)
{
    if (!logic) return;
    logic->screen = APP_SCREEN_LIBRARY;
    logic->overlay = OVERLAY_NONE;
    logic->program_count = program_count > 0 ? program_count : 0;
    logic->dir_focus = 0;
    logic->dir_count = 0;
    if (logic->program_focus >= logic->program_count) logic->program_focus = logic->program_count > 0 ? logic->program_count - 1 : 0;
    release_all_keys(logic, NULL);
    memset(logic->pad_down, 0, sizeof(logic->pad_down));
}

void logic_set_running(AppLogic *logic)
{
    if (!logic) return;
    logic->screen = APP_SCREEN_RUNNING;
    logic->overlay = OVERLAY_NONE;
    logic->dir_focus = 0;
    logic->dir_count = 0;
    release_all_keys(logic, NULL);
    memset(logic->pad_down, 0, sizeof(logic->pad_down));
}

void logic_update_program_count(AppLogic *logic, int program_count)
{
    if (!logic) return;
    logic->program_count = program_count > 0 ? program_count : 0;
    if (logic->program_focus >= logic->program_count) logic->program_focus = logic->program_count > 0 ? logic->program_count - 1 : 0;
}

void logic_set_directory_count(AppLogic *logic, int dir_count)
{
    if (!logic) return;
    logic->dir_count = dir_count > 0 ? dir_count : 0;
    if (logic->dir_focus >= logic->dir_count) logic->dir_focus = logic->dir_count > 0 ? logic->dir_count - 1 : 0;
}

void logic_move_program_focus(AppLogic *logic, int delta)
{
    if (!logic || logic->program_count <= 0) return;
    logic->program_focus = wrap_index(logic->program_focus + delta, logic->program_count);
}

int logic_mapping_count(void) { return MAP_SOURCE_COUNT; }
int logic_picker_count(void) { return J2ME_TARGET_CHOICE_COUNT; }

int logic_effective_pad(int pad, bool swap_ab)
{
    if (!swap_ab) return pad;
    if (pad == PAD_A) return PAD_B;
    if (pad == PAD_B) return PAD_A;
    return pad;
}

void logic_direction_keys(const DirectionState *state, const unsigned int order[4], bool out[4])
{
    for (int d = 0; d < 4; ++d) out[d] = state->committed[d];
    if (out[0] && out[1]) out[order[0] > order[1] ? 1 : 0] = false;
    if (out[2] && out[3]) out[order[2] > order[3] ? 2 : 3] = false;
    if (state->blocked && (out[0] || out[1]) && (out[2] || out[3])) {
        unsigned int newest_x = out[0] ? order[0] : 0;
        if (out[1] && order[1] > newest_x) newest_x = order[1];
        unsigned int newest_y = out[2] ? order[2] : 0;
        if (out[3] && order[3] > newest_y) newest_y = order[3];
        if (newest_y >= newest_x) {
            out[0] = out[1] = false;
        } else {
            out[2] = out[3] = false;
        }
    }
}

int logic_sdl_ab_to_pad(bool sdl_button_a)
{
    /* SDL south button == PAD_A on current Gizlet OS (east == PAD_B). */
    return sdl_button_a ? PAD_A : PAD_B;
}

int logic_mapping_visible_first(const AppLogic *logic, int visible_rows)
{
    if (!logic || visible_rows <= 0) return 0;
    int first = logic->mapping_focus - visible_rows / 2;
    if (first < 0) first = 0;
    if (first + visible_rows > MAP_SOURCE_COUNT) first = MAP_SOURCE_COUNT - visible_rows;
    if (first < 0) first = 0;
    return first;
}

int logic_display_visible_first(const AppLogic *logic, int visible_rows)
{
    if (!logic || visible_rows <= 0) return 0;
    int first = logic->display_focus - visible_rows / 2;
    if (first < 0) first = 0;
    if (first + visible_rows > DISPLAY_FIELD_COUNT) first = DISPLAY_FIELD_COUNT - visible_rows;
    if (first < 0) first = 0;
    return first;
}

int logic_picker_visible_first(const AppLogic *logic, int visible_rows)
{
    if (!logic || visible_rows <= 0) return 0;
    int first = logic->picker_focus - visible_rows / 2;
    if (first < 0) first = 0;
    if (first + visible_rows > J2ME_TARGET_CHOICE_COUNT) first = J2ME_TARGET_CHOICE_COUNT - visible_rows;
    if (first < 0) first = 0;
    return first;
}

static void open_root_menu(AppLogic *logic, LogicEffects *effects)
{
    release_all_keys(logic, effects);
    logic->overlay = OVERLAY_ROOT_MENU;
    logic->root_focus = 0;
    logic->overlay_back = 0;
}

static void start_pressed(AppLogic *logic, LogicEffects *effects)
{
    /* START asks whether to leave the running MIDlet and return to the
     * library.  It never restarts the emulator in place. */
    if (logic->screen != APP_SCREEN_RUNNING) return;
    if (logic->overlay == OVERLAY_CONFIRM_HOME) return;
    release_all_keys(logic, effects);
    logic->overlay = OVERLAY_CONFIRM_HOME;
}

static void toggle_overlay_from_select(AppLogic *logic, LogicEffects *effects)
{
    if (logic->overlay == OVERLAY_ROOT_MENU) {
        logic->overlay = OVERLAY_NONE;
        return;
    }
    open_root_menu(logic, effects);
}

static void change_display_setting(AppLogic *logic, int field, int direction, LogicEffects *effects)
{
    Settings *s = logic->settings;
    if (!s) return;
    if (field == 0) s->position = wrap_index(s->position + direction, DISPLAY_POSITION_COUNT);
    else if (field == 1) s->mode = wrap_index(s->mode + direction, DISPLAY_MODE_COUNT);
    else if (field == 2) s->screen_size = wrap_index(s->screen_size + direction, SCREEN_SIZE_CHOICE_COUNT);
    else if (field == 3) s->orientation = wrap_index(s->orientation + direction, DISPLAY_ORIENTATION_COUNT);
    else if (field == 4) s->frame_rate = wrap_index(s->frame_rate + direction, FRAME_RATE_CHOICE_COUNT);
    else if (field == 5) s->speed = wrap_index(s->speed + direction, GAME_SPEED_CHOICE_COUNT);
    else if (field == 6) s->hd = wrap_index(s->hd + direction, HD_RENDER_CHOICE_COUNT);
    else s->lcd_filter = wrap_index(s->lcd_filter + direction, LCD_FILTER_CHOICE_COUNT);
    add_effect(effects, LOGIC_EFFECT_SAVE_SETTINGS, 0, 0);
}

static void handle_root(AppLogic *logic, int pad, LogicEffects *effects)
{
    if (pad == PAD_DPAD_UP) logic->root_focus = wrap_index(logic->root_focus - 1, LOGIC_ROOT_ITEMS);
    else if (pad == PAD_DPAD_DOWN) logic->root_focus = wrap_index(logic->root_focus + 1, LOGIC_ROOT_ITEMS);
    else if (pad == PAD_B) logic->overlay = OVERLAY_NONE;
    else if (pad == PAD_A) {
        switch (logic->root_focus) {
            case ROOT_DISPLAY: logic->overlay_back = 0; logic->overlay = OVERLAY_DISPLAY_SETTINGS; break;
            case ROOT_MAPPING: logic->overlay_back = 0; logic->overlay = OVERLAY_MAPPING_LIST; break;
            case ROOT_PHONE:
                logic->phone_focus = 0;
                logic->overlay = OVERLAY_PHONE_SETTINGS;
                break;
            case ROOT_ABOUT: add_effect(effects, LOGIC_EFFECT_REFRESH_PROGRAMS, 0xAB0, 0); break;
            default:
                logic->overlay = logic->screen == APP_SCREEN_RUNNING ? OVERLAY_CONFIRM_EXIT_GAME : OVERLAY_CONFIRM_EXIT_APP;
                break;
        }
    }
}

static void handle_directory_picker(AppLogic *logic, int pad, LogicEffects *effects)
{
    if (logic->dir_count <= 0) {
        if (pad == PAD_B) logic->overlay = OVERLAY_ROOT_MENU;
        return;
    }
    if (pad == PAD_DPAD_UP) logic->dir_focus = wrap_index(logic->dir_focus - 1, logic->dir_count);
    else if (pad == PAD_DPAD_DOWN) logic->dir_focus = wrap_index(logic->dir_focus + 1, logic->dir_count);
    else if (pad == PAD_A) add_effect(effects, LOGIC_EFFECT_DIRECTORY_ACTIVATE, logic->dir_focus, 0);
    else if (pad == PAD_B) logic->overlay = OVERLAY_ROOT_MENU;
}

static void handle_display(AppLogic *logic, int pad, LogicEffects *effects)
{
    if (pad == PAD_DPAD_UP) logic->display_focus = wrap_index(logic->display_focus - 1, DISPLAY_FIELD_COUNT);
    else if (pad == PAD_DPAD_DOWN) logic->display_focus = wrap_index(logic->display_focus + 1, DISPLAY_FIELD_COUNT);
    else if (pad == PAD_DPAD_LEFT) change_display_setting(logic, logic->display_focus, -1, effects);
    else if (pad == PAD_DPAD_RIGHT || pad == PAD_A) change_display_setting(logic, logic->display_focus, 1, effects);
    else if (pad == PAD_B) {
        logic->overlay = logic->overlay_back ? logic->overlay_back : OVERLAY_ROOT_MENU;
        logic->overlay_back = 0;
    }
}

static void open_mapping_picker(AppLogic *logic)
{
    int current = settings_selected_mapping(logic->settings, logic->mapping_focus);
    logic->picker_focus = current == J2ME_TARGET_NONE ? J2ME_TARGET_NONE : current;
    logic->overlay = OVERLAY_MAPPING_PICKER;
}

static void handle_mapping(AppLogic *logic, int pad, LogicEffects *effects)
{
    if (pad == PAD_DPAD_UP) logic->mapping_focus = wrap_index(logic->mapping_focus - 1, MAP_SOURCE_COUNT);
    else if (pad == PAD_DPAD_DOWN) logic->mapping_focus = wrap_index(logic->mapping_focus + 1, MAP_SOURCE_COUNT);
    else if (pad == PAD_A) open_mapping_picker(logic);
    else if (pad == PAD_X) {
        settings_reset_mappings(logic->settings);
        add_effect(effects, LOGIC_EFFECT_SAVE_SETTINGS, 0, 0);
    } else if (pad == PAD_B) {
        logic->overlay = logic->overlay_back ? logic->overlay_back : OVERLAY_ROOT_MENU;
        logic->overlay_back = 0;
    }
}

static void handle_picker(AppLogic *logic, int pad, LogicEffects *effects)
{
    if (pad == PAD_DPAD_UP) logic->picker_focus = wrap_index(logic->picker_focus - 1, J2ME_TARGET_CHOICE_COUNT);
    else if (pad == PAD_DPAD_DOWN) logic->picker_focus = wrap_index(logic->picker_focus + 1, J2ME_TARGET_CHOICE_COUNT);
    else if (pad == PAD_A) {
        settings_set_mapping(logic->settings, logic->mapping_focus, logic->picker_focus);
        add_effect(effects, LOGIC_EFFECT_SAVE_SETTINGS, 0, 0);
        logic->overlay = OVERLAY_MAPPING_LIST;
    } else if (pad == PAD_B) {
        logic->overlay = OVERLAY_MAPPING_LIST;
    }
}

static void handle_phone(AppLogic *logic, int pad, LogicEffects *effects)
{
    /* v1.5.21: only two rows here (phone model, volume).  The frame rate is
     * set in 显示设置 only. */
    if (pad == PAD_DPAD_UP) logic->phone_focus = wrap_index(logic->phone_focus - 1, 2);
    else if (pad == PAD_DPAD_DOWN) logic->phone_focus = wrap_index(logic->phone_focus + 1, 2);
    else if (pad == PAD_DPAD_LEFT || pad == PAD_DPAD_RIGHT || pad == PAD_A) {
        Settings *s = logic->settings;
        if (!s) return;
        int direction = pad == PAD_DPAD_LEFT ? -1 : 1;
        if (pad == PAD_A) direction = 1;
        if (logic->phone_focus == 0) s->phone = wrap_index(s->phone + direction, PHONE_MODE_COUNT);
        else {
            s->volume += direction * 10;
            if (s->volume < 0) s->volume = 0;
            if (s->volume > 100) s->volume = 100;
        }
        add_effect(effects, LOGIC_EFFECT_SAVE_SETTINGS, 0, 0);
        add_effect(effects, LOGIC_EFFECT_APPLY_DEVICE, 0, 0);
    } else if (pad == PAD_B) {
        logic->overlay = OVERLAY_ROOT_MENU;
    }
}

/* 0/1 favourites, 2 game-specific config, 3 sort, 4 delete, 5 back. */
#define PROGRAM_MENU_ITEMS 6

/* Per-game configuration submenu: [0] enable switch, [1] display settings,
 * [2] key mapping.  With the switch OFF the game uses the global settings. */
#define GAME_CONFIG_ITEMS 3

static void handle_game_config(AppLogic *logic, int pad, LogicEffects *effects)
{
    if (pad == PAD_DPAD_UP) {
        logic->game_config_focus = wrap_index(logic->game_config_focus - 1, GAME_CONFIG_ITEMS);
    } else if (pad == PAD_DPAD_DOWN) {
        logic->game_config_focus = wrap_index(logic->game_config_focus + 1, GAME_CONFIG_ITEMS);
    } else if (pad == PAD_B) {
        logic->overlay = OVERLAY_PROGRAM_MENU;
    } else if (logic->game_config_focus == 0 &&
               (pad == PAD_A || pad == PAD_DPAD_LEFT || pad == PAD_DPAD_RIGHT)) {
        logic->game_config_enabled = !logic->game_config_enabled;
        add_effect(effects, LOGIC_EFFECT_SAVE_SETTINGS, 0, 0);
    } else if (pad == PAD_A) {
        if (logic->program_count <= 0) return;
        logic->overlay_back = OVERLAY_GAME_CONFIG;
        if (logic->game_config_focus == 1) {
            logic->display_focus = 0;
            logic->overlay = OVERLAY_DISPLAY_SETTINGS;
        } else if (logic->game_config_focus == 2) {
            logic->mapping_focus = 0;
            logic->overlay = OVERLAY_MAPPING_LIST;
        }
    }
}

static void handle_program_menu(AppLogic *logic, int pad, LogicEffects *effects)
{
    if (pad == PAD_DPAD_UP) {
        logic->program_menu_focus = wrap_index(logic->program_menu_focus - 1, PROGRAM_MENU_ITEMS);
    } else if (pad == PAD_DPAD_DOWN) {
        logic->program_menu_focus = wrap_index(logic->program_menu_focus + 1, PROGRAM_MENU_ITEMS);
    } else if (pad == PAD_B) {
        logic->overlay = OVERLAY_NONE;
    } else if (pad == PAD_A) {
        switch (logic->program_menu_focus) {
            case 0:
            case 1:
                if (logic->program_count > 0) {
                    add_effect(effects, LOGIC_EFFECT_SET_FAVORITE, logic->program_menu_focus == 0 ? 1 : 0, 0);
                    logic->overlay = OVERLAY_NONE;
                }
                break;
            case 2:
                if (logic->program_count > 0) {
                    logic->game_config_focus = 0;
                    logic->overlay = OVERLAY_GAME_CONFIG;
                }
                break;
            case 3:
                logic->program_sort_focus = logic->settings && settings_valid_sort_mode(logic->settings->sort_mode)
                                                ? logic->settings->sort_mode : PROGRAM_SORT_NAME_ASC;
                logic->overlay = OVERLAY_PROGRAM_SORT;
                break;
            case 4:
                if (logic->program_count > 0) logic->overlay = OVERLAY_CONFIRM_DELETE_PROGRAM;
                break;
            default:
                logic->overlay = OVERLAY_NONE;
                break;
        }
    }
}

static void handle_program_sort(AppLogic *logic, int pad, LogicEffects *effects)
{
    if (pad == PAD_DPAD_UP) {
        logic->program_sort_focus = wrap_index(logic->program_sort_focus - 1, PROGRAM_SORT_COUNT);
    } else if (pad == PAD_DPAD_DOWN) {
        logic->program_sort_focus = wrap_index(logic->program_sort_focus + 1, PROGRAM_SORT_COUNT);
    } else if (pad == PAD_A) {
        int mode = logic->program_sort_focus;
        if (!settings_valid_sort_mode(mode)) mode = PROGRAM_SORT_NAME_ASC;
        if (logic->settings) logic->settings->sort_mode = mode;
        add_effect(effects, LOGIC_EFFECT_SET_PROGRAM_SORT, mode, 0);
        add_effect(effects, LOGIC_EFFECT_SAVE_SETTINGS, 0, 0);
        logic->overlay = OVERLAY_NONE;
    } else if (pad == PAD_B) {
        logic->overlay = OVERLAY_PROGRAM_MENU;
    }
}

static void handle_delete_program_confirm(AppLogic *logic, int pad, LogicEffects *effects)
{
    if (pad == PAD_A) {
        if (logic->program_count > 0) add_effect(effects, LOGIC_EFFECT_DELETE_PROGRAM, logic->program_focus, 0);
        logic->overlay = OVERLAY_NONE;
    } else if (pad == PAD_B) {
        logic->overlay = OVERLAY_PROGRAM_MENU;
    }
}

static void handle_ui_press(AppLogic *logic, int pad, LogicEffects *effects)
{
    switch (logic->overlay) {
        case OVERLAY_ROOT_MENU: handle_root(logic, pad, effects); break;
        case OVERLAY_DISPLAY_SETTINGS: handle_display(logic, pad, effects); break;
        case OVERLAY_PHONE_SETTINGS: handle_phone(logic, pad, effects); break;
        case OVERLAY_MAPPING_LIST: handle_mapping(logic, pad, effects); break;
        case OVERLAY_MAPPING_PICKER: handle_picker(logic, pad, effects); break;
        case OVERLAY_DIRECTORY_PICKER: handle_directory_picker(logic, pad, effects); break;
        case OVERLAY_CONFIRM_EXIT_GAME:
            if (pad == PAD_A) {
                logic->overlay = OVERLAY_NONE;
                add_effect(effects, LOGIC_EFFECT_EXIT_GAME, 0, 0);
            } else if (pad == PAD_B) logic->overlay = OVERLAY_ROOT_MENU;
            break;
        case OVERLAY_CONFIRM_EXIT_APP:
            if (pad == PAD_A) {
                logic->overlay = OVERLAY_NONE;
                add_effect(effects, LOGIC_EFFECT_EXIT_APP, 0, 0);
            } else if (pad == PAD_B) logic->overlay = OVERLAY_ROOT_MENU;
            break;
        case OVERLAY_CONFIRM_HOME:
            if (pad == PAD_A) {
                logic->overlay = OVERLAY_NONE;
                add_effect(effects, LOGIC_EFFECT_EXIT_GAME, 0, 0);
            } else if (pad == PAD_B) {
                logic->overlay = OVERLAY_NONE;
            }
            break;
        case OVERLAY_PROGRAM_MENU: handle_program_menu(logic, pad, effects); break;
        case OVERLAY_PROGRAM_SORT: handle_program_sort(logic, pad, effects); break;
        case OVERLAY_CONFIRM_DELETE_PROGRAM: handle_delete_program_confirm(logic, pad, effects); break;
        case OVERLAY_GAME_CONFIG: handle_game_config(logic, pad, effects); break;
        default: break;
    }
}

void logic_handle_button(AppLogic *logic, int pad, bool pressed, LogicEffects *effects)
{
    if (!logic || pad < 0 || pad >= PAD_COUNT) return;
    if (effects) memset(effects, 0, sizeof(*effects));
    bool was_down = logic->pad_down[pad];
    if (pressed) {
        if (was_down) return;
        logic->pad_down[pad] = true;
        if (pad == PAD_SELECT) {
            toggle_overlay_from_select(logic, effects);
            return;
        }
        if (pad == PAD_START) {
            start_pressed(logic, effects);
            return;
        }
        if (logic->overlay != OVERLAY_NONE) {
            handle_ui_press(logic, pad, effects);
            return;
        }
        if (logic->screen == APP_SCREEN_RUNNING) {
            program_press(logic, pad, effects);
            return;
        }
        if (pad == PAD_X) {
            /* v0.2.4: X is contextual in the library.  All games = rescan the
             * folders; Favorites = remove the focused favourite; History =
             * clear the whole play history.  (The old code always refreshed,
             * which on the Favorites/History tabs looked like nothing happened
             * unless files had changed on disk.) */
            if (logic->library_tab == LIBRARY_TAB_FAVORITES)
                add_effect(effects, LOGIC_EFFECT_UNFAVORITE_FOCUSED, logic->program_focus, 0);
            else if (logic->library_tab == LIBRARY_TAB_HISTORY)
                add_effect(effects, LOGIC_EFFECT_CLEAR_HISTORY, 0, 0);
            else
                add_effect(effects, LOGIC_EFFECT_REFRESH_PROGRAMS, 0, 0);
            return;
        }
        if (pad == PAD_Y) {
            logic->overlay = OVERLAY_PROGRAM_MENU;
            logic->program_menu_focus = 0;
            return;
        }
        /* v0.1.7: library tabs are switched with L2 (left) and R2 (right);
         * L1/R1 page through the list. */
        if (pad == PAD_L2 || pad == PAD_R2) {
            int dir = pad == PAD_R2 ? 1 : -1;
            logic->library_tab = wrap_index(logic->library_tab + dir, LIBRARY_TAB_COUNT);
            logic->program_focus = 0;
            add_effect(effects, LOGIC_EFFECT_LIBRARY_TAB, logic->library_tab, 0);
            return;
        }
        if (pad == PAD_L1 || pad == PAD_R1) {
            if (logic->program_count > 0) {
                int delta = pad == PAD_R1 ? LOGIC_LIBRARY_PAGE_ROWS : -LOGIC_LIBRARY_PAGE_ROWS;
                logic->program_focus = wrap_index(logic->program_focus + delta, logic->program_count);
            }
            return;
        }
        if (logic->program_count > 0) {
            if (pad == PAD_DPAD_UP) logic->program_focus = wrap_index(logic->program_focus - 1, logic->program_count);
            else if (pad == PAD_DPAD_DOWN) logic->program_focus = wrap_index(logic->program_focus + 1, logic->program_count);
            else if (pad == PAD_A) add_effect(effects, LOGIC_EFFECT_LOAD_PROGRAM, logic->program_focus, 0);
        }
        return;
    }

    if (!was_down) return;
    logic->pad_down[pad] = false;
    if (logic->overlay == OVERLAY_NONE && logic->screen == APP_SCREEN_RUNNING && pad < MAP_SOURCE_COUNT) {
        program_release(logic, pad, effects);
    }
}
