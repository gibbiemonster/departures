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
#include "detail.h"
#include "scroller.h"
#include "alerts.h"
#include "notch.h"
#include "reminder.h"
#include "glyphs.h"
#include "motion.h"
#include "confirm.h"
#include "phone.h"
#include "ui.h"

#define SCROLL_REPEAT_MS 120
#define REFRESH_MS 15000
#define STOP_ROWS 5

#ifdef PBL_PLATFORM_EMERY
#define VEHICLE_WIDTH 64
#else
#define VEHICLE_WIDTH 50
#endif

#ifndef PBL_ROUND
#ifdef PBL_PLATFORM_EMERY
#define BADGE_HEIGHT 34
#define ROW_HEIGHT 32
#define HEADER_HEIGHT 66
#define BADGE_Y 3
#define HEAD_NAME_FONT FONT_KEY_GOTHIC_28_BOLD
#define HEAD_NAME_H 32
#define HEAD_SUB_FONT FONT_KEY_GOTHIC_24
#define HEAD_SUB_Y 34
#define HEAD_SUB_H 28
#define HEAD_VEHICLE_FONT FONT_KEY_GOTHIC_24_BOLD
#define HEAD_VEHICLE_Y 2
#define ROW_FONT FONT_KEY_GOTHIC_24
#define ROW_BOLD FONT_KEY_GOTHIC_24_BOLD
#define ROW_SUBFONT FONT_KEY_GOTHIC_18_BOLD
#define ROW_TIME_W 48
#define ROW_DOT_R 4
#define ROW_VEHICLE_R 9
#else
#define BADGE_HEIGHT 26
#define ROW_HEIGHT 22
#define HEADER_HEIGHT 50
#define BADGE_Y 2
#define HEAD_NAME_FONT FONT_KEY_GOTHIC_24_BOLD
#define HEAD_NAME_H 28
#define HEAD_SUB_FONT FONT_KEY_GOTHIC_18
#define HEAD_SUB_Y 28
#define HEAD_SUB_H 22
#define HEAD_VEHICLE_FONT FONT_KEY_GOTHIC_18_BOLD
#define HEAD_VEHICLE_Y 3
#define ROW_FONT FONT_KEY_GOTHIC_18
#define ROW_BOLD FONT_KEY_GOTHIC_18_BOLD
#define ROW_SUBFONT FONT_KEY_GOTHIC_14_BOLD
#define ROW_TIME_W 34
#define ROW_DOT_R 3
#define ROW_VEHICLE_R 7
#endif
#endif

typedef struct {
    char name[PLACE_LEN + 1];
    int minutes;
    int flags;
} TripStop;

static Window *s_window;
static Layer *s_stops_layer;
static char s_vehicle[12];
#ifndef PBL_ROUND
static Layer *s_header_layer;
static TextLayer *s_name_layer;
static TextLayer *s_destination_layer;
static TextLayer *s_vehicle_layer;
static char s_destination_text[NAME_LEN + 12];
static int s_badge_x;
static int s_name_width;
#endif
static PhonePoll s_poll;
static Scroller *s_scroller;
static bool s_names_changed;
static const TransitStop *s_stop;
static int s_index;

static Layer *s_notch;

static TripStop s_trip[MAX_TRIP_STOPS];
static int s_trip_count;
static bool s_trip_loaded;
static int s_offset;

static void bounce_scrolled(int from_offset, int delta);
static void bounce_blocked(int delta);
static void bounce_stop(void);
static int bounce_dy(int i, int row_h);
static int shown_offset(void);


#define INTRO_ROW_MS 380
#define INTRO_STAGGER_MS 70
#define INTRO_TOTAL_MS ((STOP_ROWS - 1) * INTRO_STAGGER_MS + INTRO_ROW_MS)

static bool s_intro_active;
static uint32_t s_intro_start;
static AppTimer *s_intro_timer;

static void intro_stop(void) {
    s_intro_active = false;
    if (s_intro_timer) {
        app_timer_cancel(s_intro_timer);
        s_intro_timer = NULL;
    }
}

static void intro_frame(void *data) {
    s_intro_timer = NULL;
    if (motion_now_ms() - s_intro_start >= INTRO_TOTAL_MS) {
        s_intro_active = false;
    } else {
        s_intro_timer = app_timer_register(MOTION_FRAME_MS, intro_frame, NULL);
    }
    layer_mark_dirty(s_stops_layer);
}

static void intro_start(void) {
    intro_stop();
    bounce_stop();
    s_intro_active = true;
    s_intro_start = motion_now_ms();
    s_intro_timer = app_timer_register(MOTION_FRAME_MS, intro_frame, NULL);
}

static int intro_dy(int i, int resting_y, int bottom) {
    if (!s_intro_active) {
        return 0;
    }
    int eased = motion_ease_out_back((int32_t)(motion_now_ms() - s_intro_start) - i * INTRO_STAGGER_MS, INTRO_ROW_MS);
    return (bottom - resting_y) * (MOTION_ONE - eased) / MOTION_ONE;
}

#define SLIDE_MS 750

static char s_vehicle_at[PLACE_LEN + 1];
static int s_slide_from = -1;
static int s_slide_to = -1;
static uint32_t s_slide_start;
static AppTimer *s_slide_timer;

static void slide_stop(void) {
    s_slide_from = -1;
    s_slide_to = -1;
    if (s_slide_timer) {
        app_timer_cancel(s_slide_timer);
        s_slide_timer = NULL;
    }
}

static void slide_frame(void *data) {
    s_slide_timer = NULL;
    if (motion_now_ms() - s_slide_start >= SLIDE_MS) {
        s_slide_from = -1;
        s_slide_to = -1;
    } else {
        s_slide_timer = app_timer_register(MOTION_FRAME_MS, slide_frame, NULL);
    }
    layer_mark_dirty(s_stops_layer);
}

static int find_flag(int flag) {
    for (int i = 0; i < s_trip_count; i++) {
        if (s_trip[i].flags & flag) {
            return i;
        }
    }
    return -1;
}

static void vehicle_update(bool first_load) {
    int to = find_flag(TRIP_STOP_VEHICLE);
    int from = -1;
    if (!first_load && to >= 0 && s_vehicle_at[0]) {
        int best = MAX_TRIP_STOPS;
        for (int i = 0; i < s_trip_count; i++) {
            if (strcmp(s_trip[i].name, s_vehicle_at) == 0 && abs(i - to) < best) {
                best = abs(i - to);
                from = i;
            }
        }
    }
    if (from >= 0 && from != to) {
        slide_stop();
        s_slide_from = from;
        s_slide_to = to;
        s_slide_start = motion_now_ms();
        s_slide_timer = app_timer_register(MOTION_FRAME_MS, slide_frame, NULL);
    }
    copy_string(s_vehicle_at, sizeof(s_vehicle_at), to >= 0 ? s_trip[to].name : "");
}

typedef struct StopRow StopRow;
static bool vehicle_in_transit(const StopRow *rows, int count, const GPoint *dots, GPoint *at);


#define GAP_TOP_ROWS (STOP_ROWS - 2)

static int max_offset(void) {
    int last = s_trip_count - STOP_ROWS;
    int gap_limit = find_flag(TRIP_STOP_MINE) - GAP_TOP_ROWS - 1;
    if (gap_limit > last) {
        last = gap_limit;
    }
    return last > 0 ? last : 0;
}

static void clamp_offset(void) {
    if (s_offset > max_offset()) {
        s_offset = max_offset();
    }
    if (s_offset < 0) {
        s_offset = 0;
    }
}

static void scroll_by(int delta) {
    int before = s_offset;
    s_offset += delta;
    clamp_offset();
    if (s_offset != before) {
        intro_stop();
        bounce_scrolled(before, s_offset - before);
        scroller_restart(s_scroller);
        layer_mark_dirty(s_stops_layer);
    } else if (s_trip_loaded && s_trip_count > 0) {
        bounce_blocked(delta);
    }
}

static void scroll_up(ClickRecognizerRef recognizer, void *context) {
    scroll_by(-1);
}

static void scroll_down(ClickRecognizerRef recognizer, void *context) {
    scroll_by(1);
}

static int minutes_to_my_stop(void) {
    int i = find_flag(TRIP_STOP_MINE);
    return (i < 0 || (s_trip[i].flags & TRIP_STOP_STOPPED)) ? -1 : s_trip[i].minutes;
}

static const char *my_stop_name(void) {
    int i = find_flag(TRIP_STOP_MINE);
    return i >= 0 ? s_trip[i].name : s_stop->name;
}

static void trip_time_text(const TripStop *t, char *buffer, size_t size) {
    if (t->flags & TRIP_STOP_STOPPED) {
        snprintf(buffer, size, "here");
    } else {
        minutes_text(buffer, size, t->minutes);
    }
}

static void apply_vehicle(const char *vehicle) {
    copy_string(s_vehicle, sizeof(s_vehicle), vehicle);
#ifndef PBL_ROUND
    text_layer_set_text(s_vehicle_layer, s_vehicle);
    GRect frame = layer_get_frame(text_layer_get_layer(s_name_layer));
    frame.size.w = s_name_width - (s_vehicle[0] ? VEHICLE_WIDTH : 0);
    layer_set_frame(text_layer_get_layer(s_name_layer), frame);
#endif
}

void detail_trip_stop(int index, int count, const char *name, int minutes, int flags, const char *vehicle) {
    if (!s_window) {
        return;
    }
    if (count <= 0) {
        apply_vehicle(vehicle);
        s_trip_count = 0;
        s_trip_loaded = true;
        clamp_offset();
        layer_mark_dirty(s_stops_layer);
        return;
    }
    if (index >= 0 && index < MAX_TRIP_STOPS) {
        if (strncmp(s_trip[index].name, name, sizeof(s_trip[index].name) - 1) != 0) {
            s_names_changed = true;
        }
        copy_string(s_trip[index].name, sizeof(s_trip[index].name), name);
        s_trip[index].minutes = minutes;
        s_trip[index].flags = flags;
    }
    if (index == count - 1) {
        bool first_load = !s_trip_loaded;
        apply_vehicle(vehicle);
        s_trip_count = count < MAX_TRIP_STOPS ? count : MAX_TRIP_STOPS;
        s_trip_loaded = true;
        if (first_load) {
            intro_start();
        }
        vehicle_update(first_load);
        clamp_offset();
        int away = minutes_to_my_stop();
        if (away >= 0) {
            reminder_retime(&s_stop->badge, s_stop->destination, away);
            transit_retime_departure(s_stop, away);
        }
        if (s_names_changed) {
            s_names_changed = false;
            scroller_restart(s_scroller);
        }
        layer_mark_dirty(s_stops_layer);
    }
}

static void walk_label(char *buffer, size_t size) {
    snprintf(buffer, size, "%dm", s_stop->walk);
}

static int small_bold_width(const char *text, const char *font_key) {
    return text_width(text, fonts_get_system_font(font_key));
}

#ifndef PBL_ROUND
static GColor header_background(void) {
#ifdef PBL_BW
    return GColorBlack;
#else
    return s_stop->color;
#endif
}

#define CLUSTER_GAP 4
#define WALK_GAP 3

static int cluster_width(void) {
    int w = 0;
    if (s_stop->alerts > 0) {
        w += ALERT_ICON_W + CLUSTER_GAP;
    }
    if (STOP_SHOWS_CAPACITY(s_stop)) {
        w += CAP_W + CLUSTER_GAP;
    }
    if (s_stop->walk > 0) {
        char walk[8];
        walk_label(walk, sizeof(walk));
        w += WALK_W + WALK_GAP + small_bold_width(walk, FONT_KEY_GOTHIC_14_BOLD) + CLUSTER_GAP;
    }
    return w;
}

static void header_update_proc(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    graphics_context_set_fill_color(ctx, header_background());
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);

    Badge badge = badge_on(&s_stop->badge, header_background());
    badge_draw(ctx, &badge, s_badge_x, BADGE_Y, BADGE_HEIGHT, false);

    GColor ink = badge_readable_text(header_background());
    int x = bounds.size.w - 4;
    if (s_stop->alerts > 0) {
        x -= ALERT_ICON_W;
        alerts_icon_draw(ctx, x, HEAD_SUB_Y + (HEAD_SUB_H - ALERT_ICON_H) / 2);
        x -= CLUSTER_GAP;
    }
    if (STOP_SHOWS_CAPACITY(s_stop)) {
        x -= CAP_W;
        glyph_capacity(ctx, x, HEAD_SUB_Y + (HEAD_SUB_H - CAP_H) / 2, STOP_CAPACITY(s_stop), ink);
        x -= CLUSTER_GAP;
    }
    if (s_stop->walk > 0) {
        char walk[8];
        walk_label(walk, sizeof(walk));
        int tw = small_bold_width(walk, FONT_KEY_GOTHIC_14_BOLD);
        x -= tw;
        graphics_context_set_text_color(ctx, ink);
        graphics_draw_text(ctx, walk, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), GRect(x, HEAD_SUB_Y + (HEAD_SUB_H - 18) / 2 - 1, tw + 4, 18),
                           GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        x -= WALK_GAP + WALK_W;
        glyph_walk(ctx, x, HEAD_SUB_Y + (HEAD_SUB_H - WALK_H) / 2, ink);
    }
}

#endif

#ifndef PBL_ROUND
static void draw_vehicle_dot(GContext *ctx, GPoint center, bool is_vehicle) {
    if (is_vehicle) {
        graphics_context_set_fill_color(ctx, s_stop->badge.color);
        graphics_fill_circle(ctx, center, ROW_VEHICLE_R);
    } else {
        graphics_context_set_fill_color(ctx, GColorBlack);
        graphics_fill_circle(ctx, center, ROW_DOT_R);
    }
}

#endif

struct StopRow {
    int index;
    int hidden;
};

static bool vehicle_in_transit(const StopRow *rows, int count, const GPoint *dots, GPoint *at) {
    if (s_slide_from < 0 || s_intro_active) {
        return false;
    }
    int from = -1;
    int to = -1;
    for (int i = 0; i < count; i++) {
        if (rows[i].index == s_slide_from) {
            from = i;
        }
        if (rows[i].index == s_slide_to) {
            to = i;
        }
    }
    if (from < 0 || to < 0) {
        return false;
    }
    int t = motion_ease_in_out(motion_now_ms() - s_slide_start, SLIDE_MS);
    *at = GPoint(motion_lerp(dots[from].x, dots[to].x, t), motion_lerp(dots[from].y, dots[to].y, t));
    return true;
}

static int build_rows(StopRow *rows, int offset) {
    int count = 0;
    int mine = find_flag(TRIP_STOP_MINE);
    int gap_end = offset + GAP_TOP_ROWS;
    if (mine > gap_end + 1) {
        for (int i = offset; i < gap_end; i++) {
            rows[count].index = i;
            rows[count].hidden = 0;
            count++;
        }
        rows[count].index = -1;
        rows[count].hidden = mine - gap_end;
        count++;
        for (int i = mine; count < STOP_ROWS && i < s_trip_count; i++) {
            rows[count].index = i;
            rows[count].hidden = 0;
            count++;
        }
        return count;
    }
    for (int i = offset; count < STOP_ROWS && i < s_trip_count; i++) {
        rows[count].index = i;
        rows[count].hidden = 0;
        count++;
    }
    return count;
}

#define BOUNCE_MS (7 * MOTION_FRAME_MS)
#ifdef PBL_PLATFORM_EMERY
#define BOUNCE_IN_PX 22
#define BOUNCE_OUT_PX 6
#else
#define BOUNCE_IN_PX 16
#define BOUNCE_OUT_PX 4
#endif

static AppTimer *s_bounce_timer;
static uint32_t s_bounce_start;
static bool s_bounce_out_only;
static int s_bounce_dir;
static int s_bounce_from;
static bool s_bounce_moves_old[STOP_ROWS];
static bool s_bounce_moves_new[STOP_ROWS];

static void bounce_stop(void) {
    if (s_bounce_timer) {
        app_timer_cancel(s_bounce_timer);
        s_bounce_timer = NULL;
    }
}

static bool bounce_phase(int *distance) {
    int32_t elapsed = motion_now_ms() - s_bounce_start;
    if (s_bounce_out_only) {
        int t = motion_ease_in_out(elapsed - BOUNCE_MS / 2, BOUNCE_MS / 2);
        *distance = motion_lerp(BOUNCE_OUT_PX, 0, t);
        return false;
    }
    int t = motion_ease_in_out(elapsed, BOUNCE_MS);
    if (t < MOTION_ONE / 2) {
        *distance = motion_lerp(0, BOUNCE_IN_PX, t * 2);
        return true;
    }
    *distance = motion_lerp(BOUNCE_OUT_PX, 0, t * 2 - MOTION_ONE);
    return false;
}

static int shown_offset(void) {
    int distance;
    return s_bounce_timer && bounce_phase(&distance) ? s_bounce_from : s_offset;
}

static int bounce_dy(int i, int row_h) {
    if (!s_bounce_timer) {
        return 0;
    }
    int distance;
    bool leaning = bounce_phase(&distance);
    if (!(leaning ? s_bounce_moves_old : s_bounce_moves_new)[i]) {
        return 0;
    }
    return -s_bounce_dir * distance / 2;
}

static void bounce_frame(void *data) {
    s_bounce_timer = NULL;
    if (motion_now_ms() - s_bounce_start < BOUNCE_MS) {
        s_bounce_timer = app_timer_register(MOTION_FRAME_MS, bounce_frame, NULL);
    }
    layer_mark_dirty(s_stops_layer);
}

static void bounce_begin(int from_offset, int delta) {
    s_bounce_out_only = s_bounce_timer != NULL;
    s_bounce_dir = delta > 0 ? 1 : -1;
    s_bounce_from = from_offset;
    s_bounce_start = motion_now_ms();
    if (!s_bounce_timer) {
        s_bounce_timer = app_timer_register(MOTION_FRAME_MS, bounce_frame, NULL);
    }
}

static void bounce_scrolled(int from_offset, int delta) {
    StopRow before[STOP_ROWS];
    StopRow after[STOP_ROWS];
    int n_before = build_rows(before, from_offset);
    int n_after = build_rows(after, s_offset);
    for (int i = 0; i < STOP_ROWS; i++) {
        bool same = i < n_before && i < n_after && before[i].index == after[i].index;
        s_bounce_moves_old[i] = !same;
        s_bounce_moves_new[i] = !same;
    }
    bounce_begin(from_offset, delta);
}

static void bounce_blocked(int delta) {
    for (int i = 0; i < STOP_ROWS; i++) {
        s_bounce_moves_old[i] = true;
        s_bounce_moves_new[i] = true;
    }
    bounce_begin(s_offset, delta);
}

#ifdef PBL_ROUND

#if defined(PBL_PLATFORM_GABBRO)
#define BADGE_COMPACT false
#define NAME_FONT FONT_KEY_GOTHIC_18_BOLD
#define SMALL_FONT FONT_KEY_GOTHIC_18
#define SMALL_BOLD FONT_KEY_GOTHIC_18_BOLD
#else
#define BADGE_COMPACT true
#define NAME_FONT FONT_KEY_GOTHIC_14_BOLD
#define SMALL_FONT FONT_KEY_GOTHIC_14
#define SMALL_BOLD FONT_KEY_GOTHIC_14_BOLD
#endif

static GColor ink_color(void) {
    return gcolor_equal(badge_readable_text(s_stop->color), GColorBlack) ? GColorBlack : s_stop->color;
}

static void draw_line(GContext *ctx, const char *text, const char *font_key, int cy, GColor color) {
    GFont font = fonts_get_system_font(font_key);
    int h = graphics_text_layout_get_content_size(text, font, GRect(0, 0, 500, 60), GTextOverflowModeFill, GTextAlignmentLeft).h;
    int w = round_avail_width(cy, h / 3);
    bool fits = scroller_fits(text, font, w);
    graphics_context_set_text_color(ctx, color);
    graphics_draw_text(ctx, scroller_text(s_scroller, text, font, w), font,
                       GRect(PBL_DISPLAY_WIDTH / 2 - w / 2, cy - h / 2 - h / 5, fits ? w : PBL_DISPLAY_WIDTH, h + 4),
                       GTextOverflowModeFill, fits ? GTextAlignmentCenter : GTextAlignmentLeft, NULL);
}

static void draw_header_title(GContext *ctx, int cy, int badge_h, const char *font_key, GColor ink) {
    Badge badge = badge_on(&s_stop->badge, s_stop->color);
    bool show_name = strcmp(s_stop->name, badge.text) != 0;
    GFont font = fonts_get_system_font(font_key);
    int bw = badge_width(&badge, badge_h, BADGE_COMPACT);
    int gap = round_u(5);
    int h = graphics_text_layout_get_content_size(s_stop->name, font, GRect(0, 0, 500, 60), GTextOverflowModeFill, GTextAlignmentLeft).h;
    int avail = round_avail_width(cy, h / 3);
    int nw = 0;
    if (show_name) {
        nw = graphics_text_layout_get_content_size(s_stop->name, font, GRect(0, 0, 500, 60), GTextOverflowModeFill, GTextAlignmentLeft).w;
        if (bw + gap + nw > avail) {
            nw = avail - bw - gap;
        }
    }
    int group = bw + (show_name ? gap + nw : 0);
    int x = (PBL_DISPLAY_WIDTH - group) / 2;
    badge_draw(ctx, &badge, x, cy - badge_h / 2, badge_h, BADGE_COMPACT);
    if (show_name) {
        graphics_context_set_text_color(ctx, ink);
        graphics_draw_text(ctx, scroller_text(s_scroller, s_stop->name, font, nw), font,
                           GRect(x + bw + gap, cy - h / 2 - h / 5, PBL_DISPLAY_WIDTH, h + 4),
                           GTextOverflowModeFill, GTextAlignmentLeft, NULL);
    }
}

enum { INFO_ALERT, INFO_CAPACITY, INFO_WALK_ICON, INFO_WALK_TEXT, INFO_LABEL };

static const char *info_label(void) {
    return (s_stop->flags & STOP_CANCELLED) ? "Canceled" : s_vehicle;
}

static void draw_header_info(GContext *ctx, int cy, GColor ink) {
    bool alert = s_stop->alerts > 0;
    bool pips = STOP_SHOWS_CAPACITY(s_stop);
    bool walk = s_stop->walk > 0;
    const char *label = info_label();
    if (!alert && !pips && !walk && !label[0]) {
        return;
    }
    GFont font = fonts_get_system_font(SMALL_BOLD);
    int h = graphics_text_layout_get_content_size("#", font, GRect(0, 0, 100, 40), GTextOverflowModeFill, GTextAlignmentLeft).h;
    char walk_text[8];
    walk_label(walk_text, sizeof(walk_text));
    int walk_tw = walk ? small_bold_width(walk_text, SMALL_BOLD) : 0;
    int label_w = label[0] ? small_bold_width(label, SMALL_BOLD) : 0;
    int gap = 6;

    int kind[5];
    int width[5];
    int before[5];
    int n = 0;
    int total = 0;
#define ADD_ITEM(k, w, gap_before) \
    do { kind[n] = (k); width[n] = (w); before[n] = n ? (gap_before) : 0; total += before[n] + (w); n++; } while (0)
    if (alert) {
        ADD_ITEM(INFO_ALERT, ALERT_ICON_W, gap);
    }
    if (pips) {
        ADD_ITEM(INFO_CAPACITY, CAP_W, gap);
    }
    if (walk) {
        ADD_ITEM(INFO_WALK_ICON, WALK_W, gap);
        ADD_ITEM(INFO_WALK_TEXT, walk_tw, 3);
    }
    if (label[0]) {
        ADD_ITEM(INFO_LABEL, label_w, gap);
    }
#undef ADD_ITEM

    int radius = cy - (round_u(ROUND_HEADER_BOTTOM) - round_u(ROUND_HEADER_R));
    int center_y = cy - radius;
    int x = (PBL_DISPLAY_WIDTH - total) / 2;
    graphics_context_set_text_color(ctx, ink);
    for (int i = 0; i < n; i++) {
        x += before[i];
        int left = x;
        int dx = left + width[i] / 2 - PBL_DISPLAY_WIDTH / 2;
        x += width[i];
        int y = center_y + isqrt(radius * radius - dx * dx);
        switch (kind[i]) {
            case INFO_ALERT:
                alerts_icon_draw(ctx, left, y - ALERT_ICON_H / 2);
                break;
            case INFO_CAPACITY:
                glyph_capacity(ctx, left, y - CAP_H / 2, STOP_CAPACITY(s_stop), ink);
                break;
            case INFO_WALK_ICON:
                glyph_walk(ctx, left, y - WALK_H / 2, ink);
                break;
            default: {
                const char *text = kind[i] == INFO_WALK_TEXT ? walk_text : label;
                graphics_draw_text(ctx, text, font, GRect(left - 2, y - h / 2 - h / 5, width[i] + 4, h + 4),
                                   GTextOverflowModeFill, GTextAlignmentCenter, NULL);
            }
        }
    }
}

static void draw_header(GContext *ctx) {
    GColor ink = badge_readable_text(s_stop->color);
    round_draw_header(ctx, s_stop->color);
    draw_header_title(ctx, round_u(25), round_u(19), NAME_FONT, ink);
    draw_line(ctx, s_stop->destination, SMALL_FONT, round_u(45), ink);
    draw_header_info(ctx, round_u(64), ink);
}


static void draw_list(GContext *ctx, const StopRow *rows, int count) {
    GColor ink = ink_color();
    GFont font = fonts_get_system_font(SMALL_FONT);
    GFont bold = fonts_get_system_font(SMALL_BOLD);
    int row_h = round_u(17);
    int time_w = round_u(27);
    GPoint dots[STOP_ROWS];
    int text_x[STOP_ROWS];
    int right[STOP_ROWS];

    if (!s_trip_loaded || s_trip_count == 0) {
        draw_line(ctx, s_trip_loaded ? "No stop data" : "Loading...", SMALL_FONT, round_u(120), GColorDarkGray);
        return;
    }

    for (int i = 0; i < count; i++) {
        RoundRow place = round_list_row(i, row_h);
        int y = place.dot.y;
        dots[i] = GPoint(place.dot.x, y + intro_dy(i, y - row_h / 2, PBL_DISPLAY_WIDTH) + bounce_dy(i, row_h));
        text_x[i] = place.text_x;
        right[i] = place.right;
    }

    graphics_context_set_stroke_color(ctx, GColorBlack);
    graphics_context_set_stroke_width(ctx, 2);
    for (int i = 0; i + 1 < count; i++) {
        if (rows[i].index < 0 || rows[i + 1].index < 0) {
            draw_dotted_line(ctx, dots[i], dots[i + 1]);
        } else {
            graphics_draw_line(ctx, dots[i], dots[i + 1]);
        }
    }
    graphics_context_set_stroke_width(ctx, 1);

    GPoint vehicle_at;
    bool travelling = vehicle_in_transit(rows, count, dots, &vehicle_at);
    for (int i = 0; i < count; i++) {
        int y = dots[i].y;
        if (rows[i].index < 0) {
            char skipped[16];
            snprintf(skipped, sizeof(skipped), "in %d stops", rows[i].hidden);
            graphics_context_set_text_color(ctx, GColorDarkGray);
            graphics_draw_text(ctx, skipped, bold, GRect(text_x[i], y - row_h / 2 - 1, right[i] - text_x[i], row_h + 2),
                               GTextOverflowModeFill, GTextAlignmentLeft, NULL);
            continue;
        }

        const TripStop *t = &s_trip[rows[i].index];
        bool mine = (t->flags & TRIP_STOP_MINE) != 0;
        if ((t->flags & TRIP_STOP_VEHICLE) && !travelling) {
            graphics_context_set_fill_color(ctx, s_stop->badge.color);
            graphics_fill_circle(ctx, dots[i], round_u(6));
        } else {
            graphics_context_set_fill_color(ctx, mine ? s_stop->color : GColorBlack);
            graphics_fill_circle(ctx, dots[i], mine ? round_u(4) : round_u(3));
        }

        GFont f = mine ? bold : font;
        int name_w = right[i] - text_x[i] - time_w;
        int h = graphics_text_layout_get_content_size(t->name, f, GRect(0, 0, 500, 60), GTextOverflowModeFill, GTextAlignmentLeft).h;
        int top = y - h / 2 - h / 5;
        graphics_context_set_text_color(ctx, mine ? ink : GColorBlack);
        graphics_draw_text(ctx, scroller_text(s_scroller, t->name, f, name_w), f,
                           GRect(text_x[i], top, PBL_DISPLAY_WIDTH, h + 4),
                           GTextOverflowModeFill, GTextAlignmentLeft, NULL);

        graphics_context_set_fill_color(ctx, GColorWhite);
        graphics_fill_rect(ctx, GRect(text_x[i] + name_w, y - row_h / 2, PBL_DISPLAY_WIDTH, row_h), 0, GCornerNone);
        char buffer[12];
        trip_time_text(t, buffer, sizeof(buffer));
        graphics_context_set_text_color(ctx, mine ? ink : GColorBlack);
        graphics_draw_text(ctx, buffer, f, GRect(right[i] - time_w, top, time_w, h + 4),
                           GTextOverflowModeFill, GTextAlignmentRight, NULL);
    }
    if (travelling) {
        graphics_context_set_fill_color(ctx, s_stop->badge.color);
        graphics_fill_circle(ctx, vehicle_at, round_u(6));
    }
}

static void stops_update_proc(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);

    StopRow rows[STOP_ROWS];
    int count = 0;
    if (s_trip_loaded && s_trip_count > 0) {
        count = build_rows(rows, shown_offset());
    }
    draw_list(ctx, rows, count);

    draw_header(ctx);
}

#else
static void stops_update_proc(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    GFont font = fonts_get_system_font(ROW_FONT);
    GFont bold = fonts_get_system_font(ROW_BOLD);
    graphics_context_set_text_color(ctx, GColorBlack);

    if (!s_trip_loaded || s_trip_count == 0) {
        graphics_draw_text(ctx, s_trip_loaded ? "No stop data" : "Loading stops...", font,
                           GRect(0, ROW_HEIGHT, bounds.size.w, ROW_HEIGHT + 2), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
        return;
    }

    StopRow rows[STOP_ROWS];
    int count = build_rows(rows, shown_offset());
    int time_w = ROW_TIME_W;
    GPoint dots[STOP_ROWS];
    int text_x[STOP_ROWS];
    int right[STOP_ROWS];

    for (int i = 0; i < count; i++) {
        int y_center = i * ROW_HEIGHT + ROW_HEIGHT / 2;
        int inset = 4;
        right[i] = bounds.size.w - inset;
        dots[i] = GPoint(inset + ROW_VEHICLE_R, y_center + intro_dy(i, y_center - ROW_HEIGHT / 2, bounds.size.h) + bounce_dy(i, ROW_HEIGHT));
        text_x[i] = dots[i].x + ROW_VEHICLE_R + 5;
    }

    graphics_context_set_stroke_color(ctx, GColorBlack);
    graphics_context_set_stroke_width(ctx, 2);
    for (int i = 0; i + 1 < count; i++) {
        if (rows[i].index < 0 || rows[i + 1].index < 0) {
            draw_dotted_line(ctx, dots[i], dots[i + 1]);
        } else {
            graphics_draw_line(ctx, dots[i], dots[i + 1]);
        }
    }
    if (rows[0].index > 0) {
        graphics_draw_line(ctx, GPoint(dots[0].x, 0), dots[0]);
    }
    if (rows[count - 1].index < s_trip_count - 1) {
        graphics_draw_line(ctx, dots[count - 1], GPoint(dots[count - 1].x, bounds.size.h));
    }
    graphics_context_set_stroke_width(ctx, 1);

    GPoint vehicle_at;
    bool travelling = vehicle_in_transit(rows, count, dots, &vehicle_at);
    for (int i = 0; i < count; i++) {
        int y = dots[i].y - ROW_HEIGHT / 2;

        if (rows[i].index < 0) {
            char skipped[16];
            int hidden = rows[i].hidden;
            snprintf(skipped, sizeof(skipped), "in %d stops", hidden);
            graphics_context_set_text_color(ctx, GColorDarkGray);
            graphics_draw_text(ctx, skipped, fonts_get_system_font(ROW_SUBFONT),
                               GRect(text_x[i], y + 2, right[i] - text_x[i], ROW_HEIGHT - 2),
                               GTextOverflowModeFill, GTextAlignmentLeft, NULL);
            graphics_context_set_text_color(ctx, GColorBlack);
            continue;
        }

        TripStop *t = &s_trip[rows[i].index];
        draw_vehicle_dot(ctx, dots[i], (t->flags & TRIP_STOP_VEHICLE) && !travelling);

        bool mine = (t->flags & TRIP_STOP_MINE) != 0;
        GFont name_font = mine ? bold : font;
        int name_w = right[i] - text_x[i] - time_w;
        graphics_draw_text(ctx, scroller_text(s_scroller, t->name, name_font, name_w), name_font,
                           GRect(text_x[i], y, 300, ROW_HEIGHT), GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        graphics_context_set_fill_color(ctx, GColorWhite);
        graphics_fill_rect(ctx, GRect(text_x[i] + name_w, y, bounds.size.w - text_x[i] - name_w, ROW_HEIGHT), 0, GCornerNone);

        char buffer[12];
        trip_time_text(t, buffer, sizeof(buffer));
        graphics_draw_text(ctx, buffer, mine ? bold : font,
                           GRect(right[i] - time_w, y, time_w, ROW_HEIGHT),
                           GTextOverflowModeFill, GTextAlignmentRight, NULL);
    }
    if (travelling) {
        draw_vehicle_dot(ctx, vehicle_at, true);
    }
}

#endif

#ifndef PBL_ROUND
static TextLayer *make_text_layer(Layer *root, GRect frame, const char *font_key, GTextAlignment alignment, const char *text, GColor text_color) {
    TextLayer *layer = text_layer_create(frame);
    text_layer_set_background_color(layer, GColorClear);
    text_layer_set_text_color(layer, text_color);
    text_layer_set_font(layer, fonts_get_system_font(font_key));
    text_layer_set_text_alignment(layer, alignment);
    text_layer_set_overflow_mode(layer, GTextOverflowModeTrailingEllipsis);
    text_layer_set_text(layer, text);
    layer_add_child(root, text_layer_get_layer(layer));
    return layer;
}

#endif

static void scroller_redraw(void *context) {
    layer_mark_dirty(s_stops_layer);
}


#define ACTION_ALERTS 1
#define ACTION_REFRESH 2
#define ACTION_REMINDER_CANCEL 3
#define ACTION_FAVORITE 4
#define ACTION_REMIND_AT 100
#define ACTION_LEAVE_AT 200

static const int REMIND_CHOICES[] = { 2, 5, 10 };
static const int LEAVE_CHOICES[] = { 0, 2, 5, 10 };

static GColor confirm_color(void) {
    return PBL_IF_COLOR_ELSE(s_stop->color, GColorWhite);
}

static void set_reminder(int lead, int walk) {
    int away = minutes_to_my_stop();
    int before = lead + walk;
    if (away <= before || !reminder_schedule(&s_stop->badge, s_stop->color, s_stop->destination, my_stop_name(), (away - before) * 60, lead, walk)) {
        vibes_long_pulse();
        return;
    }
    vibes_short_pulse();
    char subtitle[32];
    if (!walk) {
        snprintf(subtitle, sizeof(subtitle), "%d min before", lead);
    } else if (lead) {
        snprintf(subtitle, sizeof(subtitle), "%d min before leaving", lead);
    } else {
        snprintf(subtitle, sizeof(subtitle), "When it's time to leave");
    }
    confirm_show(CONFIRM_CLOCK_SET, confirm_color(), "Reminder set", subtitle);
}

static ActionMenuLevel *leave_choices(void) {
    static char s_labels[ARRAY_LENGTH(LEAVE_CHOICES)][24];
    int away = minutes_to_my_stop();
    int walk = s_stop->walk;
    if (walk <= 0 || away <= walk) {
        return NULL;
    }
    ActionMenuLevel *choices = action_menu_level_create(ARRAY_LENGTH(LEAVE_CHOICES));
    for (uint32_t i = 0; i < ARRAY_LENGTH(LEAVE_CHOICES); i++) {
        int lead = LEAVE_CHOICES[i];
        if (away <= lead + walk) {
            continue;
        }
        if (lead) {
            snprintf(s_labels[i], sizeof(s_labels[i]), "%d min before", lead);
        } else {
            snprintf(s_labels[i], sizeof(s_labels[i]), "When it's time");
        }
        actions_add(choices, s_labels[i], ACTION_LEAVE_AT + lead);
    }
    return choices;
}

static ActionMenuLevel *depart_choices(void) {
    static char s_labels[ARRAY_LENGTH(REMIND_CHOICES)][24];
    int away = minutes_to_my_stop();
    ActionMenuLevel *choices = action_menu_level_create(ARRAY_LENGTH(REMIND_CHOICES));
    bool any = false;
    for (uint32_t i = 0; i < ARRAY_LENGTH(REMIND_CHOICES); i++) {
        if (away > REMIND_CHOICES[i]) {
            snprintf(s_labels[i], sizeof(s_labels[i]), "%d min before", REMIND_CHOICES[i]);
            actions_add(choices, s_labels[i], ACTION_REMIND_AT + REMIND_CHOICES[i]);
            any = true;
        }
    }
    if (!any) {
        action_menu_hierarchy_destroy(choices, NULL, NULL);
        return NULL;
    }
    return choices;
}

static void add_reminder_menu(ActionMenuLevel *root) {
    ActionMenuLevel *depart = depart_choices();
    ActionMenuLevel *leave = leave_choices();
    if (depart && leave) {
        ActionMenuLevel *kinds = action_menu_level_create(2);
        action_menu_level_add_child(kinds, depart, "To depart");
        action_menu_level_add_child(kinds, leave, "To leave");
        action_menu_level_add_child(root, kinds, "Remind me...");
    } else if (depart) {
        action_menu_level_add_child(root, depart, "Remind me...");
    } else if (leave) {
        action_menu_level_add_child(root, leave, "Remind me to leave");
    }
}

static void perform_action(int action) {
    if (!s_window) {
        return;
    }
    if (action == ACTION_ALERTS) {
        alerts_show(s_index);
    } else if (action == ACTION_REFRESH) {
        s_trip_loaded = false;
        layer_mark_dirty(s_stops_layer);
        phone_poll_start(&s_poll);
    } else if (action == ACTION_FAVORITE) {
        if (!phone_send(MESSAGE_KEY_Toggle_Favorite, s_index)) {
            vibes_long_pulse();
        }
    } else if (action == ACTION_REMINDER_CANCEL) {
        reminder_cancel();
        confirm_show(CONFIRM_CLOCK_CANCELED, confirm_color(), "Reminder canceled", NULL);
    } else if (action >= ACTION_LEAVE_AT) {
        if (s_stop->walk > 0) {
            set_reminder(action - ACTION_LEAVE_AT, s_stop->walk);
        } else {
            vibes_long_pulse();
        }
    } else if (action >= ACTION_REMIND_AT) {
        set_reminder(action - ACTION_REMIND_AT, 0);
    }
}

static void select_handler(ClickRecognizerRef recognizer, void *context) {
    static char s_alerts_label[20];
    static char s_cancel_label[40];
    ActionMenuLevel *root = action_menu_level_create(5);

    if (s_stop->alerts > 0) {
        snprintf(s_alerts_label, sizeof(s_alerts_label), "Alerts (%d)", s_stop->alerts);
        actions_add(root, s_alerts_label, ACTION_ALERTS);
    }
    actions_add(root, "Refresh now", ACTION_REFRESH);

    bool leave = false;
    int armed = reminder_lead_for(&s_stop->badge, s_stop->destination, &leave);
    if (armed >= 0) {
        if (!leave) {
            snprintf(s_cancel_label, sizeof(s_cancel_label), "Cancel reminder (%d)", armed);
        } else if (armed) {
            snprintf(s_cancel_label, sizeof(s_cancel_label), "Cancel leave reminder (%d)", armed);
        } else {
            snprintf(s_cancel_label, sizeof(s_cancel_label), "Cancel leave reminder");
        }
        actions_add(root, s_cancel_label, ACTION_REMINDER_CANCEL);
    } else {
        add_reminder_menu(root);
    }

    actions_add(root, (s_stop->flags & STOP_FAVORITE) ? "Remove from favorites" : "Add to favorites", ACTION_FAVORITE);
    actions_open(root, PBL_IF_COLOR_ELSE(s_stop->color, GColorBlack), perform_action);
}

static void click_config(void *context) {
    window_single_click_subscribe(BUTTON_ID_SELECT, select_handler);
    window_single_repeating_click_subscribe(BUTTON_ID_UP, SCROLL_REPEAT_MS, scroll_up);
    window_single_repeating_click_subscribe(BUTTON_ID_DOWN, SCROLL_REPEAT_MS, scroll_down);
}

static void window_load(Window *window) {
    window_set_click_config_provider(window, click_config);
    s_scroller = scroller_create(scroller_redraw, NULL);
    s_names_changed = false;
    Layer *root = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(root);
    s_vehicle[0] = '\0';

#ifdef PBL_ROUND
    s_stops_layer = layer_create(bounds);
    layer_set_update_proc(s_stops_layer, stops_update_proc);
    layer_add_child(root, s_stops_layer);
#else
    bool show_name = strcmp(s_stop->name, s_stop->badge.text) != 0;
    int badge_w = badge_width(&s_stop->badge, BADGE_HEIGHT, false);

    s_header_layer = layer_create(GRect(0, 0, bounds.size.w, HEADER_HEIGHT));
    layer_set_update_proc(s_header_layer, header_update_proc);
    layer_add_child(root, s_header_layer);

    GColor header_text = badge_readable_text(header_background());

    int inset = 4;
    s_badge_x = inset;
    int name_x = inset + badge_w + 6;
    s_name_width = bounds.size.w - inset - name_x;
    s_name_layer = make_text_layer(root, GRect(name_x, 0, s_name_width, HEAD_NAME_H), HEAD_NAME_FONT, GTextAlignmentLeft, s_stop->name, header_text);
    s_vehicle_layer = make_text_layer(root, GRect(bounds.size.w - inset - VEHICLE_WIDTH, HEAD_VEHICLE_Y, VEHICLE_WIDTH, HEAD_SUB_H), HEAD_VEHICLE_FONT, GTextAlignmentRight, s_vehicle, header_text);
    if (s_stop->flags & STOP_CANCELLED) {
        snprintf(s_destination_text, sizeof(s_destination_text), "Canceled - %s", s_stop->destination);
    } else {
        snprintf(s_destination_text, sizeof(s_destination_text), "%s", s_stop->destination);
    }
    s_destination_layer = make_text_layer(root, GRect(inset, HEAD_SUB_Y, bounds.size.w - 2 * inset - cluster_width(), HEAD_SUB_H), HEAD_SUB_FONT, GTextAlignmentLeft, s_destination_text, header_text);
    layer_set_hidden(text_layer_get_layer(s_name_layer), !show_name);

    int stops_top = HEADER_HEIGHT + 4;
    s_stops_layer = layer_create(GRect(0, stops_top, bounds.size.w, bounds.size.h - stops_top));
    layer_set_update_proc(s_stops_layer, stops_update_proc);
    layer_add_child(root, s_stops_layer);
#endif

    s_notch = notch_create(bounds, GColorBlack);
    layer_add_child(root, s_notch);
}

static void window_unload(Window *window) {
    intro_stop();
    slide_stop();
    bounce_stop();
    phone_poll_stop(&s_poll);
    scroller_destroy(s_scroller);
    s_scroller = NULL;
    notch_destroy(s_notch);
    layer_destroy(s_stops_layer);
#ifndef PBL_ROUND
    text_layer_destroy(s_destination_layer);
    text_layer_destroy(s_vehicle_layer);
    text_layer_destroy(s_name_layer);
    layer_destroy(s_header_layer);
#endif
    window_destroy(s_window);
    s_window = NULL;
}

void detail_show(const TransitStop *stop, int index) {
    if (s_window) {
        return;
    }
    s_stop = stop;
    s_index = index;
    transit_pick_departure(stop, index);
    s_trip_count = 0;
    s_trip_loaded = false;
    s_offset = 0;
    s_vehicle_at[0] = '\0';
    s_window = window_create();
    window_set_window_handlers(s_window, (WindowHandlers) {
        .load = window_load,
        .unload = window_unload,
    });
    window_stack_push(s_window, true);
    s_poll = (PhonePoll) { .key = MESSAGE_KEY_RequestTrip, .value = index, .every_ms = REFRESH_MS };
    phone_poll_start(&s_poll);
}
