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

#include <pebble.h>
#include "transit.h"
#include "scroller.h"
#include "detail.h"
#include "settings.h"
#include "alerts.h"
#include "notch.h"
#include "reminder.h"
#include "glyphs.h"
#include "motion.h"
#include "status.h"
#include "rows.h"
#include "edge.h"
#include "favorites.h"
#include "connection.h"
#include "phone.h"
#include "ui.h"

static Window *s_main_window;
static MenuLayer *s_menu_layer;
static Layer *s_notch_layer;
static Layer *s_intro_layer;
static StatusBarLayer *s_status_bar;
static TransitStop s_stops[MAX_NEARBY_ROWS];
static int s_num_stops = 0;

#define MAX_PLACES 12
static char s_places[MAX_PLACES][PLACE_LEN + 1];
static int s_num_places = 0;

static int place_index(const char *place) {
    for (int i = 0; i < s_num_places; i++) {
        if (strncmp(s_places[i], place, PLACE_LEN) == 0) {
            return i;
        }
    }
    if (s_num_places < MAX_PLACES) {
        copy_string(s_places[s_num_places], PLACE_LEN + 1, place);
        return s_num_places++;
    }
    return MAX_PLACES - 1;
}

static int s_alerts_total = 0;

static char s_attribution[ATTRIBUTION_LEN + 1];
static int s_footer_height;

static Scroller *s_scroller;
static EdgeClicks *s_edges;

static int alerts_rows(void) {
    return s_alerts_total > 0 ? 1 : 0;
}

static bool is_alerts_row(int row) {
    return s_alerts_total > 0 && row == 0;
}

static int stop_for_row(int row) {
    return row - alerts_rows();
}

static int row_for_stop(int stop) {
    return stop + alerts_rows();
}

static int footer_rows(void) {
    return s_attribution[0] ? 1 : 0;
}

static bool is_footer_row(int row) {
    return s_attribution[0] && row == s_num_stops + alerts_rows();
}

static int total_rows(void) {
    return s_num_stops > 0 ? s_num_stops + alerts_rows() + footer_rows() : 0;
}

static int s_quiet_row = -1;

static void update_edges(void) {
    edge_clicks_update(s_edges, menu_layer_get_selected_index(s_menu_layer).row, total_rows());
}

static void select_row_quietly(int row) {
    s_quiet_row = row;
    menu_layer_set_selected_index(s_menu_layer, MenuIndex(0, row), MenuRowAlignCenter, false);
    update_edges();
}


#define HINT_FADE PBL_IF_ROUND_ELSE(6, 14)
#define HINT_TEXT_H 18
#define HINT_BOTTOM PBL_IF_ROUND_ELSE(14, 2)

static Layer *s_hint_layer;
static bool s_hint_done;

static void hint_update(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    static const uint8_t bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    graphics_context_set_stroke_color(ctx, GColorBlack);
    for (int y = 0; y < HINT_FADE; y++) {
        int level = (y + 1) * 16 / (HINT_FADE + 1);
        for (int x = 0; x < bounds.size.w; x++) {
            if (bayer[y & 3][x & 3] < level) {
                graphics_draw_pixel(ctx, GPoint(x, y));
            }
        }
    }
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, GRect(0, HINT_FADE, bounds.size.w, bounds.size.h - HINT_FADE), 0, GCornerNone);
    graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorLightGray, GColorWhite));
    graphics_draw_text(ctx, "Hold for favorites", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(0, HINT_FADE - 1, bounds.size.w, HINT_TEXT_H), GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentCenter, NULL);
}

static void hint_hide(void) {
    s_hint_done = true;
    layer_set_hidden(s_hint_layer, true);
}

static void hint_show_if_wanted(void) {
    bool wanted = !s_hint_done && favorites_count() > 0 && s_num_stops > 0 &&
                  !layer_get_hidden(menu_layer_get_layer(s_menu_layer));
    layer_set_hidden(s_hint_layer, !wanted);
}

void transit_dismiss_hint(void) {
    hint_hide();
}

void transit_favorites_changed(void) {
    if (!layer_get_hidden(s_hint_layer) || favorites_count() == 0) {
        hint_show_if_wanted();
    }
}

static void format_alert_count(char *buffer, size_t size, int count) {
    snprintf(buffer, size, count == 1 ? "%d alert" : "%d alerts", count);
}

#ifndef PBL_ROUND

#define ALERTS_ROW_HEIGHT 44

static void draw_alerts_row(GContext *ctx, GRect bounds, bool selected, const char *label) {
    GColor background = PBL_IF_BW_ELSE(GColorBlack, GColorChromeYellow);
    GColor text_color = PBL_IF_BW_ELSE(GColorWhite, GColorBlack);
#ifdef PBL_BW
    if (selected) {
        background = GColorWhite;
        text_color = GColorBlack;
    }
#endif
    graphics_context_set_fill_color(ctx, background);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    graphics_context_set_stroke_color(ctx, GColorDarkGray);
    graphics_draw_line(ctx, GPoint(0, 0), GPoint(bounds.size.w, 0));
#ifndef PBL_BW
    if (selected) {
        graphics_context_set_fill_color(ctx, GColorWhite);
        graphics_fill_rect(ctx, GRect(0, 0, ROW_SELECTION_BAR, bounds.size.h), 0, GCornerNone);
    }
#endif
    graphics_context_set_text_color(ctx, text_color);
    GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
    int icon_space = ALERT_ICON_W + 6;
    int x = (bounds.size.w - icon_space - text_width(label, font)) / 2;
    alerts_icon_draw(ctx, x, (bounds.size.h - ALERT_ICON_H) / 2);
    graphics_draw_text(ctx, label, font, GRect(x + icon_space, (bounds.size.h - 22) / 2 - 1, bounds.size.w - x - icon_space, 22),
                       GTextOverflowModeFill, GTextAlignmentLeft, NULL);
}

static void draw_row_rect(GContext *ctx, GRect bounds, int row, bool highlighted) {
    if (is_alerts_row(row)) {
        char label[16];
        format_alert_count(label, sizeof(label), s_alerts_total);
        draw_alerts_row(ctx, bounds, highlighted, label);
        return;
    }
    const TransitStop *stop = &s_stops[stop_for_row(row)];
    rows_draw(ctx, bounds, stop, s_places[stop->place], NULL, s_scroller, highlighted, false);
}

#endif

#ifdef PBL_ROUND

static void draw_alerts_cell(GContext *ctx, GRect bounds, bool focused, int lean) {
    graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorBlack));
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    graphics_context_set_stroke_color(ctx, GColorDarkGray);
    graphics_draw_line(ctx, GPoint(0, 0), GPoint(bounds.size.w, 0));
    char label[16];
    format_alert_count(label, sizeof(label), s_alerts_total);
    GFont font = fonts_get_system_font(focused ? FONT_KEY_GOTHIC_28_BOLD : FONT_KEY_GOTHIC_18_BOLD);
    int h = focused ? 34 : 22;
    int y = focused ? bounds.size.h / 2 - 20 : (bounds.size.h - 22) / 2 - 1 + lean;
    int icon_space = ALERT_ICON_W + 6;
    int x = (bounds.size.w - icon_space - text_width(label, font)) / 2;
    alerts_icon_draw(ctx, x, y + (h - ALERT_ICON_H) / 2 + 2);
    graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorBlack, GColorWhite));
    graphics_draw_text(ctx, label, font, GRect(x + icon_space, y, bounds.size.w - x - icon_space, h),
                       GTextOverflowModeFill, GTextAlignmentLeft, NULL);
}

static void draw_row_round(GContext *ctx, GRect bounds, int row, bool highlighted, int selected) {
    if (is_alerts_row(row)) {
        draw_alerts_cell(ctx, bounds, highlighted, PREVIEW_LEAN);
        return;
    }
    const TransitStop *stop = &s_stops[stop_for_row(row)];
    rows_draw(ctx, bounds, stop, s_places[stop->place], NULL, s_scroller, highlighted, row < selected);
}

#endif

static void draw_row(GContext *ctx, GRect bounds, int row, bool highlighted, int selected) {
    if (is_footer_row(row)) {
        rows_draw_footer(ctx, bounds, s_attribution, s_scroller, highlighted);
        return;
    }
#ifdef PBL_ROUND
    draw_row_round(ctx, bounds, row, highlighted, selected);
#else
    draw_row_rect(ctx, bounds, row, highlighted);
#endif
}

static int row_height(int row, int selected) {
    if (is_footer_row(row)) {
        return s_footer_height;
    }
#ifndef PBL_ROUND
    if (is_alerts_row(row)) {
        return ALERTS_ROW_HEIGHT;
    }
#endif
    return rows_height(row == selected);
}

static void menu_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    draw_row(ctx, layer_get_bounds(cell_layer), cell_index->row, menu_cell_layer_is_highlighted(cell_layer),
             menu_layer_get_selected_index(s_menu_layer).row);
}



#define INTRO_ROW_MS 380
#define INTRO_STAGGER_MS 90
#define INTRO_MAX_ROWS 6

typedef struct {
    int16_t row;
    int16_t selected;
    int16_t y;
    int16_t slot;
} IntroRow;

static Layer *s_intro_rows[INTRO_MAX_ROWS];
static int s_intro_count;
static uint32_t s_intro_start;
static AppTimer *s_intro_timer;

static void intro_row_update(Layer *layer, GContext *ctx) {
    const IntroRow *r = layer_get_data(layer);
    draw_row(ctx, layer_get_bounds(layer), r->row, r->row == r->selected, r->selected);
}

static void intro_finish(void) {
    if (s_intro_timer) {
        app_timer_cancel(s_intro_timer);
        s_intro_timer = NULL;
    }
    for (int i = 0; i < s_intro_count; i++) {
        layer_destroy(s_intro_rows[i]);
    }
    s_intro_count = 0;
    layer_set_hidden(menu_layer_get_layer(s_menu_layer), false);
}

static bool intro_layout(void) {
    int32_t elapsed = motion_now_ms() - s_intro_start;
    for (int i = 0; i < s_intro_count; i++) {
        const IntroRow *r = layer_get_data(s_intro_rows[i]);
        int eased = motion_ease_out_back(elapsed - r->slot * INTRO_STAGGER_MS, INTRO_ROW_MS);
        GRect frame = layer_get_frame(s_intro_rows[i]);
        int bottom = layer_get_bounds(s_intro_layer).size.h;
        frame.origin.y = bottom + (r->y - bottom) * eased / MOTION_ONE;
        layer_set_frame(s_intro_rows[i], frame);
    }
    return elapsed >= (s_intro_count - 1) * INTRO_STAGGER_MS + INTRO_ROW_MS;
}

static void intro_frame(void *data) {
    s_intro_timer = NULL;
    if (intro_layout()) {
        intro_finish();
        hint_show_if_wanted();
        return;
    }
    s_intro_timer = app_timer_register(MOTION_FRAME_MS, intro_frame, NULL);
}

static void intro_begin(uint32_t start) {
    intro_finish();
    int selected = menu_layer_get_selected_index(s_menu_layer).row;
    int rows = total_rows();
    int first = 0;
    GRect area = layer_get_bounds(s_intro_layer);
#ifdef PBL_ROUND
    first = selected;
    int y = (area.size.h - FOCUSED_CELL_HEIGHT) / 2;
    while (first > 0 && y > 0) {
        first--;
        y -= row_height(first, selected);
    }
#else
    int y = scroll_layer_get_content_offset(menu_layer_get_scroll_layer(s_menu_layer)).y;
#endif
    for (int row = first; row < rows && y < area.size.h && s_intro_count < INTRO_MAX_ROWS; row++) {
        int h = row_height(row, selected);
        if (y + h > 0) {
            Layer *layer = layer_create_with_data(GRect(0, area.size.h, area.size.w, h), sizeof(IntroRow));
            if (!layer) {
                break;
            }
            IntroRow *r = layer_get_data(layer);
            r->row = row;
            r->selected = selected;
            r->y = y;
            r->slot = 0;
            layer_set_update_proc(layer, intro_row_update);
            layer_add_child(s_intro_layer, layer);
            s_intro_rows[s_intro_count++] = layer;
        }
        y += h;
    }
    if (s_intro_count == 0) {
        return;
    }
    int slot = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < s_intro_count; i++) {
            IntroRow *r = layer_get_data(s_intro_rows[i]);
            bool label = is_alerts_row(r->row);
            if (label == (pass == 1)) {
                r->slot = slot++;
            }
        }
    }
    layer_set_hidden(menu_layer_get_layer(s_menu_layer), true);
    s_intro_start = start;
    intro_layout();
    s_intro_timer = app_timer_register(MOTION_FRAME_MS, intro_frame, NULL);
}

static void intro_start(void) {
    intro_begin(motion_now_ms());
}


static uint16_t menu_get_num_sections_callback(MenuLayer *menu_layer, void *data) {
    return 1;
}

static uint16_t menu_get_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    return total_rows();
}

static int16_t menu_get_cell_height_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    return row_height(cell_index->row, menu_layer_get_selected_index(menu_layer).row);
}

static void menu_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    hint_hide();
    if (is_footer_row(cell_index->row)) {
        return;
    }
    if (is_alerts_row(cell_index->row)) {
        alerts_show(-1);
    } else {
        int index = stop_for_row(cell_index->row);
        detail_show(&s_stops[index], index);
    }
}


static void list_top_hold(void) {
    hint_hide();
    phone_send_with_tick(MESSAGE_KEY_Do_Refresh, 1);
}

static void list_bottom_hold(void) {
    hint_hide();
    settings_show();
}

static void menu_long_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    hint_hide();
    favorites_show();
}

static void menu_draw_background_callback(GContext *ctx, const Layer *cell_layer, bool highlight, void *data) {
}

static void scroller_redraw(void *context) {
    layer_mark_dirty(menu_layer_get_layer(s_menu_layer));
}

static void menu_selection_changed_callback(MenuLayer *menu_layer, MenuIndex new_index, MenuIndex old_index, void *context) {
    if (new_index.row != s_quiet_row) {
        intro_finish();
        hint_hide();
    }
    scroller_restart(s_scroller);
    update_edges();
}


static void empty_select_handler(ClickRecognizerRef recognizer, void *context) {
    settings_show();
}

static void empty_long_select_handler(ClickRecognizerRef recognizer, void *context) {
    favorites_show();
}

static void empty_long_up_handler(ClickRecognizerRef recognizer, void *context) {
    phone_send_with_tick(MESSAGE_KEY_Do_Refresh, 1);
}

static void empty_long_down_handler(ClickRecognizerRef recognizer, void *context) {
    settings_show();
}

static void empty_click_config(void *context) {
    window_single_click_subscribe(BUTTON_ID_SELECT, empty_select_handler);
    window_long_click_subscribe(BUTTON_ID_SELECT, 0, empty_long_select_handler, NULL);
    window_long_click_subscribe(BUTTON_ID_UP, 0, empty_long_up_handler, NULL);
    window_long_click_subscribe(BUTTON_ID_DOWN, 0, empty_long_down_handler, NULL);
}

#define LOAD_TIMEOUT_MS 45000

static AppTimer *s_watchdog;

static void show_status(const char *error);

static void watchdog_fired(void *data) {
    s_watchdog = NULL;
    if (s_num_stops == 0 && status_is_loading()) {
        show_status("Couldn't load");
    }
}

static void watchdog_stop(void) {
    if (s_watchdog) {
        app_timer_cancel(s_watchdog);
        s_watchdog = NULL;
    }
}

static void watchdog_start(void) {
    watchdog_stop();
    s_watchdog = app_timer_register(LOAD_TIMEOUT_MS, watchdog_fired, NULL);
}

static void show_status(const char *error) {
    if (error) {
        watchdog_stop();
    } else {
        watchdog_start();
    }
    intro_finish();
    layer_set_hidden(s_hint_layer, true);
    if (error) {
        status_error(error);
    } else {
        status_loading();
    }
    layer_set_hidden(s_notch_layer, false);
    window_set_click_config_provider(s_main_window, empty_click_config);
}

static void hide_status(void) {
    status_hide();
    layer_set_hidden(s_notch_layer, true);
    edge_clicks_apply(s_edges);
}

#define PERSIST_KEY_PICKED 3

typedef struct {
    char badge[BADGE_LEN + 1];
    char destination[NAME_LEN + 1];
    time_t leaves;
} Picked;

static Picked s_picked;
static time_t s_loaded_at;

static void picked_load(void) {
    if (persist_read_data(PERSIST_KEY_PICKED, &s_picked, sizeof(s_picked)) != (int)sizeof(s_picked)) {
        memset(&s_picked, 0, sizeof(s_picked));
    }
}

static bool picked_live(void) {
    return s_picked.badge[0] && s_picked.leaves > time(NULL);
}

static bool is_picked(const TransitStop *stop) {
    return strncmp(s_picked.badge, stop->badge.text, sizeof(s_picked.badge)) == 0 &&
           strncmp(s_picked.destination, stop->destination, sizeof(s_picked.destination) - 1) == 0;
}

static void pick(const TransitStop *stop, time_t leaves) {
    copy_string(s_picked.badge, sizeof(s_picked.badge), stop->badge.text);
    copy_string(s_picked.destination, sizeof(s_picked.destination), stop->destination);
    s_picked.leaves = leaves;
}

void transit_pick_departure(const TransitStop *stop, int index) {
    if (!stop || (stop->flags & (STOP_CANCELLED | STOP_NO_TRIPS | STOP_CONNECTION))) {
        return;
    }
    time_t listed = (index >= 0 && index < FAVORITE_INDEX_BASE && s_loaded_at) ? s_loaded_at : time(NULL);
    pick(stop, listed + stop->next_time_minutes * 60);
}

void transit_retime_departure(const TransitStop *stop, int minutes_away) {
    if (stop && minutes_away >= 0 && is_picked(stop)) {
        pick(stop, time(NULL) + minutes_away * 60);
    }
}

static bool s_refresh_pending;

void transit_request_refresh(void) {
    if (window_stack_get_top_window() != s_main_window) {
        s_refresh_pending = true;
        return;
    }
    phone_send_retrying(MESSAGE_KEY_Do_Refresh, 1, 6, 500, NULL);
}

void transit_phone_connection(bool connected) {
    if (s_num_stops > 0) {
        return;
    }
    if (!connected) {
        show_status("Couldn't load");
    } else if (!status_is_loading()) {
        show_status(NULL);
        transit_request_refresh();
    }
}

static void main_window_appear(Window *window) {
    if (s_refresh_pending) {
        s_refresh_pending = false;
        transit_request_refresh();
    }
}

void transit_init(void) {
    s_main_window = window_create();
    Layer *window_layer = window_get_root_layer(s_main_window);
    GRect bounds = layer_get_bounds(window_layer);
    window_set_background_color(s_main_window, GColorBlack);
    window_set_window_handlers(s_main_window, (WindowHandlers) { .appear = main_window_appear });

    GRect list = bounds;
    s_status_bar = ui_status_bar(window_layer, &list);

    s_menu_layer = menu_layer_create(list);
    s_scroller = scroller_create(scroller_redraw, NULL);
    menu_layer_set_callbacks(s_menu_layer, NULL, (MenuLayerCallbacks) {
        .get_num_sections = menu_get_num_sections_callback,
        .get_num_rows = menu_get_num_rows_callback,
        .get_cell_height = menu_get_cell_height_callback,
        .draw_row = menu_draw_row_callback,
        .draw_background = menu_draw_background_callback,
        .select_click = menu_select_callback,
        .select_long_click = menu_long_select_callback,
        .selection_changed = menu_selection_changed_callback,
    });
#ifdef PBL_ROUND
    menu_layer_set_center_focused(s_menu_layer, true);
#endif

    rows_init();

    s_edges = edge_clicks_create(s_main_window, s_menu_layer, list_top_hold, list_bottom_hold);
    edge_clicks_apply(s_edges);
    layer_add_child(window_layer, menu_layer_get_layer(s_menu_layer));

    s_intro_layer = layer_create(list);
    layer_add_child(window_layer, s_intro_layer);

    int hint_h = HINT_FADE + HINT_TEXT_H + HINT_BOTTOM;
    s_hint_layer = layer_create(GRect(0, bounds.size.h - hint_h, bounds.size.w, hint_h));
    layer_set_update_proc(s_hint_layer, hint_update);
    layer_set_hidden(s_hint_layer, true);
    layer_add_child(window_layer, s_hint_layer);

    status_init(window_layer, list, true);

    s_notch_layer = notch_create(bounds, GColorWhite);
    layer_add_child(window_layer, s_notch_layer);
    window_set_click_config_provider(s_main_window, empty_click_config);
    watchdog_start();
    picked_load();

    window_stack_push(s_main_window, true);
}

void transit_deinit(void) {
    watchdog_stop();
    intro_finish();
    scroller_destroy(s_scroller);
    s_scroller = NULL;

    notch_destroy(s_notch_layer);
    status_deinit();
    layer_destroy(s_hint_layer);
    layer_destroy(s_intro_layer);
    edge_clicks_destroy(s_edges);
    menu_layer_destroy(s_menu_layer);
    if (s_status_bar) {
        status_bar_layer_destroy(s_status_bar);
    }

    window_destroy(s_main_window);
}

void transit_add_stop(const TransitStop *stop, const char *place) {
    if (s_num_stops == 0) {
        s_loaded_at = time(NULL);
    }
    if (s_num_stops < MAX_NEARBY_ROWS) {
        s_stops[s_num_stops] = *stop;
        s_stops[s_num_stops].place = place_index(place);
        s_num_stops++;
    }
}

TransitStop *transit_stop_at(int index) {
    if (index >= CONNECTION_INDEX_BASE) {
        return connection_leg_stop(index);
    }
    if (index >= FAVORITE_INDEX_BASE) {
        return favorites_stop_at(index - FAVORITE_INDEX_BASE);
    }
    return (index >= 0 && index < s_num_stops) ? &s_stops[index] : NULL;
}

void transit_set_favorite_flags(const uint8_t *flags, int len) {
    for (int i = 0; i < s_num_stops; i++) {
        if (flags && i < len && flags[i]) {
            s_stops[i].flags |= STOP_FAVORITE;
        } else {
            s_stops[i].flags &= ~STOP_FAVORITE;
        }
    }
}

void transit_set_attribution(const char *text) {
    copy_string(s_attribution, sizeof(s_attribution), text);
    s_footer_height = rows_footer_height(s_attribution);
}

void transit_show_error(const char *message) {
    show_status(message);
}

void transit_set_alerts(const uint8_t *counts, int len, int total) {
    MenuIndex selected = menu_layer_get_selected_index(s_menu_layer);
    int selected_stop = -1;
    if (s_num_stops > 0 && !is_alerts_row(selected.row)) {
        selected_stop = stop_for_row(selected.row);
    }
    for (int i = 0; i < s_num_stops; i++) {
        s_stops[i].alerts = (counts && i < len) ? counts[i] : 0;
    }
    s_alerts_total = total;
    menu_layer_reload_data(s_menu_layer);
    if (selected_stop >= 0 && selected_stop < s_num_stops) {
        select_row_quietly(row_for_stop(selected_stop));
    }
    update_edges();
    if (s_intro_count > 0) {
        intro_begin(s_intro_start);
    }
}

int find_departure(StopAt at, int count, const char *badge_text, const char *destination) {
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < count; i++) {
            const TransitStop *stop = at(i);
            if (!stop || ((stop->flags & STOP_CANCELLED) != 0) != (pass == 1)) {
                continue;
            }
            if (strncmp(stop->badge.text, badge_text, sizeof(stop->badge.text)) == 0 &&
                strncmp(stop->destination, destination, sizeof(stop->destination) - 1) == 0) {
                return i;
            }
        }
    }
    return -1;
}

static const TransitStop *nearby_at(int i) {
    return &s_stops[i];
}

bool transit_open_departure(const char *badge_text, const char *destination) {
    int i = find_departure(nearby_at, s_num_stops, badge_text, destination);
    if (i >= 0) {
        detail_show(&s_stops[i], i);
        return true;
    }
    return favorites_open_departure(badge_text, destination);
}

void transit_reset(void) {
    intro_finish();
    s_num_stops = 0;
    s_num_places = 0;
    s_alerts_total = 0;
    s_attribution[0] = '\0';
    menu_layer_reload_data(s_menu_layer);
    show_status(NULL);
}

static void reveal_list(void) {
    watchdog_stop();
    hide_status();
    menu_layer_reload_data(s_menu_layer);
    if (s_num_stops > 0) {
        select_row_quietly(row_for_stop(0));
    }
    update_edges();
    scroller_restart(s_scroller);
    reminder_stops_loaded();
    if (s_num_stops > 0 && window_stack_get_top_window() == s_main_window) {
        intro_start();
    } else {
        hint_show_if_wanted();
    }
}

void transit_show_rows(void) {
    status_depart(reveal_list);
}

#if PBL_API_EXISTS(app_glance_reload)
#define GLANCE_SLICES 6

static void format_clock(char *buffer, size_t size, time_t when) {
    struct tm *t = localtime(&when);
    if (clock_is_24h_style()) {
        snprintf(buffer, size, "%d:%02d", t->tm_hour, t->tm_min);
    } else {
        int hour = t->tm_hour % 12 == 0 ? 12 : t->tm_hour % 12;
        snprintf(buffer, size, "%d:%02d%s", hour, t->tm_min, t->tm_hour >= 12 ? "pm" : "am");
    }
}

static bool add_slice(AppGlanceReloadSession *session, time_t leaves, const char *badge, const char *destination) {
    char clock[10];
    format_clock(clock, sizeof(clock), leaves);
    char text[64];
    snprintf(text, sizeof(text), "%s  %s to %s", clock, badge, destination);
    AppGlanceSlice slice = {
        .layout = { .icon = APP_GLANCE_SLICE_DEFAULT_ICON, .subtitle_template_string = text },
        .expiration_time = leaves
    };
    return app_glance_add_slice(session, slice) == APP_GLANCE_RESULT_SUCCESS;
}

static void glance_reload(AppGlanceReloadSession *session, size_t limit, void *context) {
    time_t now = time(NULL);
    time_t after = now;
    size_t added = 0;
    if (picked_live() && added < limit && add_slice(session, s_picked.leaves, s_picked.badge, s_picked.destination)) {
        added++;
        after = s_picked.leaves;
    }
    int order[MAX_NEARBY_ROWS];
    int count = 0;
    for (int i = 0; i < s_num_stops; i++) {
        if (s_stops[i].flags & STOP_CANCELLED) {
            continue;
        }
        int at = count++;
        while (at > 0 && s_stops[order[at - 1]].next_time_minutes > s_stops[i].next_time_minutes) {
            order[at] = order[at - 1];
            at--;
        }
        order[at] = i;
    }
    for (int k = 0; k < count && added < limit && added < GLANCE_SLICES; k++) {
        const TransitStop *stop = &s_stops[order[k]];
        time_t leaves = s_loaded_at + stop->next_time_minutes * 60;
        if (leaves <= after) {
            continue;
        }
        if (add_slice(session, leaves, stop->badge.text, stop->destination)) {
            added++;
        }
    }
}

void transit_update_glance(void) {
    if (picked_live()) {
        persist_write_data(PERSIST_KEY_PICKED, &s_picked, sizeof(s_picked));
    }
    if (s_num_stops > 0 || picked_live()) {
        app_glance_reload(glance_reload, NULL);
    }
}
#else
void transit_update_glance(void) {
    if (picked_live()) {
        persist_write_data(PERSIST_KEY_PICKED, &s_picked, sizeof(s_picked));
    }
}
#endif
