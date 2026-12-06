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

#include "glyphs.h"
#include "ui.h"

static void draw_mask(GContext *ctx, int x, int y, const uint16_t *rows, int width, int height, GColor ink) {
    graphics_context_set_fill_color(ctx, ink);
    for (int row = 0; row < height; row++) {
        int col = 0;
        while (col < width) {
            if (!(rows[row] & (1 << (width - 1 - col)))) {
                col++;
                continue;
            }
            int start = col;
            while (col < width && (rows[row] & (1 << (width - 1 - col)))) {
                col++;
            }
            graphics_fill_rect(ctx, GRect(x + start, y + row, col - start, 1), 0, GCornerNone);
        }
    }
}

static const uint16_t WAVES[LIVE_H] = {
    0x1FC,
    0x306,
    0x603,
    0x0F8,
    0x18C,
    0x000,
    0x070,
    0x070,
};

void glyph_live(GContext *ctx, int x, int y, GColor ink) {
    draw_mask(ctx, x, y, WAVES, LIVE_W, LIVE_H, ink);
}

static const uint16_t SHOE[WALK_H] = {
    0x1E00,
    0x1E00,
    0x1E40,
    0x1F60,
    0x1FBC,
    0x1FFE,
    0x1FFF,
    0x0000,
    0x1FFF,
};

void glyph_walk(GContext *ctx, int x, int y, GColor ink) {
    draw_mask(ctx, x, y, SHOE, WALK_W, WALK_H, ink);
}

void glyph_capacity(GContext *ctx, int x, int y, int filled, GColor ink) {
    graphics_context_set_stroke_color(ctx, ink);
    graphics_context_set_fill_color(ctx, ink);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_round_rect(ctx, GRect(x, y, CAP_W, CAP_H), 2);
    for (int i = 0; i < 3; i++) {
        if (i < filled) {
            graphics_fill_rect(ctx, GRect(x + 2 + i * 7, y + 2, 6, CAP_H - 4), 0, GCornerNone);
        }
    }
    if (filled == 0) {
        for (int row = 0; row < CAP_H - 4; row++) {
            for (int col = 0; col < 6; col++) {
                if ((row + col) % 2 == 0) {
                    graphics_fill_rect(ctx, GRect(x + 2 + col, y + 2 + row, 1, 1), 0, GCornerNone);
                }
            }
        }
    }
}

void glyph_delay_text(char *buffer, size_t size, int delay) {
    if (delay >= DELAY_MIN_SHOWN) {
        snprintf(buffer, size, "+%d", delay);
    } else if (delay <= -DELAY_MIN_SHOWN) {
        snprintf(buffer, size, "%d", delay);
    } else {
        buffer[0] = '\0';
    }
}

#define DELAY_BADGE_PAD 3

int glyph_delay_badge_width(const char *text) {
    return text_width(text, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD)) + 2 * DELAY_BADGE_PAD + 1;
}

void glyph_delay_badge(GContext *ctx, int left, int cy, const char *text) {
    int w = glyph_delay_badge_width(text);
    GRect box = GRect(left, cy - DELAY_BADGE_H / 2, w, DELAY_BADGE_H);
    graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorRed, GColorBlack));
    graphics_fill_rect(ctx, box, 3, GCornersAll);
#ifdef PBL_BW
    graphics_context_set_stroke_color(ctx, GColorWhite);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_round_rect(ctx, box, 3);
#endif
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, text, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), GRect(left, cy - 9, w, 18),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}
