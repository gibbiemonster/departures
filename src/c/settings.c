/*
 * Copyright (c) 2026 gibbiemonster
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "settings.h"
#include "transit.h"
#include "phone.h"
#include "ui.h"

#define ROW_REFRESH 0
#define SETTING_ROW(setting) ((setting) + 1)
#define LABEL_LEN 28

static const char *TITLES[SETTING_COUNT] = {
    [SETTING_RADIUS] = "Search radius",
    [SETTING_WINDOW] = "Time window",
    [SETTING_WALK] = "Walking time",
    [SETTING_CROWDING] = "Crowding",
    [SETTING_LOCATION] = "Location",
};

static Window *s_window;
static MenuLayer *s_menu;
static char s_labels[SETTING_COUNT][LABEL_LEN];
static bool s_changed;

static uint16_t num_rows(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    return SETTING_ROW(s_labels[SETTING_LOCATION][0] ? SETTING_COUNT : SETTING_LOCATION);
}

static int16_t cell_height(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
#ifdef PBL_ROUND
    return menu_layer_is_index_selected(menu_layer, cell_index) ? MENU_CELL_ROUND_FOCUSED_TALL_CELL_HEIGHT
                                                                  : MENU_CELL_ROUND_UNFOCUSED_SHORT_CELL_HEIGHT;
#else
    return 44;
#endif
}

static void draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    if (cell_index->row == ROW_REFRESH) {
        menu_cell_basic_draw(ctx, cell_layer, "Refresh now", "Look for departures again", NULL);
        return;
    }
    int setting = cell_index->row - SETTING_ROW(0);
    menu_cell_basic_draw(ctx, cell_layer, TITLES[setting], s_labels[setting], NULL);
}

static void select_click(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    if (cell_index->row == ROW_REFRESH) {
        s_changed = true;
        window_stack_pop(true);
        return;
    }
    if (phone_send(MESSAGE_KEY_Cycle_Setting, cell_index->row - SETTING_ROW(0))) {
        s_changed = true;
    }
}

static void window_load(Window *window) {
    Layer *root = window_get_root_layer(window);
    s_menu = menu_layer_create(layer_get_bounds(root));
    menu_layer_set_callbacks(s_menu, NULL, (MenuLayerCallbacks) {
        .get_num_rows = num_rows,
        .get_cell_height = cell_height,
        .draw_row = draw_row,
        .select_click = select_click,
    });
    menu_layer_set_normal_colors(s_menu, GColorWhite, GColorBlack);
    menu_layer_set_highlight_colors(s_menu, PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorBlack), GColorWhite);
#ifdef PBL_ROUND
    menu_layer_set_center_focused(s_menu, true);
#endif
    menu_layer_set_click_config_onto_window(s_menu, window);
    layer_add_child(root, menu_layer_get_layer(s_menu));
}

static void window_unload(Window *window) {
    menu_layer_destroy(s_menu);
    s_menu = NULL;
    window_destroy(s_window);
    s_window = NULL;
    if (s_changed) {
        s_changed = false;
        phone_send_retrying(MESSAGE_KEY_Do_Refresh, 1, 6, 500, NULL);
    }
}

void settings_show(void) {
    if (s_window) {
        return;
    }
    s_changed = false;
    s_window = window_create();
    window_set_background_color(s_window, GColorWhite);
    window_set_window_handlers(s_window, (WindowHandlers) {
        .load = window_load,
        .unload = window_unload,
    });
    window_stack_push(s_window, true);
}

void settings_set_labels(const char *radius, const char *window, const char *location,
                         const char *walk, const char *crowding) {
    copy_string(s_labels[SETTING_RADIUS], LABEL_LEN, radius);
    copy_string(s_labels[SETTING_WINDOW], LABEL_LEN, window);
    copy_string(s_labels[SETTING_LOCATION], LABEL_LEN, location);
    copy_string(s_labels[SETTING_WALK], LABEL_LEN, walk);
    copy_string(s_labels[SETTING_CROWDING], LABEL_LEN, crowding);
    if (s_menu) {
        menu_layer_reload_data(s_menu);
    }
}
