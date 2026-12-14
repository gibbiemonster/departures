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

#include "favorites.h"
#include "rows.h"
#include "edge.h"
#include "detail.h"
#include "settings.h"
#include "confirm.h"
#include "reminder.h"
#include "connection.h"
#include "phone.h"
#include "ui.h"

#define STALE_S 30
#define HEADER_H PBL_IF_ROUND_ELSE(24, 20)

typedef struct {
    TransitStop stop;
    char place[PLACE_LEN + 1];
    ConnectionBadges conn;
} FavoriteRow;

static bool is_connection(const FavoriteRow *row) {
    return (row->stop.flags & STOP_CONNECTION) != 0;
}

static FavoriteRow s_rows[MAX_FAVORITES];
static int s_num_rows;
static char s_attribution[ATTRIBUTION_LEN + 1];
static FavoriteRow s_next[MAX_FAVORITES];
static int s_num_next;
static char s_next_attribution[ATTRIBUTION_LEN + 1];
static bool s_next_ready;

static bool s_loaded;
static bool s_loading;
static bool s_wanted;
static bool s_open_entry;
static time_t s_loaded_at;
static char s_error[32];
static int s_count;

static Window *s_window;
static MenuLayer *s_menu;
static TextLayer *s_message;
static Scroller *s_scroller;
static EdgeClicks *s_edges;
static int s_footer_height;
static StatusBarLayer *s_status_bar;

static bool on_top(void) {
    return s_window && window_stack_get_top_window() == s_window;
}


static void requested(void) {
    s_loading = true;
}

static void request(void) {
    phone_send_retrying(MESSAGE_KEY_RequestFavorites, 1, 5, 300, requested);
}

static void request_with_tick(void) {
    if (phone_send_with_tick(MESSAGE_KEY_RequestFavorites, 1)) {
        requested();
    }
}


static int total_rows(void) {
    return s_num_rows > 0 ? s_num_rows + (s_attribution[0] ? 1 : 0) : 0;
}

static bool is_footer_row(int row) {
    return row >= s_num_rows;
}

static uint16_t num_sections(MenuLayer *menu, void *data) {
    return 1;
}

static uint16_t num_rows(MenuLayer *menu, uint16_t section, void *data) {
    return total_rows();
}

static int16_t header_height(MenuLayer *menu, uint16_t section, void *data) {
    return HEADER_H;
}

static void draw_header(GContext *ctx, const Layer *cell_layer, uint16_t section, void *data) {
    GRect bounds = layer_get_bounds(cell_layer);
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorLightGray, GColorWhite));
    graphics_draw_text(ctx, "Favorites", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(0, (bounds.size.h - 18) / 2 - 1, bounds.size.w, 18), GTextOverflowModeFill,
                       GTextAlignmentCenter, NULL);
}

static int16_t cell_height(MenuLayer *menu, MenuIndex *index, void *data) {
    if (is_footer_row(index->row)) {
        return s_footer_height;
    }
    return rows_height(menu_layer_get_selected_index(menu).row == index->row);
}

static void draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *index, void *data) {
    GRect bounds = layer_get_bounds(cell_layer);
    bool highlighted = menu_cell_layer_is_highlighted(cell_layer);
    if (is_footer_row(index->row)) {
        rows_draw_footer(ctx, bounds, s_attribution, s_scroller, highlighted);
        return;
    }
    const FavoriteRow *row = &s_rows[index->row];
    rows_draw(ctx, bounds, &row->stop, row->place, is_connection(row) ? &row->conn : NULL, s_scroller, highlighted,
              index->row < menu_layer_get_selected_index(s_menu).row);
}

static void draw_background(GContext *ctx, const Layer *cell_layer, bool highlight, void *data) {
}


#define ACTION_REMOVE 1

static int s_menu_row = -1;

static void row_menu_done(int action) {
    if (action == ACTION_REMOVE && !phone_send(MESSAGE_KEY_Toggle_Favorite, FAVORITE_INDEX_BASE + s_menu_row)) {
        vibes_long_pulse();
    }
}

static void open_row_menu(int row) {
    s_menu_row = row;
    ActionMenuLevel *root = action_menu_level_create(1);
    actions_add(root, is_connection(&s_rows[row]) ? "Remove connection" : "Remove from favorites", ACTION_REMOVE);
    actions_open(root, PBL_IF_COLOR_ELSE(s_rows[row].stop.color, GColorBlack), row_menu_done);
}

static void open_row(int row) {
    if (is_connection(&s_rows[row])) {
        connection_show(row, &s_rows[row].stop, &s_rows[row].conn);
        return;
    }
    detail_show(&s_rows[row].stop, FAVORITE_INDEX_BASE + row);
}

static void select_click(MenuLayer *menu, MenuIndex *index, void *data) {
    if (is_footer_row(index->row)) {
        return;
    }
    if (!is_connection(&s_rows[index->row]) && (s_rows[index->row].stop.flags & STOP_NO_TRIPS)) {
        open_row_menu(index->row);
        return;
    }
    open_row(index->row);
}

static void long_select_click(MenuLayer *menu, MenuIndex *index, void *data) {
    if (!is_footer_row(index->row)) {
        open_row_menu(index->row);
    }
}

static void update_edges(void) {
    edge_clicks_update(s_edges, menu_layer_get_selected_index(s_menu).row, total_rows());
}

static void selection_changed(MenuLayer *menu, MenuIndex new_index, MenuIndex old_index, void *data) {
    scroller_restart(s_scroller);
    update_edges();
}

static void scroller_redraw(void *context) {
    if (s_menu) {
        layer_mark_dirty(menu_layer_get_layer(s_menu));
    }
}


static void empty_long_up(ClickRecognizerRef recognizer, void *context) {
    request_with_tick();
}

static void open_settings(void) {
    s_loaded_at = 0;
    settings_show();
}

static void empty_long_down(ClickRecognizerRef recognizer, void *context) {
    open_settings();
}

static void empty_click_config(void *context) {
    window_long_click_subscribe(BUTTON_ID_UP, 0, empty_long_up, NULL);
    window_long_click_subscribe(BUTTON_ID_DOWN, 0, empty_long_down, NULL);
}

static void refresh_view(void) {
    if (!s_window) {
        return;
    }
    s_footer_height = rows_footer_height(s_attribution);
    bool empty = s_num_rows == 0;
    if (empty) {
        const char *text;
        if (s_error[0]) {
            text = s_error;
        } else if (!s_loaded) {
            text = "Loading favorites...";
        } else {
            text = "No favorites yet\n\nOpen a departure, press Select, and choose Add to favorites.";
        }
        text_layer_set_text(s_message, text);
        window_set_click_config_provider(s_window, empty_click_config);
    }
    layer_set_hidden(text_layer_get_layer(s_message), !empty);
    layer_set_hidden(menu_layer_get_layer(s_menu), empty);
    menu_layer_reload_data(s_menu);
    if (!empty) {
        int selected = menu_layer_get_selected_index(s_menu).row;
        if (selected >= s_num_rows) {
            menu_layer_set_selected_index(s_menu, MenuIndex(0, s_num_rows - 1), MenuRowAlignCenter, false);
        }
        edge_clicks_apply(s_edges);
        update_edges();
    }
    scroller_restart(s_scroller);
}

static void apply_next(void) {
    if (!s_next_ready) {
        return;
    }
    s_next_ready = false;
    memcpy(s_rows, s_next, sizeof(FavoriteRow) * s_num_next);
    s_num_rows = s_num_next;
    memcpy(s_attribution, s_next_attribution, sizeof(s_attribution));
    refresh_view();
}


static void window_load(Window *window) {
    Layer *root = window_get_root_layer(window);
    GRect list = layer_get_bounds(root);
    s_status_bar = ui_status_bar(root, &list);

    s_scroller = scroller_create(scroller_redraw, NULL);
    s_menu = menu_layer_create(list);
    menu_layer_set_callbacks(s_menu, NULL, (MenuLayerCallbacks) {
        .get_num_sections = num_sections,
        .get_num_rows = num_rows,
        .get_header_height = header_height,
        .draw_header = draw_header,
        .get_cell_height = cell_height,
        .draw_row = draw_row,
        .draw_background = draw_background,
        .select_click = select_click,
        .select_long_click = long_select_click,
        .selection_changed = selection_changed,
    });
#ifdef PBL_ROUND
    menu_layer_set_center_focused(s_menu, true);
#endif
    layer_add_child(root, menu_layer_get_layer(s_menu));
    s_edges = edge_clicks_create(window, s_menu, request_with_tick, open_settings);

    GRect text = grect_inset(list, GEdgeInsets(PBL_IF_ROUND_ELSE(40, 24), PBL_IF_ROUND_ELSE(20, 10), 0));
    s_message = text_layer_create(text);
    text_layer_set_background_color(s_message, GColorClear);
    text_layer_set_text_color(s_message, GColorWhite);
    text_layer_set_font(s_message, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
    text_layer_set_text_alignment(s_message, GTextAlignmentCenter);
    layer_add_child(root, text_layer_get_layer(s_message));

    refresh_view();
}

static void window_appear(Window *window) {
    apply_next();
    if (!s_loading && (!s_loaded || time(NULL) - s_loaded_at >= STALE_S)) {
        request();
    }
}

static void window_disappear(Window *window) {
    s_open_entry = false;
}

static void window_unload(Window *window) {
    text_layer_destroy(s_message);
    edge_clicks_destroy(s_edges);
    s_edges = NULL;
    menu_layer_destroy(s_menu);
    s_menu = NULL;
    scroller_destroy(s_scroller);
    s_scroller = NULL;
    if (s_status_bar) {
        status_bar_layer_destroy(s_status_bar);
    }
    window_destroy(s_window);
    s_window = NULL;
}

void favorites_show(void) {
    s_wanted = true;
    transit_dismiss_hint();
    if (s_window) {
        return;
    }
    s_window = window_create();
    window_set_background_color(s_window, GColorBlack);
    window_set_window_handlers(s_window, (WindowHandlers) {
        .load = window_load,
        .appear = window_appear,
        .disappear = window_disappear,
        .unload = window_unload,
    });
    window_stack_push(s_window, true);
}

void favorites_show_entry(void) {
    favorites_show();
    s_open_entry = true;
}

static void open_entry(int row) {
    if (!s_open_entry || !on_top()) {
        return;
    }
    s_open_entry = false;
    if (row < 0 || row >= s_num_rows) {
        return;
    }
    menu_layer_set_selected_index(s_menu, MenuIndex(0, row), MenuRowAlignCenter, false);
    update_edges();
    if (is_connection(&s_rows[row]) || !(s_rows[row].stop.flags & STOP_NO_TRIPS)) {
        open_row(row);
    }
}

int favorites_count(void) {
    return s_count;
}

void favorites_set_count(int count) {
    s_count = count;
    s_loaded_at = 0;
    if (on_top() && s_loaded && !s_loading) {
        request();
    }
    transit_favorites_changed();
}

void favorites_begin(void) {
    s_num_next = 0;
    s_next_ready = false;
    s_loading = true;
}

void favorites_add_stop(const TransitStop *stop, const char *place, const ConnectionBadges *conn) {
    if (s_num_next >= MAX_FAVORITES) {
        return;
    }
    FavoriteRow *row = &s_next[s_num_next++];
    row->stop = *stop;
    if (conn) {
        row->conn = *conn;
    } else {
        memset(&row->conn, 0, sizeof(row->conn));
    }
    copy_string(row->place, sizeof(row->place), place);
}

void favorites_done(const char *attribution, int quick_row) {
    copy_string(s_next_attribution, sizeof(s_next_attribution), attribution);
    s_next_ready = true;
    s_loading = false;
    s_loaded = true;
    s_loaded_at = time(NULL);
    s_error[0] = '\0';
    if (!s_window || on_top()) {
        apply_next();
    }
    open_entry(quick_row);
    reminder_stops_loaded();
}

void favorites_error(const char *message) {
    s_loading = false;
    copy_string(s_error, sizeof(s_error), message);
    refresh_view();
}

void favorites_toggled(int index, int result) {
    TransitStop *stop = transit_stop_at(index);
    GColor color = PBL_IF_COLOR_ELSE(stop ? stop->color : GColorDarkGray, GColorWhite);
    if (result != FAV_RESULT_ADDED && result != FAV_RESULT_REMOVED) {
        vibes_long_pulse();
        if (result == FAV_RESULT_FULL) {
            static char s_full[24];
            snprintf(s_full, sizeof(s_full), "%d at most", MAX_FAVORITES);
            confirm_show(CONFIRM_CROSS, color, "Favorites full", s_full);
        }
        return;
    }
    bool connection = stop && (stop->flags & STOP_CONNECTION);
    if (stop && !connection) {
        if (result == FAV_RESULT_ADDED) {
            stop->flags |= STOP_FAVORITE;
        } else {
            stop->flags &= ~STOP_FAVORITE;
        }
    }
    confirm_show(result == FAV_RESULT_ADDED ? CONFIRM_FAVORITE_ADDED : CONFIRM_FAVORITE_REMOVED, connection ? PBL_IF_COLOR_ELSE(stop->badge.color, GColorWhite) : color,
                 connection ? "Connection removed" : result == FAV_RESULT_ADDED ? "Added to favorites" : "Removed from favorites", NULL);
    s_loaded_at = 0;
}

void favorites_phone_connection(bool connected) {
    if (s_num_rows > 0) {
        return;
    }
    if (!connected) {
        s_loading = false;
        copy_string(s_error, sizeof(s_error), "Couldn't load favorites");
        refresh_view();
    } else if (s_error[0]) {
        s_error[0] = '\0';
        refresh_view();
        if (s_wanted) {
            request();
        }
    }
}

void favorites_phone_ready(void) {
    if (s_wanted && !s_loaded) {
        request();
    }
}

TransitStop *favorites_stop_at(int row) {
    return (row >= 0 && row < s_num_rows) ? &s_rows[row].stop : NULL;
}

static const TransitStop *departure_at(int i) {
    const TransitStop *stop = &s_rows[i].stop;
    return (stop->flags & (STOP_NO_TRIPS | STOP_CONNECTION)) ? NULL : stop;
}

bool favorites_open_departure(const char *badge_text, const char *destination) {
    int i = find_departure(departure_at, s_num_rows, badge_text, destination);
    if (i >= 0) {
        detail_show(&s_rows[i].stop, FAVORITE_INDEX_BASE + i);
        return true;
    }
    if (!s_loaded) {
        s_wanted = true;
        if (!s_loading) {
            request();
        }
    }
    return false;
}
