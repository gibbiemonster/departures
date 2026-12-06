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

#include "confirm.h"
#include "badge.h"
#include "motion.h"
#include "pdc.h"
#include "ui.h"

#define BURST_MS 320
#define ICON_START_MS 200
#define ICON_MS 380
#define TEXT_START_MS 380
#define TEXT_MS 360
#define TEXT_RISE 16
#define DISMISS_MS 1700
#define CLOCK_LINGER_MS 500
#define CLOCK_MIN_MS 1500

#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
#define TITLE_FONT FONT_KEY_GOTHIC_28_BOLD
#define TITLE_H 34
#define SUBTITLE_FONT FONT_KEY_GOTHIC_24
#define SUBTITLE_H 28
#else
#define TITLE_FONT FONT_KEY_GOTHIC_24_BOLD
#define TITLE_H 30
#define SUBTITLE_FONT FONT_KEY_GOTHIC_18
#define SUBTITLE_H 22
#endif

static Window *s_window;
static Layer *s_layer;
static AppTimer *s_timer;
static uint32_t s_start;
static ConfirmIcon s_icon;
static GColor s_color;
static char s_title[32];
static char s_subtitle[32];
static GDrawCommandSequence *s_clock;

static uint32_t pdc_resource(ConfirmIcon icon) {
    switch (icon) {
        case CONFIRM_CLOCK_SET: return RESOURCE_ID_CLOCK_CONFIRM;
        case CONFIRM_CLOCK_CANCELED: return RESOURCE_ID_CLOCK_EXPLODE;
        case CONFIRM_FAVORITE_ADDED: return RESOURCE_ID_ADD_FAVORITE;
        case CONFIRM_FAVORITE_REMOVED: return RESOURCE_ID_REMOVE_FAVORITE;
        default: return 0;
    }
}

static bool is_pdc(ConfirmIcon icon) {
    return pdc_resource(icon) != 0;
}

#define CLOCK_TEXT_H (4 + TITLE_H + 4 + SUBTITLE_H)
#define CLOCK_MARGIN(bounds) PBL_IF_ROUND_ELSE((bounds).size.h / 10, 6)

static int icon_size(GRect bounds) {
    if (!is_pdc(s_icon)) {
        return bounds.size.w * 30 / 144;
    }
    int wide = bounds.size.w * 80 / 144;
    int tall = bounds.size.h - CLOCK_TEXT_H - 2 * CLOCK_MARGIN(bounds);
    return wide < tall ? wide : tall;
}

static int icon_center_y(GRect bounds) {
    if (!is_pdc(s_icon)) {
        return bounds.size.h * 37 / 100;
    }
    int size = icon_size(bounds);
    return (bounds.size.h - size - CLOCK_TEXT_H) / 2 + size / 2;
}

static uint32_t settled_ms(void) {
    uint32_t text = TEXT_START_MS + TEXT_MS;
    if (s_clock) {
        uint32_t clock = ICON_START_MS + gdraw_command_sequence_get_total_duration(s_clock);
        return clock > text ? clock : text;
    }
    return text;
}

static GPoint lerp(GPoint a, GPoint b, int t) {
    return GPoint(a.x + (b.x - a.x) * t / MOTION_ONE, a.y + (b.y - a.y) * t / MOTION_ONE);
}

static void draw_partial(GContext *ctx, GPoint a, GPoint b, GPoint c, int split, int t) {
    if (t <= 0) {
        return;
    }
    if (t < split) {
        graphics_draw_line(ctx, a, lerp(a, b, t * MOTION_ONE / split));
        return;
    }
    graphics_draw_line(ctx, a, b);
    if (t > split) {
        graphics_draw_line(ctx, b, lerp(b, c, (t - split) * MOTION_ONE / (MOTION_ONE - split)));
    }
}

static void draw_icon(GContext *ctx, GPoint center, int size, int t, GColor ink) {
    graphics_context_set_stroke_color(ctx, ink);
    graphics_context_set_stroke_width(ctx, (size / 6) | 1);
    if (s_icon == CONFIRM_CHECK) {
        GPoint a = GPoint(center.x - size * 45 / 100, center.y + size * 2 / 100);
        GPoint b = GPoint(center.x - size * 12 / 100, center.y + size * 35 / 100);
        GPoint c = GPoint(center.x + size * 50 / 100, center.y - size * 35 / 100);
        draw_partial(ctx, a, b, c, 333, t);
    } else {
        int h = size * 38 / 100;
        int half = MOTION_ONE / 2;
        GPoint a = GPoint(center.x - h, center.y - h);
        GPoint b = GPoint(center.x + h, center.y + h);
        graphics_draw_line(ctx, a, lerp(a, b, (t < half ? t : half) * 2));
        if (t > half) {
            GPoint c = GPoint(center.x + h, center.y - h);
            GPoint d = GPoint(center.x - h, center.y + h);
            graphics_draw_line(ctx, c, lerp(c, d, (t - half) * 2));
        }
    }
    graphics_context_set_stroke_width(ctx, 1);
}

static void draw_text(GContext *ctx, GRect bounds, int top, int elapsed, GColor ink) {
    if (elapsed < TEXT_START_MS) {
        return;
    }
    int eased = motion_ease_out_back(elapsed - TEXT_START_MS, TEXT_MS);
    int y = top + TEXT_RISE * (MOTION_ONE - eased) / MOTION_ONE;
    int pad = PBL_IF_ROUND_ELSE(bounds.size.w / 8, 4);
    GFont title_font = fonts_get_system_font(TITLE_FONT);
    GRect line = GRect(pad, y, bounds.size.w - 2 * pad, 2 * TITLE_H);
    int title_h = graphics_text_layout_get_content_size(s_title, title_font, line, GTextOverflowModeWordWrap,
                                                        GTextAlignmentCenter).h;
    graphics_context_set_text_color(ctx, ink);
    graphics_draw_text(ctx, s_title, title_font, line, GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    if (s_subtitle[0]) {
        line.origin.y += title_h + 4;
        line.size.h = SUBTITLE_H;
        graphics_draw_text(ctx, s_subtitle, fonts_get_system_font(SUBTITLE_FONT), line,
                           GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    }
}

static void update_proc(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    int elapsed = motion_now_ms() - s_start;
#ifdef PBL_COLOR
    graphics_context_set_antialiased(ctx, true);
    GColor fill = s_color;
    GColor ink = badge_readable_text(s_color);
#else
    GColor fill = GColorWhite;
    GColor ink = GColorBlack;
#endif

    GPoint middle = grect_center_point(&bounds);
    motion_draw_burst(ctx, bounds, fill, elapsed, BURST_MS);

    int size = icon_size(bounds);
    GPoint icon_center = GPoint(middle.x, icon_center_y(bounds));
    if (is_pdc(s_icon)) {
        if (elapsed >= ICON_START_MS) {
            pdc_draw(ctx, s_clock, elapsed - ICON_START_MS,
                     GPoint(icon_center.x - size / 2, icon_center.y - size / 2));
        }
        draw_text(ctx, bounds, icon_center.y + size / 2 + 4, elapsed, ink);
        return;
    }
    draw_icon(ctx, icon_center, size, motion_ease_out(elapsed - ICON_START_MS, ICON_MS), ink);
    draw_text(ctx, bounds, icon_center.y + size * 6 / 10 + 4, elapsed, ink);
}

static void dismiss(void) {
    if (s_window) {
        window_stack_remove(s_window, true);
    }
}

static void frame(void *data) {
    s_timer = NULL;
    uint32_t elapsed = motion_now_ms() - s_start;
    uint32_t dismiss_at = DISMISS_MS;
    if (s_clock) {
        dismiss_at = settled_ms() + CLOCK_LINGER_MS;
        if (dismiss_at < CLOCK_MIN_MS) {
            dismiss_at = CLOCK_MIN_MS;
        }
    }
    if (elapsed >= dismiss_at) {
        dismiss();
        return;
    }
    layer_mark_dirty(s_layer);
    uint32_t settled = settled_ms();
    s_timer = app_timer_register(elapsed < settled ? MOTION_FRAME_MS : dismiss_at - elapsed, frame, NULL);
}

static void click_handler(ClickRecognizerRef recognizer, void *context) {
    dismiss();
}

static void click_config(void *context) {
    window_single_click_subscribe(BUTTON_ID_UP, click_handler);
    window_single_click_subscribe(BUTTON_ID_SELECT, click_handler);
    window_single_click_subscribe(BUTTON_ID_DOWN, click_handler);
}

static void window_load(Window *window) {
    Layer *root = window_get_root_layer(window);
    s_layer = layer_create(layer_get_bounds(root));
    layer_set_update_proc(s_layer, update_proc);
    layer_add_child(root, s_layer);
    window_set_click_config_provider(window, click_config);
    if (is_pdc(s_icon)) {
        s_clock = pdc_load(pdc_resource(s_icon), icon_size(layer_get_bounds(root)), 1);
    }
    s_start = motion_now_ms();
    s_timer = app_timer_register(MOTION_FRAME_MS, frame, NULL);
}

static void window_unload(Window *window) {
    if (s_timer) {
        app_timer_cancel(s_timer);
        s_timer = NULL;
    }
    if (s_clock) {
        gdraw_command_sequence_destroy(s_clock);
        s_clock = NULL;
    }
    layer_destroy(s_layer);
    s_layer = NULL;
    window_destroy(s_window);
    s_window = NULL;
}

void confirm_show(ConfirmIcon icon, GColor color, const char *title, const char *subtitle) {
    if (s_window) {
        window_stack_remove(s_window, false);
    }
    s_icon = icon;
    s_color = color;
    copy_string(s_title, sizeof(s_title), title);
    copy_string(s_subtitle, sizeof(s_subtitle), subtitle);

    s_window = window_create();
    window_set_background_color(s_window, GColorClear);
    window_set_window_handlers(s_window, (WindowHandlers) { .load = window_load, .unload = window_unload });
    window_stack_push(s_window, false);
}

