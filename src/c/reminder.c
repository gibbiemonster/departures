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

#include "reminder.h"
#include "transit.h"
#include "motion.h"
#include "pdc.h"
#include "ui.h"

#define PERSIST_KEY 1
#define COOKIE 1
#define RETIME_SLACK_S 30
#define BUZZ_REPEATS 3
#define BUZZ_INTERVAL_MS 4000
#define DEST_LEN 28
#define STOP_LEN 20

#if defined(PBL_PLATFORM_GABBRO)
#define BADGE_H 48
#else
#define BADGE_H 36
#endif

typedef struct {
    Badge badge;
    GColor color;
    char destination[DEST_LEN];
    char stop[STOP_LEN];
    uint8_t lead;
    uint8_t walk;
    WakeupId id;
    time_t at;
} Reminder;

static Window *s_window;
static Layer *s_layer;
static AppTimer *s_buzz_timer;
static int s_buzzes_left;
static Reminder s_shown;

#define BURST_MS 320
#define BADGE_START_MS 160
#define BADGE_MS 440
#define LINE_START_MS 260
#define LINE_STAGGER_MS 80
#define LINE_MS 360
#define LINE_RISE 14
#define ENTRANCE_MS (LINE_START_MS + 2 * LINE_STAGGER_MS + LINE_MS)
#define RING_FALLBACK_MS 900

static uint32_t s_shown_at;
static uint32_t s_ring_at;
static AppTimer *s_frame_timer;
static GDrawCommandSequence *s_clock;

static uint32_t ring_ms(void) {
    return s_clock ? gdraw_command_sequence_get_total_duration(s_clock) : RING_FALLBACK_MS;
}

static bool animating(void) {
    uint32_t now = motion_now_ms();
    return now - s_shown_at < ENTRANCE_MS || (int32_t)(now - s_ring_at) < (int32_t)ring_ms();
}

static void frame(void *data) {
    s_frame_timer = NULL;
    if (!s_window) {
        return;
    }
    layer_mark_dirty(s_layer);
    if (animating()) {
        s_frame_timer = app_timer_register(MOTION_FRAME_MS, frame, NULL);
    }
}

static void animate(void) {
    if (!s_frame_timer) {
        s_frame_timer = app_timer_register(MOTION_FRAME_MS, frame, NULL);
    }
}

static void ring(void) {
    s_ring_at = motion_now_ms();
    animate();
}

static int rise(int32_t elapsed, int32_t start, int32_t duration, int distance) {
    if (elapsed < start) {
        return -1;
    }
    return distance * (MOTION_ONE - motion_ease_out(elapsed - start, duration)) / MOTION_ONE;
}

static bool s_open_pending;
static Badge s_open_badge;
static char s_open_destination[DEST_LEN];

static bool load(Reminder *r) {
    return persist_read_data(PERSIST_KEY, r, sizeof(*r)) == (int)sizeof(*r);
}

static bool matches(const Reminder *r, const Badge *badge, const char *destination) {
    return strncmp(r->badge.text, badge->text, sizeof(r->badge.text)) == 0 &&
           strncmp(r->destination, destination, DEST_LEN - 1) == 0;
}

static bool load_active(Reminder *r) {
    time_t when;
    return load(r) && wakeup_query(r->id, &when);
}

void reminder_cancel(void) {
    Reminder r;
    if (load(&r)) {
        wakeup_cancel(r.id);
    }
    persist_delete(PERSIST_KEY);
}


static void buzz(void *data) {
    s_buzz_timer = NULL;
    if (!s_window || s_buzzes_left <= 0) {
        return;
    }
    s_buzzes_left--;
    vibes_double_pulse();
    ring();
    light_enable_interaction();
    s_buzz_timer = app_timer_register(BUZZ_INTERVAL_MS, buzz, NULL);
}

#if defined(PBL_PLATFORM_GABBRO)
#define ROW_BADGE_H 24
#else
#define ROW_BADGE_H 20
#endif
#define ROW_BADGE_GAP 5
#define HEADLINE_ADVANCE 34
#define STOP_ADVANCE 28
#define ROW_H 24
#define CLOCK_TEXT_H (HEADLINE_ADVANCE + STOP_ADVANCE + ROW_H)
#define CLOCK_TOP(bounds) PBL_IF_ROUND_ELSE((bounds).size.h / 16, 4)
#define CLOCK_BOTTOM(bounds) PBL_IF_ROUND_ELSE((bounds).size.h / 10, 2)

static int clock_size(GRect bounds) {
    int wide = bounds.size.w * 80 / 144;
    int tall = bounds.size.h - CLOCK_TOP(bounds) - CLOCK_BOTTOM(bounds) - CLOCK_TEXT_H;
    return wide < tall ? wide : tall;
}

static void headline_text(char *buffer, size_t size) {
    if (!s_shown.walk) {
        snprintf(buffer, size, "in about %d min", s_shown.lead);
    } else if (s_shown.lead) {
        snprintf(buffer, size, "Leave in %d min", s_shown.lead);
    } else {
        snprintf(buffer, size, "Leave now");
    }
}

static void draw_with_clock(GContext *ctx, GRect bounds, int32_t elapsed, const Badge *badge, GColor foreground) {
    int pad = PBL_IF_ROUND_ELSE(24, 6);
    int w = bounds.size.w - 2 * pad;
    int size = clock_size(bounds);
    int top = CLOCK_TOP(bounds);

    if (elapsed >= BADGE_START_MS) {
        int clock_y = motion_lerp(top - 28, top, motion_ease_out_back(elapsed - BADGE_START_MS, BADGE_MS));
        GPoint at = GPoint((bounds.size.w - size) / 2, clock_y);
        int32_t ring_t = motion_now_ms() - s_ring_at;
        if (ring_t >= 0 && ring_t < (int32_t)ring_ms()) {
            pdc_draw(ctx, s_clock, ring_t, at);
        } else {
            pdc_draw_rest(ctx, s_clock, at);
        }
    }

    int y = top + size;
    char headline[24];
    headline_text(headline, sizeof(headline));
    graphics_context_set_text_color(ctx, foreground);

    int dy = rise(elapsed, LINE_START_MS, LINE_MS, LINE_RISE);
    if (dy >= 0) {
        graphics_draw_text(ctx, headline, fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD), GRect(pad, y + dy, w, 34),
                           GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    }
    y += HEADLINE_ADVANCE;

    dy = rise(elapsed, LINE_START_MS + LINE_STAGGER_MS, LINE_MS, LINE_RISE);
    if (dy >= 0) {
        graphics_draw_text(ctx, s_shown.stop, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD), GRect(pad, y + dy, w, 30),
                           GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    }
    y += STOP_ADVANCE;

    dy = rise(elapsed, LINE_START_MS + 2 * LINE_STAGGER_MS, LINE_MS, LINE_RISE);
    if (dy >= 0) {
        GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_18);
        int badge_w = badge_width(badge, ROW_BADGE_H, true);
        int text_max = w - badge_w - ROW_BADGE_GAP;
        int text_w = graphics_text_layout_get_content_size(s_shown.destination, font, GRect(0, 0, text_max, 22),
                                                           GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft).w;
        int left = pad + (w - badge_w - ROW_BADGE_GAP - text_w) / 2;
        badge_draw(ctx, badge, left, y + dy + (ROW_H - ROW_BADGE_H) / 2, ROW_BADGE_H, true);
        graphics_context_set_text_color(ctx, foreground);
        graphics_draw_text(ctx, s_shown.destination, font, GRect(left + badge_w + ROW_BADGE_GAP, y + dy - 1, text_max, 22),
                           GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    }
}

static void draw(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    GColor background = PBL_IF_COLOR_ELSE(s_shown.color, GColorBlack);
    GColor foreground = PBL_IF_COLOR_ELSE(badge_readable_text(s_shown.color), GColorWhite);
    int32_t elapsed = motion_now_ms() - s_shown_at;
#ifdef PBL_COLOR
    graphics_context_set_antialiased(ctx, true);
#endif
    motion_draw_burst(ctx, bounds, background, elapsed, BURST_MS);

    Badge badge = badge_on(&s_shown.badge, background);

    if (s_clock) {
        draw_with_clock(ctx, bounds, elapsed, &badge, foreground);
        return;
    }

    int pad = PBL_IF_ROUND_ELSE(24, 8);
    int w = bounds.size.w - 2 * pad;
    int y = PBL_IF_ROUND_ELSE(bounds.size.h / 8, 10);

    int badge_w = badge_width(&badge, BADGE_H, false);
    if (elapsed >= BADGE_START_MS) {
        int badge_y = motion_lerp(y - 28, y, motion_ease_out_back(elapsed - BADGE_START_MS, BADGE_MS));
        badge_draw(ctx, &badge, (bounds.size.w - badge_w) / 2, badge_y, BADGE_H, false);
    }
    y += BADGE_H + 8;

    char headline[24];
    headline_text(headline, sizeof(headline));
    struct {
        const char *text;
        const char *font;
        int h;
    } lines[] = {
        { headline, FONT_KEY_GOTHIC_28_BOLD, 34 },
        { s_shown.stop, FONT_KEY_GOTHIC_24_BOLD, 30 },
        { s_shown.destination, FONT_KEY_GOTHIC_18, 22 },
    };
    int advance[] = { 36, 30, 22 };
    graphics_context_set_text_color(ctx, foreground);
    for (int i = 0; i < 3; i++) {
        int dy = rise(elapsed, LINE_START_MS + i * LINE_STAGGER_MS, LINE_MS, LINE_RISE);
        if (dy < 0) {
            y += advance[i];
            continue;
        }
        graphics_draw_text(ctx, lines[i].text, fonts_get_system_font(lines[i].font), GRect(pad, y + dy, w, lines[i].h),
                           GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
        y += advance[i];
    }
}

static void dismiss(ClickRecognizerRef recognizer, void *context) {
    window_stack_pop(true);
}

static int s_open_tries;

static void open_departure(ClickRecognizerRef recognizer, void *context) {
    Reminder r = s_shown;
    window_stack_pop(false);
    if (!transit_open_departure(r.badge.text, r.destination)) {
        s_open_pending = true;
        s_open_tries = 0;
        s_open_badge = r.badge;
        copy_string(s_open_destination, DEST_LEN, r.destination);
    }
}

#define OPEN_TRIES 2

void reminder_stops_loaded(void) {
    if (s_open_pending) {
        if (transit_open_departure(s_open_badge.text, s_open_destination) || ++s_open_tries >= OPEN_TRIES) {
            s_open_pending = false;
        }
    }
}

static void click_config(void *context) {
    window_single_click_subscribe(BUTTON_ID_SELECT, open_departure);
    window_single_click_subscribe(BUTTON_ID_UP, dismiss);
    window_single_click_subscribe(BUTTON_ID_DOWN, dismiss);
}

static void window_load(Window *window) {
    Layer *root = window_get_root_layer(window);
    s_layer = layer_create(layer_get_bounds(root));
    layer_set_update_proc(s_layer, draw);
    layer_add_child(root, s_layer);
    window_set_click_config_provider(window, click_config);
    s_buzzes_left = BUZZ_REPEATS;
    vibes_long_pulse();
    light_enable_interaction();
    s_buzz_timer = app_timer_register(BUZZ_INTERVAL_MS, buzz, NULL);
    s_clock = pdc_load(RESOURCE_ID_CLOCK_ALARM, clock_size(layer_get_bounds(s_layer)), 1);
    s_shown_at = motion_now_ms();
    s_ring_at = s_shown_at + BURST_MS;
    animate();
}

static void window_unload(Window *window) {
    if (s_frame_timer) {
        app_timer_cancel(s_frame_timer);
        s_frame_timer = NULL;
    }
    if (s_clock) {
        gdraw_command_sequence_destroy(s_clock);
        s_clock = NULL;
    }
    if (s_buzz_timer) {
        app_timer_cancel(s_buzz_timer);
        s_buzz_timer = NULL;
    }
    layer_destroy(s_layer);
    window_destroy(s_window);
    s_window = NULL;
}

static void show(const Reminder *r) {
    s_shown = *r;
    if (s_window) {
        ring();
        layer_mark_dirty(s_layer);
        return;
    }
    s_window = window_create();
    window_set_background_color(s_window, GColorBlack);
    window_set_window_handlers(s_window, (WindowHandlers) { .load = window_load, .unload = window_unload });
    window_stack_push(s_window, false);
}


static void wakeup_handler(WakeupId id, int32_t cookie) {
    Reminder r;
    if (load(&r) && r.id == id) {
        persist_delete(PERSIST_KEY);
        show(&r);
    }
}

void reminder_init(void) {
    wakeup_service_subscribe(wakeup_handler);
    if (launch_reason() == APP_LAUNCH_WAKEUP) {
        WakeupId id;
        int32_t cookie;
        if (wakeup_get_launch_event(&id, &cookie)) {
            wakeup_handler(id, cookie);
        }
    }
}

bool reminder_schedule(const Badge *badge, GColor color, const char *destination, const char *stop_name, int seconds, int lead, int walk) {
    if (seconds <= 0) {
        return false;
    }
    reminder_cancel();

    Reminder r;
    memset(&r, 0, sizeof(r));
    r.badge = *badge;
    r.color = color;
    copy_string(r.destination, DEST_LEN, destination);
    copy_string(r.stop, STOP_LEN, stop_name);
    r.lead = lead;
    r.walk = walk;
    r.at = time(NULL) + seconds;
    r.id = wakeup_schedule(r.at, COOKIE, true);
    if (r.id < 0) {
        return false;
    }
    persist_write_data(PERSIST_KEY, &r, sizeof(r));
    return true;
}

int reminder_lead_for(const Badge *badge, const char *destination, bool *leave) {
    Reminder r;
    if (!load_active(&r) || !matches(&r, badge, destination)) {
        return -1;
    }
    *leave = r.walk > 0;
    return r.lead;
}

void reminder_retime(const Badge *badge, const char *destination, int minutes_away) {
    Reminder r;
    if (!load_active(&r) || !matches(&r, badge, destination)) {
        return;
    }
    time_t now = time(NULL);
    int before = r.lead + r.walk;
    time_t at = now + (minutes_away - before) * 60;
    if (minutes_away <= before) {
        wakeup_cancel(r.id);
        persist_delete(PERSIST_KEY);
        show(&r);
        return;
    }
    if (at - r.at < RETIME_SLACK_S && r.at - at < RETIME_SLACK_S) {
        return;
    }
    wakeup_cancel(r.id);
    r.at = at;
    r.id = wakeup_schedule(at, COOKIE, true);
    if (r.id < 0) {
        persist_delete(PERSIST_KEY);
        vibes_long_pulse();
        return;
    }
    persist_write_data(PERSIST_KEY, &r, sizeof(r));
}
