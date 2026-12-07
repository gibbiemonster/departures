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

#include "connection.h"
#include "rows.h"
#include "detail.h"
#include "notch.h"
#include "scroller.h"
#include "phone.h"
#include "ui.h"


#define REFRESH_MS 30000
#define SCROLL_REPEAT_MS 120
#define STATUS_LEN 32

#ifdef PBL_ROUND
#define VISIBLE_LINES 5
#if defined(PBL_PLATFORM_GABBRO)
#define LIST_FONT FONT_KEY_GOTHIC_18
#define LIST_BOLD FONT_KEY_GOTHIC_18_BOLD
#define HEAD_FONT FONT_KEY_GOTHIC_18
#define HEAD_BOLD FONT_KEY_GOTHIC_18_BOLD
#define NAMES_ARROW 7
#else
#define LIST_FONT FONT_KEY_GOTHIC_14
#define LIST_BOLD FONT_KEY_GOTHIC_14_BOLD
#define HEAD_FONT FONT_KEY_GOTHIC_14
#define HEAD_BOLD FONT_KEY_GOTHIC_14_BOLD
#define NAMES_ARROW 5
#endif
#define NOTE_FONT LIST_FONT
#else
#if PBL_DISPLAY_WIDTH >= 200
#define HEADER_HEIGHT 66
#define HEAD_LEG1_H 26
#define HEAD_LEG2_H 32
#define HEAD_Y 3
#define HEAD_WAIT_FONT FONT_KEY_GOTHIC_24_BOLD
#define HEAD_WAIT_Y 2
#define HEAD_FONT FONT_KEY_GOTHIC_24
#define HEAD_SUB_Y 34
#define HEAD_SUB_H 28
#define NAMES_ARROW 9
#define LINE_H 32
#define LIST_FONT FONT_KEY_GOTHIC_24
#define LIST_BOLD FONT_KEY_GOTHIC_24_BOLD
#define NOTE_FONT FONT_KEY_GOTHIC_18
#define CHIP_H 22
#define TIME_W 48
#define DOT_R 4
#define RAIL_INSET 13
#else
#define HEADER_HEIGHT 50
#define HEAD_LEG1_H 20
#define HEAD_LEG2_H 26
#define HEAD_Y 2
#define HEAD_WAIT_FONT FONT_KEY_GOTHIC_18_BOLD
#define HEAD_WAIT_Y 3
#define HEAD_FONT FONT_KEY_GOTHIC_18
#define HEAD_SUB_Y 28
#define HEAD_SUB_H 22
#define NAMES_ARROW 7
#define LINE_H 22
#define LIST_FONT FONT_KEY_GOTHIC_18
#define LIST_BOLD FONT_KEY_GOTHIC_18_BOLD
#define NOTE_FONT FONT_KEY_GOTHIC_14
#define CHIP_H 16
#define TIME_W 34
#define DOT_R 3
#define RAIL_INSET 11
#endif
#endif

typedef struct {
    Badge badge;
    GColor background;
    uint8_t minutes;
} LegRoute;

typedef struct {
    Badge badge;
    uint8_t fields[CONN_LEG_COUNT];
    char headsign[NAME_LEN + 1];
    char to[NAME_LEN + 1];
} Leg;

typedef struct {
    bool loaded;
    uint8_t times[CONN_TIMES_COUNT];
    LegRoute chips[MAX_LEG_ROUTES];
    int chip_count;
    Leg legs[MAX_LEGS];
    int leg_count;
    char board[NAME_LEN + 1];
    char status[STATUS_LEN];
} Detail;

typedef enum { LINE_STOP, LINE_CHIPS, LINE_NOTE, LINE_LEG2, LINE_MESSAGE } LineKind;
typedef enum { RAIL_NONE, RAIL_SOLID, RAIL_DOTTED } Rail;

typedef struct {
    uint8_t kind;
    uint8_t rail_after;
    uint8_t minutes;
    uint8_t first_chip;
    uint8_t chip_count;
    uint8_t leg;
    bool bold;
    const char *text;
} Line;

#define MAX_LINES (3 + MAX_LEG_ROUTES + 3 * (MAX_LEGS - 1))

static Window *s_window;
static Layer *s_list;
static Layer *s_notch;
#ifndef PBL_ROUND
static Layer *s_header;
#endif
static Layer *s_names;
static Scroller *s_scroller;
static PhonePoll s_poll;
static int s_row = -1;
static TransitStop s_row_stop;
static ConnectionBadges s_row_badges;
static Detail s_detail;
static Detail s_next;
static bool s_next_ready;
static TransitStop s_legs[MAX_LEGS];
static Line s_lines[MAX_LINES];
static int s_line_count;
static int s_offset;
static char s_notes[MAX_LEGS][40];
static char s_to[MAX_LEGS][NAME_LEN + BADGE_LEN + 5];

static bool on_top(void) {
    return s_window && window_stack_get_top_window() == s_window;
}



static int read_badge(const uint8_t *data, int len, Badge *badge, uint8_t *extra, int extra_count) {
    if (len < 4 + extra_count) {
        return 0;
    }
    badge->shape = data[0];
    badge->color = (GColor){ .argb = data[1] };
    badge->text_color = (GColor){ .argb = data[2] };
    for (int i = 0; i < extra_count; i++) {
        extra[i] = data[3 + i];
    }
    int text_len = data[3 + extra_count];
    int used = 4 + extra_count + text_len;
    if (used > len) {
        return 0;
    }
    int copy = text_len < (int)sizeof(badge->text) - 1 ? text_len : (int)sizeof(badge->text) - 1;
    memcpy(badge->text, data + 4 + extra_count, copy);
    badge->text[copy] = '\0';
    return used;
}

void connection_read_badges(ConnectionBadges *out, const uint8_t *data, int len, const char *times) {
    memset(out, 0, sizeof(*out));
    copy_string(out->times, sizeof(out->times), times);
    if (!data || len < 1) {
        return;
    }
    if (len < 2) {
        return;
    }
    out->legs = data[0];
    out->more = data[1];
    int at = 2;
    while (out->count < CONN_ROW_BADGES && at < len) {
        int used = read_badge(data + at, len - at, &out->badges[out->count], NULL, 0);
        if (!used) {
            break;
        }
        at += used;
        out->count++;
    }
}

static void copy_text(char *into, size_t size, const char *from, size_t from_len) {
    size_t n = from_len < size - 1 ? from_len : size - 1;
    memcpy(into, from, n);
    into[n] = '\0';
}

static const char *read_name(char *into, const char *p) {
    const char *bar = strchr(p, '|');
    size_t n = bar ? (size_t)(bar - p) : strlen(p);
    copy_text(into, NAME_LEN + 1, p, n);
    return bar ? bar + 1 : p + n;
}

static void read_names(Detail *d, const char *names) {
    const char *p = read_name(d->board, names);
    for (int i = 0; i < d->leg_count; i++) {
        p = read_name(d->legs[i].headsign, p);
        p = read_name(d->legs[i].to, p);
    }
}

static void read_string(DictionaryIterator *iter, uint32_t key, char *into, size_t size) {
    Tuple *t = dict_find(iter, key);
    copy_string(into, size, t ? t->value->cstring : "");
}


static bool detail_ok(void) {
    return s_detail.loaded && s_detail.leg_count > 0 && s_detail.times[CONN_TIMES_STATUS] == CONN_STATUS_OK;
}

static GColor leg_background(int i) {
    return (GColor){ .argb = s_detail.legs[i].fields[CONN_LEG_BACKGROUND] };
}

static GColor header_color(void) {
#ifdef PBL_BW
    return GColorBlack;
#else
    return s_detail.loaded && s_detail.leg_count > 0 ? leg_background(s_detail.leg_count - 1) : s_row_stop.badge.color;
#endif
}

static void group_badges(ConnectionBadges *group, Badge *last) {
    if (!s_detail.loaded || s_detail.leg_count == 0) {
        *group = s_row_badges;
        *last = s_row_stop.badge;
        return;
    }
    memset(group, 0, sizeof(*group));
    group->legs = s_detail.leg_count;
    for (int i = 0; i < s_detail.chip_count; i++) {
        if (i < CONN_ROW_BADGES) {
            group->badges[group->count++] = s_detail.chips[i].badge;
        } else {
            group->more++;
        }
    }
    *last = s_detail.legs[s_detail.leg_count - 1].badge;
}

static int key_width(const char *text, const char *font_key) {
    return text_width(text, fonts_get_system_font(font_key));
}

static int key_height(const char *font_key) {
    return text_height(fonts_get_system_font(font_key));
}

#ifdef PBL_ROUND
#define CHIP_H round_u(17)
#define DOT_R round_u(3)
#define LINE_H round_u(17)
#define NAMES_Y round_u(45)
#endif


static int chip_width(int i) {
    char time[6];
    const LegRoute *r = &s_detail.chips[i];
    snprintf(time, sizeof(time), r->minutes == NO_MINUTES ? "--" : "%d", r->minutes);
    int chosen = detail_ok() ? s_detail.times[CONN_TIMES_LEG1_ROUTE] : -1;
    return badge_width(&r->badge, CHIP_H, true) + 3 + key_width(time, i == chosen ? LIST_BOLD : LIST_FONT);
}

#define CHIP_GAP 8

static void add_chip_lines(int width, Rail rail) {
    int first = 0;
    while (first < s_detail.chip_count && s_line_count < MAX_LINES) {
        int count = 0;
        int used = 0;
        while (first + count < s_detail.chip_count) {
            int w = chip_width(first + count) + (count ? CHIP_GAP : 0);
            if (count && used + w > width) {
                break;
            }
            used += w;
            count++;
        }
        s_lines[s_line_count++] = (Line) { .kind = LINE_CHIPS, .rail_after = rail, .first_chip = first, .chip_count = count };
        first += count;
    }
}

static void add_line(Line line) {
    if (s_line_count < MAX_LINES) {
        s_lines[s_line_count++] = line;
    }
}

static void build_lines(void) {
    s_line_count = 0;
#ifdef PBL_ROUND
    int chips_width = round_u(118);
#else
    int chips_width = layer_get_bounds(s_list).size.w - RAIL_INSET - DOT_R - 9;
#endif
    if (!s_detail.loaded) {
        add_line((Line) { .kind = LINE_MESSAGE, .text = s_detail.status[0] ? s_detail.status : "Loading...", .bold = true });
        return;
    }
    if (!detail_ok()) {
        add_line((Line) { .kind = LINE_MESSAGE, .text = s_detail.status[0] ? s_detail.status : "No connection soon", .bold = true });
        if (s_detail.board[0]) {
            add_line((Line) { .kind = LINE_STOP, .text = s_detail.board, .minutes = NO_MINUTES, .rail_after = RAIL_SOLID });
            add_chip_lines(chips_width, RAIL_NONE);
        }
        return;
    }
    int count = s_detail.leg_count;
    const Leg *last = &s_detail.legs[count - 1];
    bool end = last->to[0] && last->fields[CONN_LEG_ARRIVE] != NO_MINUTES;
    add_line((Line) { .kind = LINE_STOP, .text = s_detail.board, .minutes = s_detail.legs[0].fields[CONN_LEG_DEPART], .bold = true,
                      .rail_after = RAIL_SOLID });
    add_chip_lines(chips_width, count > 1 || end ? RAIL_SOLID : RAIL_NONE);
    if (count == 1) {
        snprintf(s_to[0], sizeof(s_to[0]), "%s to %s", s_detail.legs[0].badge.text, s_detail.legs[0].headsign);
        add_line((Line) { .kind = LINE_NOTE, .text = s_to[0], .rail_after = end ? RAIL_SOLID : RAIL_NONE });
    }
    for (int i = 1; i < count; i++) {
        const Leg *before = &s_detail.legs[i - 1];
        const Leg *leg = &s_detail.legs[i];
        add_line((Line) { .kind = LINE_STOP, .text = before->to, .minutes = before->fields[CONN_LEG_ARRIVE], .rail_after = RAIL_DOTTED });
        snprintf(s_notes[i], sizeof(s_notes[i]), "wait %d (%d min to change)", leg->fields[CONN_LEG_WAIT], leg->fields[CONN_LEG_CHANGE]);
        add_line((Line) { .kind = LINE_NOTE, .text = s_notes[i], .rail_after = RAIL_DOTTED });
        snprintf(s_to[i], sizeof(s_to[i]), "to %s", leg->headsign);
        add_line((Line) { .kind = LINE_LEG2, .leg = i, .text = s_to[i], .minutes = leg->fields[CONN_LEG_DEPART], .bold = true,
                          .rail_after = i < count - 1 || end ? RAIL_SOLID : RAIL_NONE });
    }
    if (end) {
        add_line((Line) { .kind = LINE_STOP, .text = last->to, .minutes = last->fields[CONN_LEG_ARRIVE] });
    }
}

static int visible_lines(void) {
#ifdef PBL_ROUND
    return VISIBLE_LINES;
#else
    int n = layer_get_bounds(s_list).size.h / LINE_H;
    return n > 0 ? n : 1;
#endif
}

static int max_offset(void) {
    int last = s_line_count - visible_lines();
    return last > 0 ? last : 0;
}


typedef struct {
    GPoint dot;
    int text_x;
    int right;
} LinePlace;

static LinePlace place_line(int i, GRect bounds) {
    LinePlace p;
#ifdef PBL_ROUND
    RoundRow row = round_list_row(i, LINE_H);
    p.dot = row.dot;
    p.text_x = row.text_x;
    p.right = row.right;
#else
    p.dot = GPoint(RAIL_INSET, i * LINE_H + LINE_H / 2);
    p.text_x = RAIL_INSET + DOT_R + 9;
    p.right = bounds.size.w - 4;
#endif
    return p;
}

static void draw_rail(GContext *ctx, Rail rail, GPoint from, GPoint to) {
    if (rail == RAIL_DOTTED) {
        draw_dotted_line(ctx, from, to);
    } else if (rail == RAIL_SOLID) {
        graphics_context_set_stroke_color(ctx, GColorBlack);
        graphics_context_set_stroke_width(ctx, 2);
        graphics_draw_line(ctx, from, to);
        graphics_context_set_stroke_width(ctx, 1);
    }
}

static void draw_scrolling(GContext *ctx, const char *text, const char *font_key, int x, int cy, int width, GColor color) {
    GFont font = fonts_get_system_font(font_key);
    int h = key_height(font_key);
    int top = cy - h / 2 - h / 5;
    graphics_context_set_text_color(ctx, color);
    graphics_draw_text(ctx, scroller_text(s_scroller, text, font, width), font, GRect(x, top, 500, h + 4),
                       GTextOverflowModeFill, GTextAlignmentLeft, NULL);
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_rect(ctx, GRect(x + width, top, 500, h + 4), 0, GCornerNone);
}

static void draw_chips(GContext *ctx, const Line *line, LinePlace p) {
    int x = p.text_x;
    int chosen = detail_ok() ? s_detail.times[CONN_TIMES_LEG1_ROUTE] : -1;
    for (int i = line->first_chip; i < line->first_chip + line->chip_count; i++) {
        const LegRoute *r = &s_detail.chips[i];
        char time[6];
        snprintf(time, sizeof(time), r->minutes == NO_MINUTES ? "--" : "%d", r->minutes);
        const char *font_key = i == chosen ? LIST_BOLD : LIST_FONT;
        Badge badge = badge_on(&r->badge, GColorWhite);
        int bw = badge_width(&badge, CHIP_H, true);
        badge_draw(ctx, &badge, x, p.dot.y - CHIP_H / 2, CHIP_H, true);
        int h = key_height(font_key);
        graphics_context_set_text_color(ctx, GColorBlack);
        graphics_draw_text(ctx, time, fonts_get_system_font(font_key), GRect(x + bw + 3, p.dot.y - h / 2 - h / 5, 40, h + 4),
                           GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        x += chip_width(i) + CHIP_GAP;
    }
}

static void draw_line_at(GContext *ctx, const Line *line, LinePlace p) {
    GColor quiet = PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack);
    switch (line->kind) {
        case LINE_CHIPS:
            draw_chips(ctx, line, p);
            return;
        case LINE_NOTE:
            draw_scrolling(ctx, line->text, NOTE_FONT, p.text_x, p.dot.y, p.right - p.text_x, quiet);
            return;
        case LINE_MESSAGE: {
#ifdef PBL_ROUND
            int x = PBL_DISPLAY_WIDTH / 2 - round_avail_width(p.dot.y, 6) / 2;
            int width = round_avail_width(p.dot.y, 6);
#else
            int x = 4;
            int width = p.right - 4;
#endif
            draw_scrolling(ctx, line->text, LIST_BOLD, x, p.dot.y, width, GColorBlack);
            return;
        }
        default:
            break;
    }
    if (line->kind == LINE_LEG2) {
        Badge badge = badge_on(&s_detail.legs[line->leg].badge, GColorWhite);
        int bw = badge_width(&badge, CHIP_H, true);
        badge_draw(ctx, &badge, p.dot.x - bw / 2, p.dot.y - CHIP_H / 2, CHIP_H, true);
        int clear = p.dot.x + (bw + 1) / 2 + 4;
        if (p.text_x < clear) {
            p.text_x = clear;
        }
    } else {
        graphics_context_set_fill_color(ctx, GColorBlack);
        graphics_fill_circle(ctx, p.dot, DOT_R);
    }
    char time[8];
    minutes_text(time, sizeof(time), line->minutes);
    const char *font_key = line->bold ? LIST_BOLD : LIST_FONT;
    int time_w = line->minutes == NO_MINUTES && line->kind == LINE_STOP && !detail_ok() ? 0 : key_width(time, font_key) + 4;
    draw_scrolling(ctx, line->text, font_key, p.text_x, p.dot.y, p.right - p.text_x - time_w, GColorBlack);
    if (time_w) {
        int h = key_height(font_key);
        graphics_context_set_text_color(ctx, GColorBlack);
        graphics_draw_text(ctx, time, fonts_get_system_font(font_key), GRect(p.right - time_w, p.dot.y - h / 2 - h / 5, time_w, h + 4),
                           GTextOverflowModeFill, GTextAlignmentRight, NULL);
    }
}

static void draw_timeline(GContext *ctx, GRect bounds) {
    int shown = s_line_count - s_offset;
    if (shown > visible_lines()) {
        shown = visible_lines();
    }
    LinePlace places[MAX_LINES];
    for (int i = 0; i < shown; i++) {
        places[i] = place_line(i, bounds);
    }
    for (int i = 0; i < shown; i++) {
        const Line *line = &s_lines[s_offset + i];
        if (i + 1 < shown) {
            draw_rail(ctx, line->rail_after, places[i].dot, places[i + 1].dot);
        }
    }
#ifndef PBL_ROUND
    if (shown > 0 && s_offset > 0) {
        draw_rail(ctx, s_lines[s_offset - 1].rail_after, GPoint(places[0].dot.x, 0), places[0].dot);
    }
    if (shown > 0 && s_offset + shown < s_line_count) {
        draw_rail(ctx, s_lines[s_offset + shown - 1].rail_after, places[shown - 1].dot,
                  GPoint(places[shown - 1].dot.x, bounds.size.h));
    }
#endif
    for (int i = 0; i < shown; i++) {
        draw_line_at(ctx, &s_lines[s_offset + i], places[i]);
    }
}


#define NAMES_GAP_CHARS 3

static int names_list(const char **names) {
    int count = 0;
    names[count++] = s_detail.board;
    for (int i = 0; i < s_detail.leg_count; i++) {
        if (s_detail.legs[i].to[0]) {
            names[count++] = s_detail.legs[i].to;
        }
    }
    return count;
}

static void names_update(Layer *layer, GContext *ctx) {
    if (!s_detail.loaded) {
        return;
    }
    GRect bounds = layer_get_bounds(layer);
    GFont font = fonts_get_system_font(HEAD_FONT);
    GColor ink = badge_readable_text(header_color());
    const char *names[MAX_LEGS + 1];
    int count = names_list(names);
    static char plain[(MAX_LEGS + 1) * (NAME_LEN + NAMES_GAP_CHARS)];
    int length = 0;
    for (int i = 0; i < count; i++) {
        length += snprintf(plain + length, sizeof(plain) - length, "%s%s", i ? " > " : "", names[i]);
    }
    int gap = 4 + ROWS_ARROW_WIDTH(NAMES_ARROW) + 4;
    int widths[MAX_LEGS + 1];
    int total = 0;
    for (int i = 0; i < count; i++) {
        widths[i] = key_width(names[i], HEAD_FONT);
        total += widths[i] + (i ? gap : 0);
    }
    int shift = 0;
    int skipped = scroller_text(s_scroller, plain, font, bounds.size.w) - plain;
    int x = 0;
    for (int i = 0, at = 0; i < count && skipped > 0; i++) {
        int len = strlen(names[i]);
        if (skipped <= at + len) {
            char prefix[NAME_LEN + 1];
            snprintf(prefix, sizeof(prefix), "%.*s", skipped - at, names[i]);
            shift = x + key_width(prefix, HEAD_FONT);
            break;
        }
        x += widths[i];
        at += len;
        if (skipped <= at + NAMES_GAP_CHARS) {
            shift = x + gap * (skipped - at) / NAMES_GAP_CHARS;
            break;
        }
        x += gap;
        at += NAMES_GAP_CHARS;
    }
#ifdef PBL_ROUND
    int left = total < bounds.size.w ? (bounds.size.w - total) / 2 : -shift;
#else
    int left = total < bounds.size.w ? 0 : -shift;
#endif
    int h = key_height(HEAD_FONT);
    graphics_context_set_text_color(ctx, ink);
    for (int i = 0; i < count; i++) {
        if (i) {
            rows_draw_arrow(ctx, left + 4, bounds.size.h / 2 + 1, NAMES_ARROW, ink);
            left += gap;
        }
        graphics_draw_text(ctx, names[i], font, GRect(left, bounds.size.h / 2 - h / 2 - h / 5, widths[i] + 4, h + 4),
                           GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        left += widths[i];
    }
}

static void wait_text(char *buffer, size_t size) {
    buffer[0] = '\0';
    if (!detail_ok() || s_detail.leg_count < 2) {
        return;
    }
    int wait = 0;
    for (int i = 1; i < s_detail.leg_count; i++) {
        wait += s_detail.legs[i].fields[CONN_LEG_WAIT];
    }
    snprintf(buffer, size, "wait %d", wait);
}

#ifndef PBL_ROUND
static void header_update(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    GColor background = header_color();
    GColor ink = badge_readable_text(background);
    graphics_context_set_fill_color(ctx, background);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    char wait[12];
    wait_text(wait, sizeof(wait));
    int wait_w = wait[0] ? key_width(wait, HEAD_WAIT_FONT) : 0;
    ConnectionBadges group;
    Badge leg2;
    group_badges(&group, &leg2);
    rows_badge_group(ctx, 4, HEAD_Y, HEAD_LEG1_H, HEAD_LEG2_H, &group, &leg2, CONN_ROW_BADGES,
                     bounds.size.w - 8 - (wait_w ? wait_w + 6 : 0), ink, background);
    if (wait[0]) {
        graphics_context_set_text_color(ctx, ink);
        graphics_draw_text(ctx, wait, fonts_get_system_font(HEAD_WAIT_FONT), GRect(bounds.size.w - 4 - wait_w - 2, HEAD_WAIT_Y, wait_w + 4, HEAD_SUB_H),
                           GTextOverflowModeFill, GTextAlignmentRight, NULL);
    }
}

static void list_update(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    draw_timeline(ctx, bounds);
}
#else
static void list_update(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    draw_timeline(ctx, bounds);

    GColor background = header_color();
    GColor ink = badge_readable_text(background);
    round_draw_header(ctx, background);
    ConnectionBadges group;
    Badge leg2;
    group_badges(&group, &leg2);
    int max_w = round_avail_width(round_u(25), round_u(10));
    int group_w = rows_badge_group(NULL, 0, 0, round_u(16), round_u(19), &group, &leg2, CONN_ROW_BADGES, max_w, ink, background);
    rows_badge_group(ctx, (PBL_DISPLAY_WIDTH - group_w) / 2, round_u(25) - round_u(19) / 2, round_u(16), round_u(19), &group, &leg2, CONN_ROW_BADGES, max_w, ink, background);
    char wait[12];
    wait_text(wait, sizeof(wait));
    if (wait[0]) {
        int h = key_height(HEAD_BOLD);
        graphics_context_set_text_color(ctx, ink);
        graphics_draw_text(ctx, wait, fonts_get_system_font(HEAD_BOLD), GRect(0, round_u(64) - h / 2 - h / 5, PBL_DISPLAY_WIDTH, h + 4),
                           GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    }
}
#endif

static void relayout(void) {
    if (!s_window) {
        return;
    }
    build_lines();
    if (s_offset > max_offset()) {
        s_offset = max_offset();
    }
    scroller_restart(s_scroller);
    layer_mark_dirty(s_list);
    layer_mark_dirty(s_names);
#ifndef PBL_ROUND
    layer_mark_dirty(s_header);
#endif
}

static void scroller_redraw(void *context) {
    layer_mark_dirty(s_list);
    layer_mark_dirty(s_names);
}

static void scroll_by(int delta) {
    int before = s_offset;
    s_offset += delta;
    if (s_offset > max_offset()) {
        s_offset = max_offset();
    }
    if (s_offset < 0) {
        s_offset = 0;
    }
    if (s_offset != before) {
        scroller_restart(s_scroller);
        layer_mark_dirty(s_list);
    }
}

static void scroll_up(ClickRecognizerRef recognizer, void *context) {
    scroll_by(-1);
}

static void scroll_down(ClickRecognizerRef recognizer, void *context) {
    scroll_by(1);
}

static void apply_next(void) {
    if (!s_next_ready) {
        return;
    }
    s_next_ready = false;
    s_detail = s_next;
    relayout();
}


void connection_received(DictionaryIterator *iter) {
    Tuple *row = dict_find(iter, MESSAGE_KEY_Conn_Row);
    if (!s_window || !row || row->value->int32 != s_row) {
        return;
    }
    Tuple *times = dict_find(iter, MESSAGE_KEY_Conn_Times);
    if (!times) {
        if (!s_detail.loaded) {
            read_string(iter, MESSAGE_KEY_Conn_Status, s_detail.status, sizeof(s_detail.status));
            relayout();
        }
        return;
    }
    Detail *d = &s_next;
    memset(d, 0, sizeof(*d));
    const uint8_t *bytes = times->value->data;
    for (int i = 0; i < CONN_TIMES_COUNT && i < times->length; i++) {
        d->times[i] = bytes[i];
    }
    Tuple *chips = dict_find(iter, MESSAGE_KEY_Conn_Chips);
    if (chips && chips->length > 0) {
        const uint8_t *data = chips->value->data;
        int at = 1;
        for (int i = 0; i < data[0] && i < MAX_LEG_ROUTES; i++) {
            uint8_t extra[2];
            int used = read_badge(data + at, chips->length - at, &d->chips[i].badge, extra, 2);
            if (!used) {
                break;
            }
            d->chips[i].background = (GColor){ .argb = extra[0] };
            d->chips[i].minutes = extra[1];
            d->chip_count++;
            at += used;
        }
    }
    Tuple *legs = dict_find(iter, MESSAGE_KEY_Conn_Legs);
    if (legs) {
        int at = 0;
        while (d->leg_count < MAX_LEGS && at < legs->length) {
            Leg *leg = &d->legs[d->leg_count];
            int used = read_badge(legs->value->data + at, legs->length - at, &leg->badge, leg->fields, CONN_LEG_COUNT);
            if (!used) {
                break;
            }
            at += used;
            d->leg_count++;
        }
    }
    Tuple *names = dict_find(iter, MESSAGE_KEY_Conn_Names);
    read_names(d, names ? names->value->cstring : "");
    read_string(iter, MESSAGE_KEY_Conn_Status, d->status, sizeof(d->status));
    d->loaded = true;
    s_next_ready = true;
    if (on_top()) {
        apply_next();
    }
}


static void build_leg(int i) {
    TransitStop *t = &s_legs[i];
    const Leg *leg = &s_detail.legs[i];
    memset(t, 0, sizeof(*t));
    copy_string(t->name, sizeof(t->name), leg->badge.text);
    copy_string(t->destination, sizeof(t->destination), leg->headsign);
    t->badge = leg->badge;
    t->color = leg_background(i);
    t->highlight_color = leg_background(i);
    t->next_time_minutes = leg->fields[CONN_LEG_DEPART];
    uint8_t flags = leg->fields[CONN_LEG_FLAGS];
    t->flags = ((flags & CONN_FLAG_LIVE) ? STOP_LIVE : 0) | ((flags & CONN_FLAG_FAVORITE) ? STOP_FAVORITE : 0);
    t->then_minutes = NO_MINUTES;
}

static void open_leg(int leg) {
    if (!detail_ok() || leg >= s_detail.leg_count) {
        return;
    }
    build_leg(leg);
    detail_show(&s_legs[leg], CONNECTION_INDEX_BASE + s_row * MAX_LEGS + leg);
}

TransitStop *connection_leg_stop(int index) {
    int k = index - CONNECTION_INDEX_BASE;
    if (k < 0 || k / MAX_LEGS != s_row) {
        return NULL;
    }
    return &s_legs[k % MAX_LEGS];
}


#define ACTION_REFRESH (MAX_LEGS + 1)

static void action_done(int action) {
    if (action == ACTION_REFRESH) {
        phone_poll_start(&s_poll);
    } else if (action > 0) {
        open_leg(action - 1);
    }
}

static void select_click(ClickRecognizerRef recognizer, void *context) {
    static char s_leg_labels[MAX_LEGS][NAME_LEN + BADGE_LEN + 5];
    ActionMenuLevel *root = action_menu_level_create(MAX_LEGS + 1);
    if (detail_ok()) {
        for (int i = 0; i < s_detail.leg_count; i++) {
            snprintf(s_leg_labels[i], sizeof(s_leg_labels[i]), "%s to %s", s_detail.legs[i].badge.text, s_detail.legs[i].headsign);
            actions_add(root, s_leg_labels[i], i + 1);
        }
    }
    actions_add(root, "Refresh now", ACTION_REFRESH);
    actions_open(root, PBL_IF_COLOR_ELSE(detail_ok() ? header_color() : GColorDarkGray, GColorBlack), action_done);
}

static void click_config(void *context) {
    window_single_click_subscribe(BUTTON_ID_SELECT, select_click);
    window_single_repeating_click_subscribe(BUTTON_ID_UP, SCROLL_REPEAT_MS, scroll_up);
    window_single_repeating_click_subscribe(BUTTON_ID_DOWN, SCROLL_REPEAT_MS, scroll_down);
}


static void window_load(Window *window) {
    Layer *root = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(root);
    s_scroller = scroller_create(scroller_redraw, NULL);
#ifdef PBL_ROUND
    s_list = layer_create(bounds);
    layer_set_update_proc(s_list, list_update);
    layer_add_child(root, s_list);
    int names_h = key_height(HEAD_FONT) + 4;
    int names_w = round_avail_width(NAMES_Y, names_h / 3);
    s_names = layer_create(GRect((PBL_DISPLAY_WIDTH - names_w) / 2, NAMES_Y - names_h / 2, names_w, names_h));
    layer_set_update_proc(s_names, names_update);
    layer_add_child(root, s_names);
#else
    s_header = layer_create(GRect(0, 0, bounds.size.w, HEADER_HEIGHT));
    layer_set_update_proc(s_header, header_update);
    layer_add_child(root, s_header);
    s_names = layer_create(GRect(4, HEAD_SUB_Y, bounds.size.w - 8, HEAD_SUB_H));
    layer_set_update_proc(s_names, names_update);
    layer_add_child(s_header, s_names);
    int top = HEADER_HEIGHT + 4;
    s_list = layer_create(GRect(0, top, bounds.size.w, bounds.size.h - top));
    layer_set_update_proc(s_list, list_update);
    layer_add_child(root, s_list);
#endif
    s_notch = notch_create(bounds, GColorBlack);
    layer_add_child(root, s_notch);
    relayout();
}

static void window_appear(Window *window) {
    apply_next();
    phone_poll_start(&s_poll);
}

static void window_disappear(Window *window) {
    phone_poll_stop(&s_poll);
}

static void window_unload(Window *window) {
    phone_poll_stop(&s_poll);
    scroller_destroy(s_scroller);
    s_scroller = NULL;
    notch_destroy(s_notch);
    layer_destroy(s_names);
    layer_destroy(s_list);
#ifndef PBL_ROUND
    layer_destroy(s_header);
#endif
    s_names = NULL;
    s_list = NULL;
    window_destroy(s_window);
    s_window = NULL;
    s_row = -1;
}

void connection_show(int row, const TransitStop *stop, const ConnectionBadges *badges) {
    if (s_window) {
        return;
    }
    s_row = row;
    s_poll = (PhonePoll) { .key = MESSAGE_KEY_RequestConnection, .value = row, .every_ms = REFRESH_MS };
    s_row_stop = *stop;
    s_row_badges = *badges;
    s_offset = 0;
    memset(&s_detail, 0, sizeof(s_detail));
    s_next_ready = false;
    s_window = window_create();
    window_set_background_color(s_window, GColorWhite);
    window_set_click_config_provider(s_window, click_config);
    window_set_window_handlers(s_window, (WindowHandlers) {
        .load = window_load,
        .appear = window_appear,
        .disappear = window_disappear,
        .unload = window_unload,
    });
    window_stack_push(s_window, true);
}
