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

#include "status.h"
#include "motion.h"

#define STOPS 4
#define MOVE_MS 420
#define DWELL_MS 260
#define CYCLE_MS ((STOPS + 1) * MOVE_MS + STOPS * DWELL_MS)

#define MIN_SHOWN_MS 600
#define DEPART_MS 480

#define ERROR_PIN_MS 460
#define ERROR_TEXT_START_MS 120
#define ERROR_TEXT_MS 360
#define ERROR_SETTLED_MS (ERROR_TEXT_START_MS + ERROR_TEXT_MS)
#define TEXT_RISE 12

#define LINE_W 3
#define STOP_R 5
#define VEHICLE_R 8

#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
#define TITLE_FONT FONT_KEY_GOTHIC_28_BOLD
#define HINT_FONT FONT_KEY_GOTHIC_24
#else
#define TITLE_FONT FONT_KEY_GOTHIC_24_BOLD
#define HINT_FONT FONT_KEY_GOTHIC_18
#endif

typedef enum {
    KIND_LOADING,
    KIND_NO_DEPARTURES,
    KIND_NO_LOCATION,
    KIND_FAILED,
} Kind;

static Layer *s_layer;
static AppTimer *s_timer;
static uint32_t s_start;
static bool s_dark;
static Kind s_kind;
static char s_title[32];
static const char *s_hint;
static StatusDone s_depart_done;
static uint32_t s_depart_at;

static GColor ink(void) {
    return s_dark ? GColorWhite : GColorBlack;
}

static GColor paper(void) {
    return s_dark ? GColorBlack : GColorWhite;
}

static GColor accent(void) {
    return PBL_IF_COLOR_ELSE(s_dark ? GColorVividCerulean : GColorCobaltBlue, ink());
}


static int stop_x(GRect bounds, int k) {
    return bounds.size.w / 8 + k * bounds.size.w / 4;
}

static void draw_stop(GContext *ctx, GPoint at) {
    graphics_context_set_fill_color(ctx, ink());
    graphics_fill_circle(ctx, at, STOP_R);
    graphics_context_set_fill_color(ctx, paper());
    graphics_fill_circle(ctx, at, STOP_R - 2);
}

static void draw_line(GContext *ctx, GPoint from, GPoint to) {
    graphics_context_set_stroke_color(ctx, ink());
    graphics_context_set_stroke_width(ctx, LINE_W);
    graphics_draw_line(ctx, from, to);
    graphics_context_set_stroke_width(ctx, 1);
}

static int vehicle_position(int32_t elapsed) {
    int32_t t = elapsed % CYCLE_MS;
    for (int k = -1; k < STOPS; k++) {
        if (t < MOVE_MS) {
            return k * MOTION_ONE + motion_ease_in_out(t, MOVE_MS);
        }
        t -= MOVE_MS;
        if (k + 1 < STOPS) {
            if (t < DWELL_MS) {
                return (k + 1) * MOTION_ONE;
            }
            t -= DWELL_MS;
        }
    }
    return STOPS * MOTION_ONE;
}

static void draw_vehicle(GContext *ctx, GPoint at) {
    graphics_context_set_fill_color(ctx, paper());
    graphics_fill_circle(ctx, at, VEHICLE_R + 2);
    graphics_context_set_fill_color(ctx, accent());
    graphics_fill_circle(ctx, at, VEHICLE_R);
}

static void draw_pin(GContext *ctx, GPoint tip) {
    int r = 9;
    GPoint head = GPoint(tip.x, tip.y - 2 * r - 2);
    GColor color = PBL_IF_COLOR_ELSE(GColorSunsetOrange, ink());
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_circle(ctx, head, r);
    GPathInfo info = {
        .num_points = 3,
        .points = (GPoint[]) { { head.x - r + 1, head.y + 3 }, { head.x + r - 1, head.y + 3 }, { tip.x, tip.y } },
    };
    GPath *path = gpath_create(&info);
    if (path) {
        gpath_draw_filled(ctx, path);
        gpath_destroy(path);
    }
    graphics_context_set_fill_color(ctx, paper());
    graphics_fill_circle(ctx, head, r / 3 + 1);
}

static void draw_picture(GContext *ctx, GRect bounds, int line_y, int32_t elapsed) {
    int w = bounds.size.w;
    if (s_kind == KIND_FAILED) {
        int gap = 8;
        int drop = motion_lerp(0, 6, motion_ease_out_back(elapsed, ERROR_PIN_MS));
        draw_line(ctx, GPoint(-4, line_y), GPoint(w / 2 - gap, line_y));
        draw_line(ctx, GPoint(w / 2 + gap, line_y + drop), GPoint(w + 4, line_y + drop));
        for (int k = 0; k < STOPS; k++) {
            int x = stop_x(bounds, k);
            draw_stop(ctx, GPoint(x, x > w / 2 ? line_y + drop : line_y));
        }
        return;
    }

    draw_line(ctx, GPoint(-4, line_y), GPoint(w + 4, line_y));
    for (int k = 0; k < STOPS; k++) {
        draw_stop(ctx, GPoint(stop_x(bounds, k), line_y));
    }
    if (s_kind == KIND_LOADING) {
        int position = vehicle_position(elapsed);
        int32_t away = motion_now_ms() - s_depart_at;
        if (s_depart_done && away >= 0) {
            int from = vehicle_position(s_depart_at - s_start);
            int t = MOTION_ONE - motion_ease_out(DEPART_MS - away, DEPART_MS);
            position = motion_lerp(from, (STOPS + 1) * MOTION_ONE, t);
        }
        int x = w / 8 + position * (w / 4) / MOTION_ONE;
        draw_vehicle(ctx, GPoint(x, line_y));
    } else if (s_kind == KIND_NO_LOCATION) {
        int y = motion_lerp(line_y - 50, line_y - LINE_W, motion_ease_out_back(elapsed, ERROR_PIN_MS));
        draw_pin(ctx, GPoint(w / 2, y));
    }
}


static void draw_words(GContext *ctx, GRect bounds, int top, int32_t elapsed) {
    int rise = 0;
    if (s_kind != KIND_LOADING) {
        if (elapsed < ERROR_TEXT_START_MS) {
            return;
        }
        rise = TEXT_RISE * (MOTION_ONE - motion_ease_out(elapsed - ERROR_TEXT_START_MS, ERROR_TEXT_MS)) / MOTION_ONE;
    }
    int pad = PBL_IF_ROUND_ELSE(bounds.size.w / 7, 6);
    GRect box = GRect(pad, top + rise, bounds.size.w - 2 * pad, bounds.size.h - top);
    GFont title_font = fonts_get_system_font(TITLE_FONT);
    graphics_context_set_text_color(ctx, ink());
    graphics_draw_text(ctx, s_title, title_font, box, GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    if (s_hint) {
        int title_h = graphics_text_layout_get_content_size(s_title, title_font, box, GTextOverflowModeWordWrap,
                                                            GTextAlignmentCenter).h;
        box.origin.y += title_h + 2;
        box.size.h -= title_h + 2;
        graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(s_dark ? GColorLightGray : GColorDarkGray, ink()));
        graphics_draw_text(ctx, s_hint, fonts_get_system_font(HINT_FONT), box, GTextOverflowModeWordWrap,
                           GTextAlignmentCenter, NULL);
    }
}

static void update_proc(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    graphics_context_set_fill_color(ctx, paper());
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
#ifdef PBL_COLOR
    graphics_context_set_antialiased(ctx, true);
#endif
    int line_y = bounds.size.h * 30 / 100;
    int32_t elapsed = motion_now_ms() - s_start;
    draw_picture(ctx, bounds, line_y, elapsed);
    draw_words(ctx, bounds, line_y + 18, elapsed);
}

static void frame(void *data) {
    s_timer = NULL;
    if (!s_layer || layer_get_hidden(s_layer)) {
        return;
    }
    if (s_depart_done && (int32_t)(motion_now_ms() - s_depart_at) >= DEPART_MS) {
        StatusDone done = s_depart_done;
        s_depart_done = NULL;
        done();
        return;
    }
    layer_mark_dirty(s_layer);
    if (s_kind == KIND_LOADING || motion_now_ms() - s_start < ERROR_SETTLED_MS + MOTION_FRAME_MS) {
        s_timer = app_timer_register(MOTION_FRAME_MS, frame, NULL);
    }
}

static void show(Kind kind, const char *title, const char *hint) {
    if (!s_layer) {
        return;
    }
    bool restart = layer_get_hidden(s_layer) || kind != s_kind || kind != KIND_LOADING;
    s_depart_done = NULL;
    s_kind = kind;
    strncpy(s_title, title, sizeof(s_title) - 1);
    s_title[sizeof(s_title) - 1] = '\0';
    s_hint = hint;
    layer_set_hidden(s_layer, false);
    if (restart) {
        s_start = motion_now_ms();
    }
    if (!s_timer) {
        s_timer = app_timer_register(MOTION_FRAME_MS, frame, NULL);
    }
    layer_mark_dirty(s_layer);
}

void status_loading(void) {
    show(KIND_LOADING, "Finding departures", NULL);
}

void status_error(const char *message) {
    if (strcmp(message, "No departures nearby") == 0) {
        show(KIND_NO_DEPARTURES, "Nothing nearby", "Select to widen the search in settings");
    } else if (strcmp(message, "No location") == 0) {
        show(KIND_NO_LOCATION, "Where are you?", "Turn on location access on your phone");
    } else if (strcmp(message, "Couldn't load") == 0) {
        show(KIND_FAILED, "Couldn't load", "Hold up to try again");
    } else {
        show(KIND_FAILED, message, "Hold up to try again");
    }
}

bool status_is_loading(void) {
    return s_layer && !layer_get_hidden(s_layer) && s_kind == KIND_LOADING && !s_depart_done;
}

void status_depart(StatusDone done) {
    if (s_layer && !layer_get_hidden(s_layer) && s_kind == KIND_LOADING) {
        uint32_t earliest = s_start + MIN_SHOWN_MS;
        uint32_t now = motion_now_ms();
        if (!s_depart_done) {
            s_depart_at = (int32_t)(earliest - now) > 0 ? earliest : now;
        }
        s_depart_done = done;
        return;
    }
    done();
}

void status_hide(void) {
    if (!s_layer) {
        return;
    }
    s_depart_done = NULL;
    layer_set_hidden(s_layer, true);
    if (s_timer) {
        app_timer_cancel(s_timer);
        s_timer = NULL;
    }
}

void status_init(Layer *parent, GRect bounds, bool dark) {
    s_dark = dark;
    s_layer = layer_create(bounds);
    layer_set_update_proc(s_layer, update_proc);
    layer_set_hidden(s_layer, true);
    layer_add_child(parent, s_layer);
    status_loading();
}

void status_deinit(void) {
    status_hide();
    layer_destroy(s_layer);
    s_layer = NULL;
}
