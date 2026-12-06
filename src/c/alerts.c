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
#include "alerts.h"
#include "notch.h"
#include "phone.h"
#include "ui.h"

#define UNTIL_LEN 28
#define REQUEST_TRIES 6
#define REQUEST_RETRY_MS 400

#define SEVERITY_INFO 1
#define SEVERITY_SEVERE 3

typedef struct {
    char header[ALERT_HEADER_LEN + 1];
    char scope[ALERT_SCOPE_LEN + 1];
    uint8_t severity;
} AlertItem;

static AlertItem *s_items;
static int s_count;
static bool s_loaded;
static int s_scope;

void alerts_icon_draw(GContext *ctx, int x, int y) {
    graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite));
    for (int row = 0; row < ALERT_ICON_H; row++) {
        int half = row / 2;
        graphics_fill_rect(ctx, GRect(x + 7 - half, y + row, 2 + 2 * half, 1), 0, GCornerNone);
    }
    graphics_context_set_stroke_color(ctx, GColorBlack);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_line(ctx, GPoint(x + 7, y), GPoint(x, y + ALERT_ICON_H - 1));
    graphics_draw_line(ctx, GPoint(x + 8, y), GPoint(x + 15, y + ALERT_ICON_H - 1));
    graphics_draw_line(ctx, GPoint(x, y + ALERT_ICON_H - 1), GPoint(x + 15, y + ALERT_ICON_H - 1));
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, GRect(x + 7, y + 5, 2, 5), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(x + 7, y + 11, 2, 2), 0, GCornerNone);
}

#define BAR_HEIGHT PBL_IF_ROUND_ELSE(26, 22)

static void severity_colors(int severity, GColor *background, GColor *foreground) {
#ifdef PBL_COLOR
    if (severity >= SEVERITY_SEVERE) {
        *background = GColorRed;
        *foreground = GColorWhite;
    } else if (severity == SEVERITY_INFO) {
        *background = GColorCobaltBlue;
        *foreground = GColorWhite;
    } else {
        *background = GColorChromeYellow;
        *foreground = GColorBlack;
    }
#else
    *background = GColorBlack;
    *foreground = GColorWhite;
#endif
}

static void draw_bar(GContext *ctx, GRect bounds, const char *title, int severity) {
    GColor background, foreground;
    severity_colors(severity, &background, &foreground);
    graphics_context_set_fill_color(ctx, background);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
#ifdef PBL_ROUND
    int x = (bounds.size.w - (ALERT_ICON_W + 6 + text_width(title, font))) / 2;
#else
    int x = 6;
#endif
    alerts_icon_draw(ctx, x, (bounds.size.h - ALERT_ICON_H) / 2);
    graphics_context_set_text_color(ctx, foreground);
    graphics_draw_text(ctx, title, font, GRect(x + ALERT_ICON_W + 6, (bounds.size.h - 22) / 2 - 2, bounds.size.w - x - ALERT_ICON_W - 6, 24),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
}

static Window *s_text_window;
static ScrollLayer *s_scroll;
static TextLayer *s_header_text;
static TextLayer *s_body_text;
static TextLayer *s_until_text;
static Layer *s_notch;
static int s_current;
static char *s_body;
static char s_until[UNTIL_LEN];
static bool s_body_loaded;

#define ACTION_DISMISS 1
#define ACTION_NEXT 2

static Window *s_list_window;
static MenuLayer *s_list_menu;
static Layer *s_list_bar;
static Layer *s_text_bar;

static int wrapped_height(const char *text, GFont font, int width) {
    return graphics_text_layout_get_content_size(text, font, GRect(0, 0, width, 2000), GTextOverflowModeWordWrap, GTextAlignmentLeft).h;
}

static void layout_text(void) {
    Layer *root = window_get_root_layer(s_text_window);
    int screen_w = layer_get_bounds(root).size.w;
    layer_mark_dirty(s_text_bar);
    int pad = PBL_IF_ROUND_ELSE(24, 6);
    int w = screen_w - 2 * pad;
    int y = PBL_IF_ROUND_ELSE(8, 4);

    text_layer_set_text(s_header_text, s_items[s_current].header);
    text_layer_set_text(s_body_text, s_body_loaded ? s_body : "Loading...");
    text_layer_set_text(s_until_text, s_until);

    int header_h = wrapped_height(s_items[s_current].header, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), w) + 4;
    int body_h = wrapped_height(s_body_loaded ? s_body : "Loading...", fonts_get_system_font(FONT_KEY_GOTHIC_18), w) + 4;
    int until_h = s_until[0] ? 20 : 0;

    layer_set_frame(text_layer_get_layer(s_header_text), GRect(pad, y, w, header_h));
    y += header_h + 4;
    layer_set_frame(text_layer_get_layer(s_body_text), GRect(pad, y, w, body_h));
    y += body_h + 4;
    layer_set_frame(text_layer_get_layer(s_until_text), GRect(pad, y, w, until_h));
    y += until_h;
    y += PBL_IF_ROUND_ELSE(30, 6);

    scroll_layer_set_content_size(s_scroll, GSize(screen_w, y));
    scroll_layer_set_content_offset(s_scroll, GPointZero, false);
}

static void show_current(void) {
    s_body_loaded = false;
    s_body[0] = '\0';
    s_until[0] = '\0';
    layout_text();
    phone_send_retrying(MESSAGE_KEY_RequestAlertBody, s_current, REQUEST_TRIES, REQUEST_RETRY_MS, NULL);
}

void alerts_body(int index, const char *body, const char *until) {
    if (!s_text_window || index != s_current) {
        return;
    }
    copy_string(s_body, ALERT_BODY_LEN + 1, body);
    copy_string(s_until, sizeof(s_until), until);
    s_body_loaded = true;
    layout_text();
}

static void remove_current(void) {
    for (int i = s_current; i + 1 < s_count; i++) {
        s_items[i] = s_items[i + 1];
    }
    s_count--;
    menu_layer_reload_data(s_list_menu);
}

static void dismiss_current(void) {
    if (!phone_send(MESSAGE_KEY_Alert_Dismiss, s_current)) {
        vibes_short_pulse();
        return;
    }
    remove_current();
    if (s_count == 0) {
        window_stack_remove(s_text_window, false);
        window_stack_remove(s_list_window, true);
        return;
    }
    if (s_current >= s_count) {
        s_current = s_count - 1;
    }
    show_current();
}

static void next_alert(void) {
    s_current = (s_current + 1) % s_count;
    show_current();
}

static void action_done(int action) {
    if (!s_text_window) {
        return;
    }
    if (action == ACTION_DISMISS) {
        dismiss_current();
    } else if (action == ACTION_NEXT) {
        next_alert();
    }
}

static void text_select_handler(ClickRecognizerRef recognizer, void *context) {
    ActionMenuLevel *root = action_menu_level_create(2);
    actions_add(root, "Dismiss", ACTION_DISMISS);
    if (s_count > 1) {
        actions_add(root, "Next alert", ACTION_NEXT);
    }
    actions_open(root, PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite), action_done);
}

static void text_click_config(void *context) {
    window_single_click_subscribe(BUTTON_ID_SELECT, text_select_handler);
}

static TextLayer *make_text(Layer *parent, const char *font_key, GColor color) {
    TextLayer *layer = text_layer_create(GRectZero);
    text_layer_set_background_color(layer, GColorClear);
    text_layer_set_text_color(layer, color);
    text_layer_set_font(layer, fonts_get_system_font(font_key));
    scroll_layer_add_child(s_scroll, text_layer_get_layer(layer));
    return layer;
}

static void text_bar_update(Layer *layer, GContext *ctx) {
    draw_bar(ctx, layer_get_bounds(layer), s_items[s_current].scope, s_items[s_current].severity);
}

static void text_window_load(Window *window) {
    Layer *root = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(root);
    s_text_bar = layer_create(GRect(0, 0, bounds.size.w, BAR_HEIGHT));
    layer_set_update_proc(s_text_bar, text_bar_update);
    s_scroll = scroll_layer_create(GRect(0, BAR_HEIGHT, bounds.size.w, bounds.size.h - BAR_HEIGHT));
    scroll_layer_set_click_config_onto_window(s_scroll, window);
    scroll_layer_set_callbacks(s_scroll, (ScrollLayerCallbacks) { .click_config_provider = text_click_config });
    layer_add_child(root, scroll_layer_get_layer(s_scroll));
    layer_add_child(root, s_text_bar);

    s_header_text = make_text(root, FONT_KEY_GOTHIC_18_BOLD, GColorBlack);
    s_body_text = make_text(root, FONT_KEY_GOTHIC_18, GColorBlack);
    s_until_text = make_text(root, FONT_KEY_GOTHIC_14_BOLD, GColorDarkGray);
    s_notch = notch_create(bounds, GColorBlack);
    layer_add_child(root, s_notch);
    show_current();
}

static void text_window_unload(Window *window) {
    notch_destroy(s_notch);
    text_layer_destroy(s_until_text);
    text_layer_destroy(s_body_text);
    text_layer_destroy(s_header_text);
    scroll_layer_destroy(s_scroll);
    layer_destroy(s_text_bar);
    window_destroy(s_text_window);
    s_text_window = NULL;
    free(s_body);
    s_body = NULL;
}

static void text_show(int index) {
    if (s_text_window) {
        return;
    }
    s_body = malloc(ALERT_BODY_LEN + 1);
    if (!s_body) {
        return;
    }
    s_body[0] = '\0';
    s_current = index;
    s_text_window = window_create();
    window_set_window_handlers(s_text_window, (WindowHandlers) {
        .load = text_window_load,
        .unload = text_window_unload,
    });
    window_stack_push(s_text_window, true);
}

#define LIST_ROW_HEIGHT 66
#define LIST_PAD PBL_IF_ROUND_ELSE(16, 6)

static bool has_alerts(void) {
    return s_loaded && s_count > 0;
}

static uint16_t list_num_rows(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    return has_alerts() ? s_count : 1;
}

static int16_t list_cell_height(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    return LIST_ROW_HEIGHT;
}

static void list_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    GRect bounds = layer_get_bounds(cell_layer);
    bool selected = menu_cell_layer_is_highlighted(cell_layer);
    GColor background = GColorWhite;
    GColor text = GColorBlack;
#ifdef PBL_COLOR
    if (selected) {
        background = GColorPastelYellow;
    }
#else
    if (selected) {
        background = GColorBlack;
        text = GColorWhite;
    }
#endif
    graphics_context_set_fill_color(ctx, background);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    graphics_context_set_text_color(ctx, text);

    if (!has_alerts()) {
        graphics_draw_text(ctx, s_loaded ? "No alerts" : "Loading...", fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                           GRect(0, (bounds.size.h - 30) / 2, bounds.size.w, 30), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
        return;
    }
    const AlertItem *item = &s_items[cell_index->row];
    GColor chip_background, chip_foreground;
    severity_colors(item->severity, &chip_background, &chip_foreground);
    int x = LIST_PAD;
#ifdef PBL_COLOR
    graphics_context_set_fill_color(ctx, chip_background);
    graphics_fill_rect(ctx, GRect(0, 0, 4, bounds.size.h), 0, GCornerNone);
    x += 4;
#else
    if (selected) {
        chip_background = GColorWhite;
        chip_foreground = GColorBlack;
    }
#endif

    GFont chip_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
    int chip_w = text_width(item->scope, chip_font) + 10;
    if (chip_w > bounds.size.w - x - LIST_PAD) {
        chip_w = bounds.size.w - x - LIST_PAD;
    }
    graphics_context_set_fill_color(ctx, chip_background);
    graphics_fill_rect(ctx, GRect(x, 4, chip_w, 17), 4, GCornersAll);
    graphics_context_set_text_color(ctx, chip_foreground);
    graphics_draw_text(ctx, item->scope, chip_font, GRect(x + 5, 1, chip_w - 10, 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    if (item->severity >= SEVERITY_SEVERE) {
        alerts_icon_draw(ctx, x + chip_w + 6, 5);
    }

    graphics_context_set_text_color(ctx, text);
    graphics_draw_text(ctx, item->header, fonts_get_system_font(FONT_KEY_GOTHIC_18),
                       GRect(x, 22, bounds.size.w - x - LIST_PAD, 44), GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
}

static void list_select(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    if (has_alerts()) {
        text_show(cell_index->row);
    }
}

static void list_bar_update(Layer *layer, GContext *ctx) {
    draw_bar(ctx, layer_get_bounds(layer), s_scope < 0 ? "Alerts nearby" : "Alerts", 0);
}

static void list_window_load(Window *window) {
    Layer *root = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(root);
    s_list_bar = layer_create(GRect(0, 0, bounds.size.w, BAR_HEIGHT));
    layer_set_update_proc(s_list_bar, list_bar_update);
    s_list_menu = menu_layer_create(GRect(0, BAR_HEIGHT, bounds.size.w, bounds.size.h - BAR_HEIGHT));
    menu_layer_set_callbacks(s_list_menu, NULL, (MenuLayerCallbacks) {
        .get_num_rows = list_num_rows,
        .get_cell_height = list_cell_height,
        .draw_row = list_draw_row,
        .select_click = list_select,
    });
    menu_layer_set_click_config_onto_window(s_list_menu, window);
#ifdef PBL_ROUND
    menu_layer_set_center_focused(s_list_menu, true);
#endif
    layer_add_child(root, menu_layer_get_layer(s_list_menu));
    layer_add_child(root, s_list_bar);
    phone_send_retrying(MESSAGE_KEY_RequestAlerts, s_scope, REQUEST_TRIES, REQUEST_RETRY_MS, NULL);
}

static void list_window_unload(Window *window) {
    menu_layer_destroy(s_list_menu);
    s_list_menu = NULL;
    layer_destroy(s_list_bar);
    window_destroy(s_list_window);
    s_list_window = NULL;
    free(s_items);
    s_items = NULL;
}

void alerts_show(int scope) {
    if (s_list_window) {
        return;
    }
    s_items = malloc(sizeof(AlertItem) * MAX_ALERTS);
    if (!s_items) {
        return;
    }
    s_scope = scope;
    s_count = 0;
    s_loaded = false;
    s_list_window = window_create();
    window_set_window_handlers(s_list_window, (WindowHandlers) {
        .load = list_window_load,
        .unload = list_window_unload,
    });
    window_stack_push(s_list_window, true);
}

void alerts_list_item(int index, int count, const char *header, const char *scope, int severity) {
    if (!s_list_window || !s_items) {
        return;
    }
    if (count <= 0) {
        s_count = 0;
        s_loaded = true;
    } else {
        if (index == 0) {
            s_count = 0;
            s_loaded = false;
        }
        if (index >= 0 && index < MAX_ALERTS) {
            copy_string(s_items[index].header, sizeof(s_items[index].header), header);
            copy_string(s_items[index].scope, sizeof(s_items[index].scope), scope);
            s_items[index].severity = severity;
        }
        if (index == count - 1) {
            s_count = count < MAX_ALERTS ? count : MAX_ALERTS;
            s_loaded = true;
        }
    }
    if (s_list_menu) {
        menu_layer_reload_data(s_list_menu);
    }
}
