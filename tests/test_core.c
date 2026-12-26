/*
 * EasyJ2me pure-C unit tests (settings, layout, menu state machine).
 * No SDL or JVM is required: compile with tests/test_core.c + settings.c +
 * layout.c + logic.c.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "layout.h"
#include "logic.h"
#include "settings.h"

static int failures = 0;
static int checks = 0;

#define CHECK(cond, what) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, what); \
    } \
} while (0)

static void test_settings_defaults_and_roundtrip(void)
{
    Settings s;
    settings_defaults(&s);
    CHECK(s.mode == DISPLAY_MODE_AUTO, "default display mode is fit");
    CHECK(s.phone == PHONE_GENERAL, "default phone layout is General (通用)");
    CHECK(settings_selected_mapping(&s, PAD_A) == J2ME_TARGET_SOFTRIGHT, "A sends right softkey by default");
    CHECK(settings_selected_mapping(&s, PAD_B) == J2ME_TARGET_OK, "B sends OK by default");
    CHECK(settings_selected_mapping(&s, PAD_DPAD_UP) == J2ME_TARGET_UP, "D-pad up sends up");
    CHECK(settings_selected_mapping(&s, PAD_LSTICK_RIGHT) == J2ME_TARGET_KEY_6, "left stick right sends 6");
    CHECK(s.mapping[PAD_L1] == J2ME_TARGET_KEY_1 && s.mapping[PAD_R1] == J2ME_TARGET_KEY_3,
          "L1/R1 default to the 1 and 3 number keys");
    CHECK(s.mapping[PAD_L2] == J2ME_TARGET_KEY_7 && s.mapping[PAD_R2] == J2ME_TARGET_KEY_9,
          "L2/R2 default to the 7 and 9 number keys");
    CHECK(s.mapping[PAD_RSTICK_LEFT] == J2ME_TARGET_STAR && s.mapping[PAD_RSTICK_RIGHT] == J2ME_TARGET_POUND,
          "right stick left/right default to * and #");
    CHECK(s.mapping[PAD_X] == J2ME_TARGET_KEY_0 && s.mapping[PAD_L3] == J2ME_TARGET_KEY_5,
          "X and L3 keep the 0 and 5 number keys");
    CHECK(settings_valid_mapping(J2ME_TARGET_NONE), "unmapped is a valid target");

    s.position = DISPLAY_POSITION_BOTTOM;
    s.mode = DISPLAY_MODE_INTEGER_3X;
    s.orientation = DISPLAY_ORIENTATION_90;
    s.sort_mode = PROGRAM_SORT_SIZE_DESC;
    s.frame_rate = FRAME_RATE_30;
    s.speed = GAME_SPEED_3X;
    s.hd = HD_RENDER_3X;
    s.lcd_filter = LCD_FILTER_OFF;
    s.phone = PHONE_SIEMENS;
    s.volume = 65;
    snprintf(s.data_dir, sizeof(s.data_dir), "/home/games");
    snprintf(s.last_jar, sizeof(s.last_jar), "games/bean.jar");
    settings_set_mapping(&s, PAD_A, J2ME_TARGET_KEY_5);
    CHECK(settings_save(&s, "test_settings.ini"), "settings save");

    Settings loaded;
    settings_defaults(&loaded);
    CHECK(settings_load(&loaded, "test_settings.ini"), "settings load");
    CHECK(loaded.position == DISPLAY_POSITION_BOTTOM, "position roundtrip");
    CHECK(loaded.mode == DISPLAY_MODE_INTEGER_3X, "mode roundtrip");
    CHECK(loaded.orientation == DISPLAY_ORIENTATION_90, "orientation roundtrip");
    CHECK(loaded.sort_mode == PROGRAM_SORT_SIZE_DESC, "sort roundtrip");
    CHECK(loaded.frame_rate == FRAME_RATE_30, "frame rate roundtrip");
    CHECK(loaded.speed == GAME_SPEED_3X, "game speed roundtrip");
    CHECK(settings_speed_factor(GAME_SPEED_1X) == 1 && settings_speed_factor(GAME_SPEED_4X) == 4,
          "game speed factor is 1x..4x");
    CHECK(!settings_valid_speed(GAME_SPEED_CHOICE_COUNT), "out-of-range game speed is rejected");
    CHECK(strcmp(settings_speed_label(GAME_SPEED_1X, false), "1x") == 0, "1x is the default label");
    CHECK(loaded.hd == HD_RENDER_3X, "HD render roundtrip");
    CHECK(settings_hd_factor(HD_RENDER_1X) == 1 && settings_hd_factor(HD_RENDER_4X) == 4,
          "HD render factor is 1x..4x");
    CHECK(!settings_valid_hd(HD_RENDER_CHOICE_COUNT), "out-of-range HD render is rejected");
    CHECK(strcmp(settings_hd_label(HD_RENDER_2X, false), "2x") == 0, "2x is the HD render label");
    {
        Settings fresh;
        settings_defaults(&fresh);
        CHECK(fresh.hd == HD_RENDER_2X, "HD render defaults to 2x");
        CHECK(fresh.lcd_filter == LCD_FILTER_SMOOTH, "picture filter defaults to smooth");
    }
    CHECK(loaded.lcd_filter == LCD_FILTER_OFF, "picture filter roundtrip");
    CHECK(settings_valid_lcd_filter(LCD_FILTER_OFF) && settings_valid_lcd_filter(LCD_FILTER_SMOOTH) &&
          !settings_valid_lcd_filter(LCD_FILTER_CHOICE_COUNT), "picture filter values are validated");
    CHECK(strcmp(settings_lcd_filter_label(LCD_FILTER_SMOOTH, false), "细腻") == 0 &&
          strcmp(settings_lcd_filter_label(LCD_FILTER_OFF, true), "Off") == 0,
          "picture filter labels");
    CHECK(loaded.phone == PHONE_SIEMENS, "phone roundtrip");
    CHECK(loaded.volume == 65, "volume roundtrip");
    CHECK(strcmp(loaded.data_dir, "/home/games") == 0, "data dir roundtrip");
    CHECK(strcmp(loaded.last_jar, "games/bean.jar") == 0, "last jar roundtrip");
    CHECK(settings_selected_mapping(&loaded, PAD_A) == J2ME_TARGET_KEY_5, "mapping roundtrip");
    remove("test_settings.ini");
    CHECK(settings_frame_cap(FRAME_RATE_AUTO) == 0, "auto has no cap");
    CHECK(settings_frame_cap(FRAME_RATE_15) == 15, "15 fps cap");

    s.phone = PHONE_STANDARD;
    CHECK(settings_target_keycode(&s, J2ME_TARGET_OK) == 53, "Standard: OK maps to J2ME KEY_NUM5 (53)");
    CHECK(settings_target_keycode(&s, J2ME_TARGET_SOFTLEFT) == -6, "Standard: left softkey maps to Nokia SOFT1 (-6)");
    CHECK(settings_target_keycode(&s, J2ME_TARGET_POUND) == 35, "pound maps to Canvas KEY_POUND (35)");
    CHECK(settings_target_keycode(&s, J2ME_TARGET_UP) == 50 && settings_target_keycode(&s, J2ME_TARGET_DOWN) == 56 &&
          settings_target_keycode(&s, J2ME_TARGET_LEFT) == 52 && settings_target_keycode(&s, J2ME_TARGET_RIGHT) == 54,
          "Standard: d-pad maps to the J2ME KEY_NUM2/8/4/6 codes");
    CHECK(settings_target_keycode(&s, J2ME_TARGET_STAR) == 42, "star maps to Canvas KEY_STAR (42)");
    CHECK(settings_target_keycode(&s, J2ME_TARGET_NONE) == 0, "unmapped sends nothing");

    settings_defaults(&s);
    CHECK(s.phone == PHONE_GENERAL, "default phone model is General (通用)");
    CHECK(settings_target_keycode(&s, J2ME_TARGET_UP) == -1 && settings_target_keycode(&s, J2ME_TARGET_DOWN) == -2 &&
          settings_target_keycode(&s, J2ME_TARGET_LEFT) == -3 && settings_target_keycode(&s, J2ME_TARGET_RIGHT) == -4 &&
          settings_target_keycode(&s, J2ME_TARGET_OK) == -5,
          "General: directions/OK use the Nokia -1..-5 codes (J2ME Loader style)");
    CHECK(settings_target_keycode(&s, J2ME_TARGET_SOFTLEFT) == -6 && settings_target_keycode(&s, J2ME_TARGET_KEY_5) == '5',
          "General: softkeys and digits unchanged");
    s.phone = PHONE_NOKIA;
    CHECK(settings_target_keycode(&s, J2ME_TARGET_UP) == -1 && settings_target_keycode(&s, J2ME_TARGET_OK) == -5,
          "Nokia model uses the same -1..-5 codes");
    s.phone = PHONE_SIEMENS;
    CHECK(settings_target_keycode(&s, J2ME_TARGET_UP) == -59 && settings_target_keycode(&s, J2ME_TARGET_DOWN) == -60 &&
          settings_target_keycode(&s, J2ME_TARGET_LEFT) == -61 && settings_target_keycode(&s, J2ME_TARGET_RIGHT) == -62,
          "Siemens model uses -59..-62 directions");
    CHECK(settings_target_keycode(&s, J2ME_TARGET_SOFTLEFT) == -1 && settings_target_keycode(&s, J2ME_TARGET_SOFTRIGHT) == -4 &&
          settings_target_keycode(&s, J2ME_TARGET_OK) == -5, "Siemens model soft keys -1/-4, fire -5");
    s.phone = PHONE_MOTOROLA;
    CHECK(settings_target_keycode(&s, J2ME_TARGET_UP) == -1 && settings_target_keycode(&s, J2ME_TARGET_DOWN) == -6 &&
          settings_target_keycode(&s, J2ME_TARGET_LEFT) == -2 && settings_target_keycode(&s, J2ME_TARGET_RIGHT) == -5 &&
          settings_target_keycode(&s, J2ME_TARGET_OK) == -20 &&
          settings_target_keycode(&s, J2ME_TARGET_SOFTLEFT) == -21 && settings_target_keycode(&s, J2ME_TARGET_SOFTRIGHT) == -22,
          "Motorola model uses its own negative key codes");
    s.phone = PHONE_GENERAL;
}

static void test_layout_modes(void)
{
    Settings s;
    settings_defaults(&s);

    LcdViewport fit = layout_viewport(640, 480, 240, 320, &s);
    CHECK(fit.rotated_height == 480 && fit.rotated_width == 360, "fit keeps the 240x320 aspect on 640x480");
    CHECK(fabsf(fit.center_x - 320.0f) < 0.01f && fabsf(fit.center_y - 240.0f) < 0.01f, "fit is centered");
    CHECK(fit.angle == 0, "portrait has no rotation");

    s.mode = DISPLAY_MODE_NATIVE;
    LcdViewport native = layout_viewport(640, 480, 240, 320, &s);
    CHECK(native.rotated_width == 240 && native.rotated_height == 320, "native uses 1:1 pixels");

    s.position = DISPLAY_POSITION_TOP;
    LcdViewport top = layout_viewport(640, 480, 240, 320, &s);
    CHECK(fabsf(top.y) < 0.01f, "top position pins the picture to the top edge");
    s.position = DISPLAY_POSITION_CENTER;

    s.mode = DISPLAY_MODE_INTEGER_6X;
    LcdViewport clipped = layout_viewport(640, 480, 240, 320, &s);
    CHECK(clipped.requested_integer == 6, "6x requested");
    CHECK(clipped.actual_integer == 1 && clipped.clipped_integer, "6x is clamped to the largest fitting integer");
    CHECK(clipped.rotated_width == 240 && clipped.rotated_height == 320, "clamped output fits the screen");

    s.mode = DISPLAY_MODE_INTEGER_2X;
    LcdViewport two = layout_viewport(1024, 768, 240, 320, &s);
    CHECK(!two.clipped_integer && two.rotated_width == 480 && two.rotated_height == 640, "2x fits 1024x768");

    s.mode = DISPLAY_MODE_STRETCH;
    LcdViewport stretch = layout_viewport(640, 480, 240, 320, &s);
    CHECK(stretch.rotated_width == 640 && stretch.rotated_height == 480, "stretch fills the screen");

    s.mode = DISPLAY_MODE_AUTO;
    s.orientation = DISPLAY_ORIENTATION_90;
    LcdViewport rotated = layout_viewport(640, 480, 240, 320, &s);
    CHECK(rotated.angle == 90, "90 degree rotation");
    CHECK(rotated.rotated_width == 640 && rotated.rotated_height == 480, "landscape fit swaps width and height on 640x480");
    LcdViewport rotated_wide = layout_viewport(1024, 768, 240, 320, &s);
    CHECK(rotated_wide.rotated_width == 1024 && rotated_wide.rotated_height == 768, "landscape fit fills 1024x768");

    /* A phone that reports a smaller LCD than 240x320 (e.g. 176x208) still fits. */
    s.orientation = DISPLAY_ORIENTATION_0;
    LcdViewport small = layout_viewport(640, 480, 176, 208, &s);
    CHECK(small.rotated_width > 0 && small.rotated_height > 0 && small.rotated_width <= 640 && small.rotated_height <= 480,
          "smaller phone LCD fits inside the screen");
}

static void test_library_navigation_and_prompts(void)
{
    Settings s;
    settings_defaults(&s);
    AppLogic logic;
    logic_init(&logic, &s, 5, false);

    LogicEffects fx;
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    CHECK(logic.program_focus == 1, "d-pad down moves the library focus");
    logic_handle_button(&logic, PAD_DPAD_UP, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_UP, false, &fx);
    CHECK(logic.program_focus == 0, "d-pad up returns to the first game");

    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].kind == LOGIC_EFFECT_LOAD_PROGRAM && fx.items[0].value == 0,
          "A runs the focused game");
    logic_handle_button(&logic, PAD_A, false, &fx);

    logic_handle_button(&logic, PAD_X, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].kind == LOGIC_EFFECT_REFRESH_PROGRAMS && fx.items[0].value == 0,
          "X refreshes the library");
    logic_handle_button(&logic, PAD_X, false, &fx);

    /* Y opens the game menu; row 0 adds the focused game to favourites. */
    logic_handle_button(&logic, PAD_Y, true, &fx);
    CHECK(logic.overlay == OVERLAY_PROGRAM_MENU && logic.program_menu_focus == 0, "Y opens the game menu on its first row");
    logic_handle_button(&logic, PAD_Y, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].kind == LOGIC_EFFECT_SET_FAVORITE && fx.items[0].value == 1,
          "first row adds the game to favourites");
    CHECK(logic.overlay == OVERLAY_NONE, "favourite action closes the game menu");
    logic_handle_button(&logic, PAD_A, false, &fx);

    /* Row 2 is the per-game config: switch -> display settings -> key mapping. */
    logic_handle_button(&logic, PAD_Y, true, &fx);
    logic_handle_button(&logic, PAD_Y, false, &fx);
    for (int i = 0; i < 2; ++i) {
        logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
        logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    }
    CHECK(logic.overlay == OVERLAY_PROGRAM_MENU && logic.program_menu_focus == 2,
          "game-specific config row is below the favourite rows");
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(logic.overlay == OVERLAY_GAME_CONFIG && logic.game_config_focus == 0,
          "game config opens on its switch row");
    int enabled_before = logic.game_config_enabled;
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(logic.game_config_enabled == !enabled_before, "A flips the per-game switch");
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    CHECK(logic.game_config_focus == 1, "second row is display settings");
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(logic.overlay == OVERLAY_DISPLAY_SETTINGS && logic.overlay_back == OVERLAY_GAME_CONFIG,
          "game-config display settings open");
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic_handle_button(&logic, PAD_B, true, &fx);
    CHECK(logic.overlay == OVERLAY_GAME_CONFIG, "B returns to the game config menu");
    logic_handle_button(&logic, PAD_B, false, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    CHECK(logic.game_config_focus == 2, "third row is key mapping");
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(logic.overlay == OVERLAY_MAPPING_LIST && logic.overlay_back == OVERLAY_GAME_CONFIG,
          "game-config key mapping opens");
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic_handle_button(&logic, PAD_B, true, &fx);
    CHECK(logic.overlay == OVERLAY_GAME_CONFIG, "B returns from the game key mapping to the config menu");
    logic_handle_button(&logic, PAD_B, false, &fx);
    logic_handle_button(&logic, PAD_B, true, &fx);
    CHECK(logic.overlay == OVERLAY_PROGRAM_MENU, "B leaves the game config menu");
    logic_handle_button(&logic, PAD_B, false, &fx);
    logic_handle_button(&logic, PAD_B, true, &fx);
    CHECK(logic.overlay == OVERLAY_NONE, "B closes the game menu after the config detour");
    logic_handle_button(&logic, PAD_B, false, &fx);

    /* Row 3 opens the sort submenu; choosing "Name down" applies and saves. */
    logic_handle_button(&logic, PAD_Y, true, &fx);
    logic_handle_button(&logic, PAD_Y, false, &fx);
    for (int i = 0; i < 3; ++i) {
        logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
        logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    }
    CHECK(logic.program_menu_focus == 3, "three d-pad downs reach the sort row");
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(logic.overlay == OVERLAY_PROGRAM_SORT, "sort row opens the sort submenu");
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(s.sort_mode == PROGRAM_SORT_NAME_DESC && logic.overlay == OVERLAY_NONE, "sort choice applies and closes");
    logic_handle_button(&logic, PAD_A, false, &fx);

    /* Row 4 asks before deleting the focused JAR. */
    logic_handle_button(&logic, PAD_Y, true, &fx);
    logic_handle_button(&logic, PAD_Y, false, &fx);
    for (int i = 0; i < 4; ++i) {
        logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
        logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    }
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(logic.overlay == OVERLAY_CONFIRM_DELETE_PROGRAM, "delete row asks for confirmation");
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic_handle_button(&logic, PAD_B, true, &fx);
    CHECK(logic.overlay == OVERLAY_PROGRAM_MENU, "B returns from the delete prompt");
    logic_handle_button(&logic, PAD_B, false, &fx);
    logic_handle_button(&logic, PAD_B, true, &fx);
    CHECK(logic.overlay == OVERLAY_NONE, "B closes the game menu");
    logic_handle_button(&logic, PAD_B, false, &fx);

    /* SELECT opens and closes the root program menu. */
    logic_handle_button(&logic, PAD_SELECT, true, &fx);
    CHECK(logic.overlay == OVERLAY_ROOT_MENU && logic.root_focus == 0, "SELECT opens the program menu");
    logic_handle_button(&logic, PAD_SELECT, false, &fx);
    logic_handle_button(&logic, PAD_SELECT, true, &fx);
    CHECK(logic.overlay == OVERLAY_NONE, "SELECT closes the program menu");
    logic_handle_button(&logic, PAD_SELECT, false, &fx);

    /* Root row 0: display settings. */
    logic_handle_button(&logic, PAD_SELECT, true, &fx);
    logic_handle_button(&logic, PAD_SELECT, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(logic.overlay == OVERLAY_DISPLAY_SETTINGS && logic.display_focus == 0, "first root row opens display settings");
    logic_handle_button(&logic, PAD_A, false, &fx);
    int before = s.position;
    logic_handle_button(&logic, PAD_DPAD_RIGHT, true, &fx);
    int saves = 0;
    for (int i = 0; i < fx.count; ++i) if (fx.items[i].kind == LOGIC_EFFECT_SAVE_SETTINGS) saves++;
    logic_handle_button(&logic, PAD_DPAD_RIGHT, false, &fx);
    CHECK(s.position == (before + 1) % DISPLAY_POSITION_COUNT, "right cycles the display position");
    CHECK(saves == 1, "display changes are saved immediately");
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    CHECK(logic.display_focus == 1, "one d-pad down focuses the display mode row");
    int mode_before = s.mode;
    logic_handle_button(&logic, PAD_DPAD_LEFT, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_LEFT, false, &fx);
    CHECK(s.mode == (mode_before + DISPLAY_MODE_COUNT - 1) % DISPLAY_MODE_COUNT, "left cycles the display mode backwards");
    /* mode (1) -> screen size (2) -> orientation (3) -> frame rate (4). */
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    CHECK(logic.display_focus == 2 && logic.settings->screen_size == SCREEN_SIZE_240X320,
          "display screen-size row is reachable and defaults to 240x320");
    logic_handle_button(&logic, PAD_DPAD_RIGHT, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_RIGHT, false, &fx);
    CHECK(s.screen_size == SCREEN_SIZE_320X240, "right selects 320x240");
    CHECK(settings_screen_width(s.screen_size) == 320 && settings_screen_height(s.screen_size) == 240,
          "320x240 preset reports its size");
    CHECK(settings_step_screen_size(SCREEN_SIZE_240X320, -1) == SCREEN_SIZE_CHOICE_COUNT - 1,
          "left from the first preset wraps to the last");
    CHECK(settings_step_screen_size(SCREEN_SIZE_CHOICE_COUNT - 1, 1) == SCREEN_SIZE_240X320,
          "right from the last preset wraps to 240x320");
    for (int i = 0; i < 2; ++i) {
        logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
        logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    }
    CHECK(logic.display_focus == 4, "display frame rate row is reachable");
    int fps_before = s.frame_rate;
    logic_handle_button(&logic, PAD_A, true, &fx);
    logic_handle_button(&logic, PAD_A, false, &fx);
    CHECK(s.frame_rate == (fps_before + 1) % FRAME_RATE_CHOICE_COUNT, "A advances the frame-rate cap");
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    CHECK(logic.display_focus == 5, "display game-speed row is reachable");
    int speed_before = s.speed;
    logic_handle_button(&logic, PAD_A, true, &fx);
    logic_handle_button(&logic, PAD_A, false, &fx);
    CHECK(s.speed == (speed_before + 1) % GAME_SPEED_CHOICE_COUNT, "A advances the game speed");
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    CHECK(logic.display_focus == 6, "display HD render row is reachable");
    int hd_before = s.hd;
    logic_handle_button(&logic, PAD_A, true, &fx);
    logic_handle_button(&logic, PAD_A, false, &fx);
    CHECK(s.hd == (hd_before + 1) % HD_RENDER_CHOICE_COUNT, "A advances the HD render factor");
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    CHECK(logic.display_focus == 7, "display picture-filter row is reachable");
    int filter_before = s.lcd_filter;
    logic_handle_button(&logic, PAD_A, true, &fx);
    logic_handle_button(&logic, PAD_A, false, &fx);
    CHECK(s.lcd_filter == (filter_before + 1) % LCD_FILTER_CHOICE_COUNT, "A toggles the picture filter");
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    CHECK(logic.display_focus == 0, "display rows wrap after the picture filter");
    CHECK(logic_display_visible_first(&logic, 5) == 0, "display scroll stays at the top near row 0");
    logic.display_focus = 7;
    CHECK(logic_display_visible_first(&logic, 5) == DISPLAY_FIELD_COUNT - 5,
          "display scroll follows the focus to the bottom row");
    logic.display_focus = 4;
    CHECK(logic_display_visible_first(&logic, 5) == 2, "display scroll centers the focused row");
    logic_handle_button(&logic, PAD_B, true, &fx);
    CHECK(logic.overlay == OVERLAY_ROOT_MENU, "B returns to the root menu");
    logic_handle_button(&logic, PAD_B, false, &fx);

    /* Root row 1: key mapping editor. */
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(logic.overlay == OVERLAY_MAPPING_LIST, "second root row opens key mapping");
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(logic.overlay == OVERLAY_MAPPING_PICKER, "A opens the target picker");
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(settings_selected_mapping(&s, PAD_Y) == J2ME_TARGET_SOFTRIGHT, "picker assigns the chosen target");
    CHECK(logic.overlay == OVERLAY_MAPPING_LIST, "picker returns to the list");
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic_handle_button(&logic, PAD_X, true, &fx);
    CHECK(settings_selected_mapping(&s, PAD_Y) == J2ME_TARGET_SOFTLEFT, "X restores default mappings");
    logic_handle_button(&logic, PAD_X, false, &fx);
    logic_handle_button(&logic, PAD_B, true, &fx);
    CHECK(logic.overlay == OVERLAY_ROOT_MENU, "B closes key mapping");
    logic_handle_button(&logic, PAD_B, false, &fx);

    /* Root row 2: phone and sound. */
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(logic.overlay == OVERLAY_PHONE_SETTINGS && logic.phone_focus == 0, "third root row opens phone and sound");
    logic_handle_button(&logic, PAD_A, false, &fx);
    int phone_before = s.phone;
    logic_handle_button(&logic, PAD_A, true, &fx);
    logic_handle_button(&logic, PAD_A, false, &fx);
    CHECK(s.phone == (phone_before + 1) % PHONE_MODE_COUNT, "A cycles the phone layout");
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    int volume_before = s.volume;
    logic_handle_button(&logic, PAD_DPAD_LEFT, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_LEFT, false, &fx);
    CHECK(s.volume == volume_before - 10, "left lowers the master volume by 10");
    int fps_before_phone_wrap = s.frame_rate;
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    CHECK(logic.phone_focus == 0, "phone settings has two rows: down from volume wraps to the phone model");
    logic_handle_button(&logic, PAD_DPAD_UP, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_UP, false, &fx);
    CHECK(logic.phone_focus == 1 && s.frame_rate == fps_before_phone_wrap,
          "phone settings no longer edits the frame rate");
    logic_handle_button(&logic, PAD_B, true, &fx);
    logic_handle_button(&logic, PAD_B, false, &fx);

    /* Root row 3: About (v0.1.7: the directory row was removed). */
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].value == 0xAB0, "About row asks the app to show the info page");
    logic_handle_button(&logic, PAD_A, false, &fx);

    /* Root row 4: exit asks first. */
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(logic.overlay == OVERLAY_CONFIRM_EXIT_APP, "exit row asks before closing");
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic_handle_button(&logic, PAD_B, true, &fx);
    CHECK(logic.overlay == OVERLAY_ROOT_MENU, "B cancels the exit prompt");
    logic_handle_button(&logic, PAD_B, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].kind == LOGIC_EFFECT_EXIT_APP, "A confirms exit");
    logic_handle_button(&logic, PAD_A, false, &fx);
}

static void test_gameplay_keys_and_return_home(void)
{
    Settings s;
    settings_defaults(&s);
    s.phone = PHONE_STANDARD;   /* this block asserts the standard KEY_NUM codes (default phone model is General) */
    AppLogic logic;
    logic_init(&logic, &s, 2, true);
    CHECK(logic.screen == APP_SCREEN_RUNNING, "logic starts in the running state");

    LogicEffects fx;
    logic_handle_button(&logic, PAD_DPAD_RIGHT, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].kind == LOGIC_EFFECT_J2ME_EVENT && fx.items[0].value == 54 && fx.items[0].pressed == 1,
          "D-pad right sends the Right arrow key");
    logic_handle_button(&logic, PAD_DPAD_RIGHT, false, &fx);
    CHECK(fx.count == 1 && fx.items[0].value == 54 && fx.items[0].pressed == 0, "release sends the Right key up");

    logic_handle_button(&logic, PAD_B, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].value == 53 && fx.items[0].pressed == 1, "B sends the OK/Enter key");
    logic_handle_button(&logic, PAD_B, false, &fx);

    /* Opposing directions: the newer press wins, and releasing it restores the older one. */
    logic_handle_button(&logic, PAD_DPAD_RIGHT, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].value == 54 && fx.items[0].pressed == 1, "Right is held again");
    logic_handle_button(&logic, PAD_DPAD_LEFT, true, &fx);
    CHECK(fx.count >= 2, "pressing Left while Right is held releases one and presses the other");
    int released_right = 0, pressed_left = 0;
    for (int i = 0; i < fx.count; ++i) {
        if (fx.items[i].value == 54 && fx.items[i].pressed == 0) released_right = 1;
        if (fx.items[i].value == 52 && fx.items[i].pressed == 1) pressed_left = 1;
    }
    CHECK(released_right && pressed_left, "opposite direction releases Right and presses Left");
    logic_handle_button(&logic, PAD_DPAD_LEFT, false, &fx);
    for (int i = 0; i < fx.count; ++i) {
        if (fx.items[i].value == 54 && fx.items[i].pressed == 1) released_right = 2;
        if (fx.items[i].value == 52 && fx.items[i].pressed == 0) pressed_left = 2;
    }
    CHECK(released_right == 2 && pressed_left == 2, "releasing Left restores the held Right key and releases Left");

    /* Orthogonal directions stay simultaneous (Down was pressed first, Right second). */
    logic_handle_button(&logic, PAD_DPAD_RIGHT, false, &fx);
    logic_handle_button(&logic, PAD_DPAD_DOWN, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].value == 56 && fx.items[0].pressed == 1, "Down is pressed alone first");
    logic_handle_button(&logic, PAD_DPAD_RIGHT, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].value == 54 && fx.items[0].pressed == 1,
          "Right is pressed while Down stays held, with no synthesized key");
    logic_handle_button(&logic, PAD_DPAD_RIGHT, false, &fx);
    /* The game only remembered Right, so the held Down is re-pressed when Right
     * is released (key-stack fallback), which is the expected behaviour. */
    CHECK(fx.count == 2 && fx.items[0].kind == LOGIC_EFFECT_J2ME_EVENT,
          "releasing Right keeps Down active (re-pressed after the release)");
    logic_handle_button(&logic, PAD_DPAD_DOWN, false, &fx);
    CHECK(fx.count == 1 && fx.items[0].value == 56 && fx.items[0].pressed == 0, "releasing Down ends the direction");

    /* SELECT releases held keys and opens the menu while the game keeps running. */
    logic_handle_button(&logic, PAD_B, true, &fx);
    logic_handle_button(&logic, PAD_SELECT, true, &fx);
    CHECK(logic.overlay == OVERLAY_ROOT_MENU, "SELECT opens the menu over the running game");
    int released_ok = 0;
    for (int i = 0; i < fx.count; ++i) {
        if (fx.items[i].kind == LOGIC_EFFECT_J2ME_EVENT && fx.items[i].value == 53 && fx.items[i].pressed == 0) released_ok = 1;
    }
    CHECK(released_ok, "opening the menu releases a held game key");
    logic_handle_button(&logic, PAD_SELECT, false, &fx);
    logic_handle_button(&logic, PAD_SELECT, true, &fx);
    logic_handle_button(&logic, PAD_SELECT, false, &fx);
    CHECK(logic.overlay == OVERLAY_NONE, "SELECT again closes the menu");
    logic_handle_button(&logic, PAD_B, false, &fx);

    /* START asks to return home; A exits to the library, B keeps playing. */
    logic_handle_button(&logic, PAD_START, true, &fx);
    CHECK(logic.overlay == OVERLAY_CONFIRM_HOME, "START asks to return home");
    logic_handle_button(&logic, PAD_START, false, &fx);
    logic_handle_button(&logic, PAD_B, true, &fx);
    CHECK(logic.overlay == OVERLAY_NONE && logic.screen == APP_SCREEN_RUNNING, "B cancels returning home");
    logic_handle_button(&logic, PAD_B, false, &fx);
    logic_handle_button(&logic, PAD_START, true, &fx);
    logic_handle_button(&logic, PAD_START, false, &fx);
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].kind == LOGIC_EFFECT_EXIT_GAME, "A agrees and exits the game");
    CHECK(logic.overlay == OVERLAY_NONE, "prompt closes after agreeing");
    logic_handle_button(&logic, PAD_A, false, &fx);

    /* v0.1.7: the directory picker row was removed - the root menu has five rows. */
    CHECK(LOGIC_ROOT_ITEMS == 5, "root menu has five rows");
    logic.overlay = OVERLAY_ROOT_MENU;
    logic.root_focus = ROOT_ABOUT;
    logic_handle_button(&logic, PAD_A, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].value == 0xAB0, "About row still works over a running game");
    logic_handle_button(&logic, PAD_A, false, &fx);
    logic.overlay = OVERLAY_NONE;
}

static void test_ab_normalization_and_swap(void)
{
    CHECK(logic_sdl_ab_to_pad(true) == PAD_A, "SDL south is Gizlet A (post-update layout)");
    CHECK(logic_sdl_ab_to_pad(false) == PAD_B, "SDL east is Gizlet B (post-update layout)");
    CHECK(logic_effective_pad(PAD_A, true) == PAD_B, "GIZLET_SWAP_AB swaps A to B");
    CHECK(logic_effective_pad(PAD_B, true) == PAD_A, "GIZLET_SWAP_AB swaps B to A");
    CHECK(logic_effective_pad(PAD_A, false) == PAD_A, "no swap keeps A");
    CHECK(logic_effective_pad(PAD_A, false) == PAD_A && logic_effective_pad(PAD_B, false) == PAD_B, "no swap keeps A/B");
    CHECK(logic_effective_pad(PAD_A, true) == PAD_B && logic_effective_pad(PAD_B, true) == PAD_A, "GIZLET_SWAP_AB swaps A/B");
    CHECK(logic_effective_pad(PAD_SELECT, true) == PAD_SELECT && logic_effective_pad(PAD_DPAD_UP, true) == PAD_DPAD_UP,
          "swap leaves other buttons alone");
}

static void test_visible_window_helpers(void)
{
    AppLogic logic;
    Settings s;
    settings_defaults(&s);
    logic_init(&logic, &s, 0, false);
    logic.mapping_focus = 0;
    CHECK(logic_mapping_visible_first(&logic, 9) == 0, "mapping list starts at the top");
    logic.mapping_focus = MAP_SOURCE_COUNT - 1;
    CHECK(logic_mapping_visible_first(&logic, 9) + 9 == MAP_SOURCE_COUNT, "mapping list scrolls to the end");
    logic.picker_focus = J2ME_TARGET_CHOICE_COUNT - 1;
    CHECK(logic_picker_visible_first(&logic, 9) + 9 == J2ME_TARGET_CHOICE_COUNT, "picker scrolls to the end");
    logic_set_directory_count(&logic, 4);
    logic.dir_focus = 9;
    logic_set_directory_count(&logic, 3);
    CHECK(logic.dir_focus == 2, "directory focus is clamped to the list");
    logic_update_program_count(&logic, 5);
    logic_move_program_focus(&logic, -1);
    CHECK(logic.program_focus == 4, "program focus wraps around");

    /* v0.1.7: library tabs via L2/R2 and paging via L1/R1. */
    logic_init(&logic, &s, 12, false);
    LogicEffects fx;
    logic_handle_button(&logic, PAD_R2, true, &fx);
    CHECK(logic.library_tab == LIBRARY_TAB_FAVORITES && fx.count == 1 && fx.items[0].kind == LOGIC_EFFECT_LIBRARY_TAB,
          "R2 switches to the next library tab");
    logic_handle_button(&logic, PAD_R2, false, &fx);
    logic_handle_button(&logic, PAD_R2, true, &fx);
    CHECK(logic.library_tab == LIBRARY_TAB_HISTORY, "R2 again selects history");
    logic_handle_button(&logic, PAD_R2, false, &fx);
    logic_handle_button(&logic, PAD_L2, true, &fx);
    CHECK(logic.library_tab == LIBRARY_TAB_FAVORITES, "L2 goes back to the previous tab");
    logic_handle_button(&logic, PAD_L2, false, &fx);
    logic_handle_button(&logic, PAD_L2, true, &fx);
    logic_handle_button(&logic, PAD_L2, false, &fx);
    CHECK(logic.library_tab == LIBRARY_TAB_ALL, "L2 wraps around to all games");
    logic_handle_button(&logic, PAD_R1, true, &fx);
    CHECK(logic.program_focus == LOGIC_LIBRARY_PAGE_ROWS, "R1 pages down by one screen");
    logic_handle_button(&logic, PAD_R1, false, &fx);
    logic_handle_button(&logic, PAD_L1, true, &fx);
    CHECK(logic.program_focus == 0, "L1 pages back up");
    logic_handle_button(&logic, PAD_L1, false, &fx);

    /* v0.2.4: X is contextual per library tab. */
    logic.library_tab = LIBRARY_TAB_FAVORITES;
    logic.program_focus = 3;
    logic_handle_button(&logic, PAD_X, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].kind == LOGIC_EFFECT_UNFAVORITE_FOCUSED && fx.items[0].value == 3,
          "X in Favorites removes the focused favourite");
    logic_handle_button(&logic, PAD_X, false, &fx);
    logic.library_tab = LIBRARY_TAB_HISTORY;
    logic_handle_button(&logic, PAD_X, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].kind == LOGIC_EFFECT_CLEAR_HISTORY,
          "X in History clears the play history");
    logic_handle_button(&logic, PAD_X, false, &fx);
    logic.library_tab = LIBRARY_TAB_ALL;
    logic_handle_button(&logic, PAD_X, true, &fx);
    CHECK(fx.count == 1 && fx.items[0].kind == LOGIC_EFFECT_REFRESH_PROGRAMS,
          "X in All games still refreshes the library");
    logic_handle_button(&logic, PAD_X, false, &fx);
}

int main(void)
{
    test_settings_defaults_and_roundtrip();
    test_layout_modes();
    test_library_navigation_and_prompts();
    test_gameplay_keys_and_return_home();
    test_ab_normalization_and_swap();
    test_visible_window_helpers();
    /* --- 8-way direction synthesis (J2ME has only four direction keys) --- */
    {
        DirectionState st;
        bool out[4];
        unsigned int order[4];

        /* single direction passes through */
        memset(&st, 0, sizeof(st));
        st.committed[1] = true;                 /* down */
        order[0] = 0; order[1] = 5; order[2] = 0; order[3] = 0;
        logic_direction_keys(&st, order, out);
        CHECK(out[1] && !out[0] && !out[2] && !out[3], "single direction sends one key");

        /* 4-way seg moves diagonally: orthogonal axes both held */
        memset(&st, 0, sizeof(st));
        st.committed[0] = true; st.committed[3] = true;   /* up + right */
        order[0] = 1; order[1] = 0; order[2] = 0; order[3] = 2;
        logic_direction_keys(&st, order, out);
        CHECK(out[0] && out[3] && !out[1] && !out[2], "up+right sends both keys (diagonal)");

        /* D-pad + stick merged: stick supplies up, D-pad supplies right */
        st.committed[0] = true; st.committed[3] = true;   /* same physical set */
        logic_direction_keys(&st, order, out);
        CHECK(out[0] && out[3], "D-pad and stick combine into a diagonal");

        /* opposite directions keep the newest press */
        memset(&st, 0, sizeof(st));
        st.committed[0] = true; st.committed[1] = true;
        order[0] = 3; order[1] = 4; order[2] = 0; order[3] = 0;
        logic_direction_keys(&st, order, out);
        CHECK(out[1] && !out[0], "newer of up/down wins");

        /* blocked (MIDlet cannot take diagonals): keep the newest axis only */
        memset(&st, 0, sizeof(st));
        st.committed[0] = true; st.committed[3] = true;
        st.blocked = true;
        order[0] = 7; order[1] = 0; order[2] = 0; order[3] = 2;
        logic_direction_keys(&st, order, out);
        CHECK(out[0] && !out[3], "blocked diagonal keeps the newest axis (up)");
        order[0] = 2; order[3] = 9;
        logic_direction_keys(&st, order, out);
        CHECK(out[3] && !out[0], "blocked diagonal keeps the newer right axis");
    }

    printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
