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

#include "ui.h"
#include "badge.h"

void copy_string(char *dst, size_t size, const char *src) {
    strncpy(dst, src ? src : "", size - 1);
    dst[size - 1] = '\0';
}

int isqrt(int n) {
    int r = 0;
    while ((r + 1) * (r + 1) <= n) {
        r++;
    }
    return r;
}

int text_width(const char *text, GFont font) {
    return graphics_text_layout_get_content_size(text, font, GRect(0, 0, 500, 60), GTextOverflowModeFill, GTextAlignmentLeft).w;
}

int text_height(GFont font) {
    return graphics_text_layout_get_content_size("Ag", font, GRect(0, 0, 100, 60), GTextOverflowModeFill, GTextAlignmentLeft).h;
}

void minutes_text(char *buffer, size_t size, int minutes) {
    if (minutes == NO_MINUTES) {
        snprintf(buffer, size, "--");
    } else if (minutes <= 0) {
        snprintf(buffer, size, "now");
    } else {
        snprintf(buffer, size, "%dm", minutes);
    }
}

StatusBarLayer *ui_status_bar(Layer *root, GRect *list) {
#ifdef PBL_ROUND
    return NULL;
#else
    StatusBarLayer *bar = status_bar_layer_create();
    status_bar_layer_set_colors(bar, GColorBlack, GColorWhite);
    layer_add_child(root, status_bar_layer_get_layer(bar));
    list->origin.y += STATUS_BAR_LAYER_HEIGHT;
    list->size.h -= STATUS_BAR_LAYER_HEIGHT;
    return bar;
#endif
}

void draw_dotted_line(GContext *ctx, GPoint from, GPoint to) {
    int dx = to.x - from.x;
    int dy = to.y - from.y;
    int length = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    int steps = length / 4;
    graphics_context_set_fill_color(ctx, GColorBlack);
    for (int i = 0; i <= steps; i++) {
        int x = steps ? from.x + dx * i / steps : from.x;
        int y = steps ? from.y + dy * i / steps : from.y;
        graphics_fill_rect(ctx, GRect(x - 1, y - 1, 2, 2), 0, GCornerNone);
    }
}


static int s_chosen;
static ActionDone s_done;

static void action_performed(ActionMenu *menu, const ActionMenuItem *item, void *context) {
    s_chosen = (int)(intptr_t)action_menu_item_get_action_data(item);
}

static void action_closed(ActionMenu *menu, const ActionMenuItem *performed, void *context) {
    action_menu_hierarchy_destroy(action_menu_get_root_level(menu), NULL, NULL);
    int chosen = s_chosen;
    ActionDone done = s_done;
    s_chosen = 0;
    s_done = NULL;
    if (done) {
        done(chosen);
    }
}

void actions_add(ActionMenuLevel *level, const char *label, int action) {
    action_menu_level_add_action(level, label, action_performed, (void *)(intptr_t)action);
}

void actions_open(ActionMenuLevel *root, GColor background, ActionDone done) {
    s_chosen = 0;
    s_done = done;
    ActionMenuConfig config = (ActionMenuConfig) {
        .root_level = root,
        .colors = { .background = background, .foreground = badge_readable_text(background) },
        .align = ActionMenuAlignCenter,
        .did_close = action_closed,
    };
    action_menu_open(&config);
}

#ifdef PBL_ROUND
int round_u(int units) {
    return (units * PBL_DISPLAY_WIDTH + 90) / 180;
}

int round_avail_width(int cy, int half_h) {
    int dy = abs(cy - PBL_DISPLAY_WIDTH / 2) + half_h;
    int r = round_u(ROUND_DISC_R);
    if (dy >= r) {
        return round_u(20);
    }
    return 2 * isqrt(r * r - dy * dy) - round_u(10);
}

void round_draw_header(GContext *ctx, GColor color) {
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_circle(ctx, GPoint(PBL_DISPLAY_WIDTH / 2, round_u(ROUND_HEADER_BOTTOM) - round_u(ROUND_HEADER_R)),
                         round_u(ROUND_HEADER_R));
}

RoundRow round_list_row(int i, int row_h) {
    int y = round_u(89) + i * row_h;
    int dy = y - PBL_DISPLAY_WIDTH / 2;
    int half = isqrt(round_u(ROUND_DISC_R) * round_u(ROUND_DISC_R) - dy * dy) - round_u(7);
    RoundRow row;
    row.dot = GPoint(PBL_DISPLAY_WIDTH / 2 - half + round_u(5), y);
    row.text_x = row.dot.x + round_u(9);
    row.right = PBL_DISPLAY_WIDTH / 2 + half;
    return row;
}
#endif
