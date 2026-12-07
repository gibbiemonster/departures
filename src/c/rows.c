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

#include "rows.h"
#include "alerts.h"
#include "glyphs.h"
#include "ui.h"

static GFont s_leco_font;

void rows_init(void) {
    s_leco_font = fonts_get_system_font(FONT_KEY_LECO_32_BOLD_NUMBERS);
}

void rows_fill_stop(TransitStop *stop, const char *name, int minutes, const char *destination, int mode,
                    const Badge *badge, GColor color, GColor highlight_color, uint32_t info, int then) {
#define INFO(field) ((info >> STOP_INFO_##field##_SHIFT) & STOP_INFO_##field##_MASK)
    copy_string(stop->name, sizeof(stop->name), name);
    stop->next_time_minutes = minutes;
    copy_string(stop->destination, sizeof(stop->destination), destination);
    stop->alerts = 0;
    stop->mode = mode;
    stop->flags = (INFO(LIVE) ? STOP_LIVE : 0) | (INFO(CANCELLED) ? STOP_CANCELLED : 0) |
                  (INFO(FAVORITE) ? STOP_FAVORITE : 0) | (INFO(NO_TRIPS) ? STOP_NO_TRIPS : 0) |
                  (INFO(CONNECTION) ? STOP_CONNECTION : 0) | (INFO(SCHEDULED) ? STOP_SCHEDULED : 0);
    stop->occupancy = INFO(OCCUPANCY);
    stop->delay = (int)INFO(DELAY) - DELAY_OFFSET;
    stop->walk = INFO(WALK);
    stop->then_minutes = (then >= 0 && then < NO_MINUTES) ? then : NO_MINUTES;
#undef INFO
    stop->badge = *badge;
    stop->color = color;
    stop->highlight_color = highlight_color;
}


#define GROUP_GAP 2
#define ARROW_SIZE 9
#define ARROW_SPACE (4 + ROWS_ARROW_WIDTH(ARROW_SIZE) + 4)

void rows_draw_arrow(GContext *ctx, int x, int cy, int size, GColor ink) {
    int half = size / 2;
    graphics_context_set_fill_color(ctx, ink);
    for (int i = -half; i <= half; i++) {
        graphics_fill_rect(ctx, GRect(x, cy + i, half - abs(i) + 1, 1), 0, GCornerNone);
    }
}

GColor rows_quiet_ink(GColor ink) {
    return PBL_IF_COLOR_ELSE(gcolor_equal(ink, GColorWhite) ? GColorLightGray : GColorDarkGray, ink);
}

static void plus_text(char *buffer, size_t size, int more) {
    snprintf(buffer, size, "+%d", more);
}

static __attribute__((noinline)) int group_width(const ConnectionBadges *conn, const Badge *leg2, int h1, int h2,
                                                 int max_leg1, int max_w, int *shown) {
    int tail_w = conn->legs < 2 ? 0 : ARROW_SPACE + badge_width(leg2, h2, false);
    *shown = conn->count < max_leg1 ? conn->count : max_leg1;
    while (true) {
        int width = tail_w;
        for (int i = 0; i < *shown; i++) {
            width += badge_width(&conn->badges[i], h1, true) + (i ? GROUP_GAP : 0);
        }
        int more = conn->more + conn->count - *shown;
        if (more > 0) {
            char plus[12];
            plus_text(plus, sizeof(plus), more);
            width += 3 + text_width(plus, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
        }
        if (width <= max_w || *shown <= 1) {
            return width;
        }
        (*shown)--;
    }
}

int rows_badge_group(GContext *ctx, int x, int y, int h1, int h2, const ConnectionBadges *conn, const Badge *leg2,
                     int max_leg1, int max_w, GColor ink, GColor background) {
    int shown;
    int width = group_width(conn, leg2, h1, h2, max_leg1, max_w, &shown);
    if (!ctx) {
        return width;
    }
    static Badge badge;
    int cy = y + h2 / 2;
    for (int i = 0; i < shown; i++) {
        badge = badge_on(&conn->badges[i], background);
        x += badge_draw(ctx, &badge, x, cy - h1 / 2, h1, true) + GROUP_GAP;
    }
    x -= shown ? GROUP_GAP : 0;
    int more = conn->more + conn->count - shown;
    if (more > 0) {
        static char plus[12];
        GFont plus_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
        plus_text(plus, sizeof(plus), more);
        int pw = text_width(plus, plus_font);
        graphics_context_set_text_color(ctx, ink);
        graphics_draw_text(ctx, plus, plus_font, GRect(x + 3, cy - 10, pw + 2, 18), GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        x += 3 + pw;
    }
    if (conn->legs < 2) {
        return width;
    }
    rows_draw_arrow(ctx, x + 4, cy, ARROW_SIZE, rows_quiet_ink(ink));
    x += ARROW_SPACE;
    badge = badge_on(leg2, background);
    badge_draw(ctx, &badge, x, y, h2, false);
    return width;
}

static const char *time_label(const TransitStop *stop) {
    if (!(stop->flags & STOP_CONNECTION)) {
        return "min";
    }
    return (stop->flags & STOP_SCHEDULED) ? "sched" : "leave";
}

#ifndef PBL_ROUND

#define TIME_DIGITS_MID 21
#define STATUS_SLOT_DY 13
#define ROW_TIME_WIDTH 52
#define ROW_BADGE_Y 6
#define ROW_BADGE_HEIGHT 30
#define ROW_PLACE_Y 36
#define ROW_DESTINATION_Y 50

static int s_min_width;

#define CONN_BADGE_HEIGHT_LEG1 PBL_IF_RECT_ELSE((PBL_DISPLAY_WIDTH >= 200 ? 24 : 20), 22)
#define CONN_BADGE_HEIGHT_LEG2 PBL_IF_RECT_ELSE((PBL_DISPLAY_WIDTH >= 200 ? ROW_BADGE_HEIGHT : 26), 28)
#define CONN_MAX_LEG1 (PBL_DISPLAY_WIDTH >= 200 ? 3 : 2)

static void draw_time_text(GContext *ctx, GRect rect, const TransitStop *stop, GColor text_color) {
    GFont label_font = fonts_get_system_font(FONT_KEY_GOTHIC_18);
    bool cancelled = (stop->flags & STOP_CANCELLED) != 0;
    bool live = (stop->flags & STOP_LIVE) != 0 && !cancelled;
    char buffer[12];
    snprintf(buffer, sizeof(buffer), "%d", stop->next_time_minutes);

    int right = rect.origin.x + rect.size.w;
    graphics_context_set_text_color(ctx, text_color);
    if (stop->flags & STOP_NO_TRIPS) {
        graphics_draw_text(ctx, "--", fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD),
                           GRect(right - 50, rect.origin.y - 1, 50, 34), GTextOverflowModeFill, GTextAlignmentRight, NULL);
        return;
    }
    if (stop->next_time_minutes <= 0 && !cancelled) {
        graphics_draw_text(ctx, "now", fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD),
                           GRect(right - 60, rect.origin.y - 1, 60, 34), GTextOverflowModeFill, GTextAlignmentRight, NULL);
        if (live) {
            glyph_live(ctx, right - LIVE_W, rect.origin.y + rect.size.h / 2 + STATUS_SLOT_DY - LIVE_H / 2, text_color);
        }
        return;
    }
    graphics_draw_text(ctx, buffer, s_leco_font, GRect(right - 50, rect.origin.y, 50, rect.size.h),
                       GTextOverflowModeFill, GTextAlignmentRight, NULL);

    GRect label_rect = GRect(right - 50, rect.origin.y + rect.size.h / 2, 50, rect.size.h / 2);
    if (cancelled) {
        int number_w = text_width(buffer, s_leco_font);
        int y = rect.origin.y + TIME_DIGITS_MID;
        graphics_context_set_stroke_color(ctx, text_color);
        graphics_context_set_stroke_width(ctx, 2);
        graphics_draw_line(ctx, GPoint(right - number_w - 2, y), GPoint(right - 1, y));
        graphics_context_set_stroke_width(ctx, 1);
        label_rect.origin.y += 2;
        graphics_draw_text(ctx, "cancel", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), label_rect,
                           GTextOverflowModeFill, GTextAlignmentRight, NULL);
        return;
    }
    const char *label = time_label(stop);
    bool min = strcmp(label, "min") == 0;
    graphics_draw_text(ctx, label, label_font, label_rect, GTextOverflowModeFill, GTextAlignmentRight, NULL);

    if (!live) {
        return;
    }
    if (!s_min_width) {
        s_min_width = text_width("min", label_font);
    }
    int slot_right = right - (min ? s_min_width : text_width(label, label_font)) - 4;
    int cy = rect.origin.y + rect.size.h / 2 + STATUS_SLOT_DY;
    char delay[6];
    glyph_delay_text(delay, sizeof(delay), stop->delay);
    if (delay[0]) {
        glyph_delay_badge(ctx, slot_right - glyph_delay_badge_width(delay), cy, delay);
    } else {
        glyph_live(ctx, slot_right - LIVE_W, cy - LIVE_H / 2, text_color);
    }
}

static int time_width(const TransitStop *stop) {
    if ((stop->flags & STOP_NO_TRIPS) || (stop->next_time_minutes <= 0 && !(stop->flags & STOP_CANCELLED))) {
        return text_width((stop->flags & STOP_NO_TRIPS) ? "--" : "now", fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD));
    }
    char buffer[12];
    snprintf(buffer, sizeof(buffer), "%d", stop->next_time_minutes);
    return text_width(buffer, s_leco_font);
}

static void draw_rect(GContext *ctx, GRect bounds, const TransitStop *stop, const char *place,
                      const ConnectionBadges *conn, Scroller *scroller, bool highlighted) {
    GColor background = stop->color;
#ifdef PBL_BW
    if (highlighted) {
        background = GColorWhite;
    }
#endif
    graphics_context_set_fill_color(ctx, background);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);

    GColor text_color = badge_readable_text(background);

#ifndef PBL_BW
    if (highlighted) {
        graphics_context_set_fill_color(ctx, stop->badge.color);
        graphics_fill_rect(ctx, GRect(0, 0, ROW_SELECTION_BAR, bounds.size.h), 0, GCornerNone);
    }
#endif

    int badge_w;
    if (conn) {
        int h2 = CONN_BADGE_HEIGHT_LEG2;
        badge_w = rows_badge_group(ctx, ROW_PAD, ROW_BADGE_Y + (ROW_BADGE_HEIGHT - h2) / 2, CONN_BADGE_HEIGHT_LEG1, h2, conn,
                                   &stop->badge, CONN_MAX_LEG1, bounds.size.w - ROW_PAD - time_width(stop) - 8,
                                   text_color, background);
        place = conn->times;
    } else {
        badge_w = badge_draw(ctx, &stop->badge, ROW_PAD, ROW_BADGE_Y, ROW_BADGE_HEIGHT, false);
    }
    bool show_name = !conn && strcmp(stop->name, stop->badge.text) != 0;
    if (show_name) {
        graphics_context_set_text_color(ctx, text_color);
        graphics_draw_text(ctx, stop->name, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                           GRect(ROW_PAD + badge_w + 6, ROW_BADGE_Y + 1, bounds.size.w - ROW_PAD - badge_w - 6 - ROW_TIME_WIDTH, 22),
                           GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    }

    GFont destination_font = fonts_get_system_font(FONT_KEY_GOTHIC_18);
    GFont place_font = fonts_get_system_font(FONT_KEY_GOTHIC_14);
    int destination_y = ROW_DESTINATION_Y;

    int place_right = bounds.size.w - (conn ? 52 : 34);
    graphics_context_set_text_color(ctx, rows_quiet_ink(text_color));
    if (stop->then_minutes != NO_MINUTES) {
        char then[12];
        snprintf(then, sizeof(then), "then %d", stop->then_minutes);
        int then_w = text_width(then, place_font);
        if (!show_name) {
            graphics_draw_text(ctx, then, place_font, GRect(ROW_PAD + badge_w + 6, ROW_BADGE_Y + ROW_BADGE_HEIGHT / 2 - 9, then_w + 2, 16),
                               GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        } else {
            graphics_draw_text(ctx, then, place_font, GRect(place_right - then_w, ROW_PLACE_Y, then_w + 2, 16),
                               GTextOverflowModeFill, GTextAlignmentLeft, NULL);
            place_right -= then_w + 6;
        }
    }
    if (conn && highlighted && !scroller_fits(place, place_font, place_right - ROW_PAD)) {
        graphics_draw_text(ctx, scroller_text(scroller, place, place_font, place_right - ROW_PAD), place_font,
                           GRect(ROW_PAD, ROW_PLACE_Y, 300, 16), GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        graphics_context_set_fill_color(ctx, background);
        graphics_fill_rect(ctx, GRect(place_right, ROW_PLACE_Y, bounds.size.w - place_right, 16), 0, GCornerNone);
    } else {
        graphics_draw_text(ctx, place, place_font, GRect(ROW_PAD, ROW_PLACE_Y, place_right - ROW_PAD, 16),
                           GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    }
    int destination_w = bounds.size.w - ROW_PAD - ROW_TIME_WIDTH - (stop->alerts > 0 ? ALERT_ICON_W + 4 : 0);
    const char *destination = highlighted
        ? scroller_text(scroller, stop->destination, destination_font, destination_w)
        : stop->destination;
    graphics_context_set_text_color(ctx, text_color);
    graphics_draw_text(ctx, destination, destination_font, GRect(ROW_PAD, destination_y, 300, 22),
                       GTextOverflowModeFill, GTextAlignmentLeft, NULL);
    graphics_context_set_fill_color(ctx, background);
    graphics_fill_rect(ctx, GRect(ROW_PAD + destination_w, destination_y, bounds.size.w - ROW_PAD - destination_w, 22), 0, GCornerNone);

    if (stop->alerts > 0) {
        alerts_icon_draw(ctx, ROW_PAD + destination_w + 4, destination_y + 4);
    }

    draw_time_text(ctx, bounds, stop, text_color);

    if (STOP_SHOWS_CAPACITY(stop)) {
        glyph_capacity(ctx, bounds.size.w - CAP_W - 3, bounds.size.h - CAP_H - 5, STOP_CAPACITY(stop), text_color);
    }
}

#endif

#ifdef PBL_ROUND

#define FOCUSED_BADGE_HEIGHT 32
#define FOCUSED_PLACE_Y 77
#define FOCUSED_DEST_Y 92
#define PREVIEW_BADGE_HEIGHT 24
#define FOCUSED_DIGITS_MID 22

static void draw_focused_extras(GContext *ctx, GRect bounds, const TransitStop *stop, GColor text_color, int left, int right) {
    bool cancelled = (stop->flags & STOP_CANCELLED) != 0;
    bool live = (stop->flags & STOP_LIVE) != 0 && !cancelled;
    bool alert = stop->alerts > 0;
    bool pips = STOP_SHOWS_CAPACITY(stop);

    int left_x0 = 10;
    int left_x1 = left - 4;
    if (left_x1 - left_x0 >= 24) {
        int cx = (left_x0 + left_x1) / 2;
        graphics_context_set_text_color(ctx, text_color);
        static char delay[6];
        glyph_delay_text(delay, sizeof(delay), live ? stop->delay : 0);
        if (delay[0]) {
            glyph_delay_badge(ctx, cx - glyph_delay_badge_width(delay) / 2, 52, delay);
        } else if (live) {
            glyph_live(ctx, cx - LIVE_W / 2, 52 - LIVE_H / 2, text_color);
        }
        GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
        if (stop->walk > 0) {
            static char walk[8];
            snprintf(walk, sizeof(walk), "%dm", stop->walk);
            int tw = text_width(walk, font);
            int x = cx - (WALK_W + 3 + tw) / 2;
            glyph_walk(ctx, x, 70 - WALK_H / 2, text_color);
            graphics_draw_text(ctx, walk, font, GRect(x + WALK_W + 3, 70 - 9, tw + 4, 18),
                               GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        } else if (stop->then_minutes != NO_MINUTES) {
            static char then[16];
            snprintf(then, sizeof(then), "then %d", stop->then_minutes);
            GFont quiet = fonts_get_system_font(FONT_KEY_GOTHIC_14);
            int tw = text_width(then, quiet);
            if (tw > left_x1 - left_x0) {
                snprintf(then, sizeof(then), "+%dm", stop->then_minutes - stop->next_time_minutes);
                tw = text_width(then, quiet);
            }
            graphics_context_set_text_color(ctx, rows_quiet_ink(text_color));
            graphics_draw_text(ctx, then, quiet, GRect(cx - tw / 2, 70 - 9, tw + 4, 18),
                               GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        }
    }

    int right_x0 = right + 4;
    int right_x1 = bounds.size.w - 10;
    int cx = pips && right_x1 - right_x0 >= CAP_W ? (right_x0 + right_x1) / 2 : bounds.size.w - 30;
    if (alert && pips) {
        alerts_icon_draw(ctx, cx - ALERT_ICON_W / 2, 44);
        glyph_capacity(ctx, cx - CAP_W / 2, 64, STOP_CAPACITY(stop), text_color);
    } else if (alert) {
        alerts_icon_draw(ctx, bounds.size.w - 38, 52);
    } else if (pips) {
        glyph_capacity(ctx, cx - CAP_W / 2, 57, STOP_CAPACITY(stop), text_color);
    }
}

#define CONN_FOCUSED_LEG1 24
#define CONN_FOCUSED_LEG2 30

static void draw_focused_cell(GContext *ctx, GRect bounds, const TransitStop *stop, const char *place,
                              const ConnectionBadges *conn, Scroller *scroller, GColor text_color) {
    GFont name_font = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
    bool show_name = !conn && strcmp(stop->name, stop->badge.text) != 0;
    if (conn) {
        int max_w = bounds.size.w * 3 / 4;
        int group_w = rows_badge_group(NULL, 0, 0, CONN_FOCUSED_LEG1, CONN_FOCUSED_LEG2, conn, &stop->badge, CONN_ROW_BADGES,
                                       max_w, text_color, stop->color);
        rows_badge_group(ctx, (bounds.size.w - group_w) / 2, 8 + (FOCUSED_BADGE_HEIGHT - CONN_FOCUSED_LEG2) / 2,
                         CONN_FOCUSED_LEG1, CONN_FOCUSED_LEG2, conn, &stop->badge, CONN_ROW_BADGES, max_w, text_color, stop->color);
        place = conn->times;
    }
    int badge_w = conn ? 0 : badge_width(&stop->badge, FOCUSED_BADGE_HEIGHT, false);
    int name_w = show_name ? text_width(stop->name, name_font) : 0;
    int x = (bounds.size.w - (badge_w + (show_name ? 8 + name_w : 0))) / 2;
    if (!conn) {
        badge_draw(ctx, &stop->badge, x, 8, FOCUSED_BADGE_HEIGHT, false);
    }
    graphics_context_set_text_color(ctx, text_color);
    if (show_name) {
        graphics_draw_text(ctx, stop->name, name_font, GRect(x + badge_w + 8, 9, name_w + 6, 30),
                           GTextOverflowModeFill, GTextAlignmentLeft, NULL);
    }

    bool cancelled = (stop->flags & STOP_CANCELLED) != 0;
    int minutes = stop->next_time_minutes;
    int block_left;
    int block_right;
    if ((stop->flags & STOP_NO_TRIPS) || (minutes <= 0 && !cancelled)) {
        const char *word = (stop->flags & STOP_NO_TRIPS) ? "--" : "now";
        GFont now_font = fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD);
        int now_w = text_width(word, now_font);
        block_left = (bounds.size.w - now_w) / 2;
        block_right = block_left + now_w;
        graphics_draw_text(ctx, word, now_font, GRect(0, 44, bounds.size.w, 34),
                           GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    } else {
        static char number[12];
        snprintf(number, sizeof(number), "%d", minutes < 0 ? 0 : minutes);
        int number_w = text_width(number, s_leco_font);
        GFont label_font = fonts_get_system_font(cancelled ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_18);
        const char *label = cancelled ? "cancel" : time_label(stop);
        int label_w = (cancelled || conn) ? text_width(label, label_font) : 30;
        block_left = (bounds.size.w - (number_w + 4 + label_w)) / 2;
        block_right = block_left + number_w + 4 + label_w;
        graphics_draw_text(ctx, number, s_leco_font, GRect(block_left, 40, number_w + 4, 40),
                           GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        graphics_draw_text(ctx, label, label_font, GRect(block_left + number_w + 4, 56, label_w + 4, 24),
                           GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        if (cancelled) {
            graphics_context_set_stroke_color(ctx, text_color);
            graphics_context_set_stroke_width(ctx, 3);
            graphics_draw_line(ctx, GPoint(block_left, 40 + FOCUSED_DIGITS_MID), GPoint(block_left + number_w, 40 + FOCUSED_DIGITS_MID));
            graphics_context_set_stroke_width(ctx, 1);
        }
    }

    draw_focused_extras(ctx, bounds, stop, text_color, block_left, block_right);

    GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_18);
    int box_w = bounds.size.w * 5 / 6;
    int box_x = (bounds.size.w - box_w) / 2;
    if (place[0]) {
        graphics_context_set_text_color(ctx, rows_quiet_ink(text_color));
        graphics_draw_text(ctx, place, fonts_get_system_font(FONT_KEY_GOTHIC_14), GRect(box_x, FOCUSED_PLACE_Y, box_w, 16),
                           GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
        graphics_context_set_text_color(ctx, text_color);
    }
    if (scroller_fits(stop->destination, font, box_w)) {
        graphics_draw_text(ctx, stop->destination, font, GRect(box_x, FOCUSED_DEST_Y, box_w, 22),
                           GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    } else {
        graphics_draw_text(ctx, scroller_text(scroller, stop->destination, font, box_w), font, GRect(box_x, FOCUSED_DEST_Y, 300, 22),
                           GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        graphics_context_set_fill_color(ctx, stop->color);
        graphics_fill_rect(ctx, GRect(box_x + box_w, FOCUSED_DEST_Y, bounds.size.w - box_x - box_w, 22), 0, GCornerNone);
    }
}

static void draw_preview_cell(GContext *ctx, GRect bounds, const TransitStop *stop, const ConnectionBadges *conn,
                              GColor text_color, int lean) {
    GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_18);
    GFont bold = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
    bool cancelled = (stop->flags & STOP_CANCELLED) != 0;
    static char minutes[12];
    if (stop->flags & STOP_NO_TRIPS) {
        snprintf(minutes, sizeof(minutes), "--");
    } else if (cancelled) {
        snprintf(minutes, sizeof(minutes), "cancel");
    } else if (stop->next_time_minutes <= 0) {
        snprintf(minutes, sizeof(minutes), "now");
    } else {
        snprintf(minutes, sizeof(minutes), "%dm", stop->next_time_minutes);
    }
    int conn_max = conn && conn->legs < 2 ? CONN_ROW_BADGES : 1;
    int conn_max_w = conn && conn->legs < 2 ? bounds.size.w / 2 : 0;
    int badge_w = conn ? rows_badge_group(NULL, 0, 0, PREVIEW_BADGE_HEIGHT - 4, PREVIEW_BADGE_HEIGHT, conn, &stop->badge, conn_max,
                                          conn_max_w, text_color, stop->color)
                       : badge_width(&stop->badge, PREVIEW_BADGE_HEIGHT, false);
    int minutes_w = text_width(minutes, bold);
    int destination_w = conn ? 0 : text_width(stop->destination, font);
    int icon_w = stop->alerts > 0 ? ALERT_ICON_W + 4 : 0;
    int live_w = (stop->flags & STOP_LIVE) && !cancelled ? LIVE_W + 4 : 0;
    int destination_max = bounds.size.w * 5 / 8 - badge_w - minutes_w - 12 - icon_w - live_w;
    if (destination_w > destination_max) {
        destination_w = destination_max;
    }
    if (destination_w < 0) {
        destination_w = 0;
    }
    int gap = destination_w > 0 ? 6 : 0;
    int x = (bounds.size.w - (badge_w + 6 + destination_w + gap + live_w + minutes_w + icon_w)) / 2;
    int badge_y = (bounds.size.h - PREVIEW_BADGE_HEIGHT) / 2 + lean;
    int text_y = (bounds.size.h - 22) / 2 - 1 + lean;
    int minutes_x = x + badge_w + 6 + destination_w + gap + live_w;

    if (conn) {
        rows_badge_group(ctx, x, badge_y, PREVIEW_BADGE_HEIGHT - 4, PREVIEW_BADGE_HEIGHT, conn, &stop->badge, conn_max,
                         conn_max_w, text_color, stop->color);
    } else {
        badge_draw(ctx, &stop->badge, x, badge_y, PREVIEW_BADGE_HEIGHT, false);
    }
    graphics_context_set_text_color(ctx, text_color);
    if (destination_w > 0) {
        graphics_draw_text(ctx, stop->destination, font, GRect(x + badge_w + 6, text_y, destination_w, 22),
                           GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    }
    if (live_w) {
        glyph_live(ctx, minutes_x - live_w, (bounds.size.h - LIVE_H) / 2 + lean, text_color);
    }
    graphics_draw_text(ctx, minutes, bold, GRect(minutes_x, text_y, minutes_w + 4, 22),
                       GTextOverflowModeFill, GTextAlignmentLeft, NULL);
    if (stop->alerts > 0) {
        alerts_icon_draw(ctx, minutes_x + minutes_w + 4, (bounds.size.h - ALERT_ICON_H) / 2 + lean);
    }
}

static void draw_round(GContext *ctx, GRect bounds, const TransitStop *stop, const char *place,
                       const ConnectionBadges *conn, Scroller *scroller, bool highlighted, int lean) {
    GColor text_color = badge_readable_text(stop->color);

    graphics_context_set_fill_color(ctx, stop->color);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    graphics_context_set_stroke_color(ctx, GColorDarkGray);
    graphics_draw_line(ctx, GPoint(0, 0), GPoint(bounds.size.w, 0));

    if (highlighted) {
        draw_focused_cell(ctx, bounds, stop, place, conn, scroller, text_color);
    } else {
        draw_preview_cell(ctx, bounds, stop, conn, text_color, lean);
    }
}

#endif

int rows_height(bool selected) {
#ifdef PBL_ROUND
    return selected ? FOCUSED_CELL_HEIGHT : PBL_DISPLAY_HEIGHT * 2 / 9;
#else
    return ROW_HEIGHT;
#endif
}

void rows_draw(GContext *ctx, GRect bounds, const TransitStop *stop, const char *place, const ConnectionBadges *conn,
               Scroller *scroller, bool highlighted, bool above) {
    if (conn) {
        place = "";
    }
#ifdef PBL_ROUND
    draw_round(ctx, bounds, stop, place, conn, scroller, highlighted, above ? PREVIEW_LEAN : -PREVIEW_LEAN);
#else
    draw_rect(ctx, bounds, stop, place, conn, scroller, highlighted);
#endif
}


#define FOOTER_PAD 8
#define FOOTER_TEXT_H 18

int rows_footer_height(const char *text) {
    return text[0] ? FOOTER_PAD - 2 + FOOTER_TEXT_H + FOOTER_PAD + PBL_IF_ROUND_ELSE(16, 0) : 0;
}

static GRect footer_text_box(int width) {
#ifdef PBL_ROUND
    int w = width * 3 / 4;
#else
    int w = width - 2 * FOOTER_PAD;
#endif
    return GRect((width - w) / 2, FOOTER_PAD - 2, w, FOOTER_TEXT_H);
}

void rows_draw_footer(GContext *ctx, GRect bounds, const char *text, Scroller *scroller, bool highlighted) {
    GColor background = GColorBlack;
    GColor text_color = PBL_IF_COLOR_ELSE(GColorLightGray, GColorWhite);
#ifdef PBL_BW
    if (highlighted) {
        background = GColorWhite;
        text_color = GColorBlack;
    }
#endif
    graphics_context_set_fill_color(ctx, background);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    graphics_context_set_stroke_color(ctx, GColorDarkGray);
    graphics_draw_line(ctx, GPoint(0, 0), GPoint(bounds.size.w, 0));
#if !defined(PBL_BW) && !defined(PBL_ROUND)
    if (highlighted) {
        graphics_context_set_fill_color(ctx, GColorDarkGray);
        graphics_fill_rect(ctx, GRect(0, 0, ROW_SELECTION_BAR, bounds.size.h), 0, GCornerNone);
    }
#endif
    GRect box = footer_text_box(bounds.size.w);
    GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_14);
    graphics_context_set_text_color(ctx, text_color);
    if (scroller_fits(text, font, box.size.w)) {
        graphics_draw_text(ctx, text, font, box, GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    } else if (highlighted) {
        GRect wide = box;
        wide.size.w = 500;
        graphics_draw_text(ctx, scroller_text(scroller, text, font, box.size.w), font, wide,
                           GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        graphics_context_set_fill_color(ctx, background);
        int right = box.origin.x + box.size.w;
        graphics_fill_rect(ctx, GRect(right, 0, bounds.size.w - right, bounds.size.h), 0, GCornerNone);
    } else {
        graphics_draw_text(ctx, text, font, box, GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    }
}
