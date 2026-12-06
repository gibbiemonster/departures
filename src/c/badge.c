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

#include "badge.h"
#include "ui.h"

GColor badge_readable_text(GColor background) {
    int brightness = (background.r * 30 + background.g * 59 + background.b * 11) / 3;
    return brightness >= 50 ? GColorBlack : GColorWhite;
}

static GFont badge_font(const Badge *badge, bool compact) {
    size_t len = strlen(badge->text);
    bool boxy = badge->shape == BADGE_SHAPE_ROUNDED_RECT || badge->shape == BADGE_SHAPE_RECT || badge->shape == BADGE_SHAPE_NONE;
    return fonts_get_system_font((!compact && (boxy || len <= 2)) ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD);
}

Badge badge_on(const Badge *badge, GColor background) {
    Badge out = *badge;
#ifdef PBL_BW
    out.color = badge_readable_text(background);
    out.text_color = background;
#else
    if (gcolor_equal(out.color, background)) {
        out.color = badge_readable_text(background);
        out.text_color = background;
    }
#endif
    return out;
}

int badge_width(const Badge *badge, int height, bool compact) {
    switch (badge->shape) {
        case BADGE_SHAPE_CIRCLE:
        case BADGE_SHAPE_DIAMOND:
            return height;
        case BADGE_SHAPE_ROUNDED_RECT:
        case BADGE_SHAPE_RECT: {
            int w = text_width(badge->text, badge_font(badge, compact)) + 12;
            return w < height ? height : w;
        }
        default:
            return text_width(badge->text, badge_font(badge, compact));
    }
}

static void fill_shape(GContext *ctx, uint8_t shape, GRect r, GColor color) {
    graphics_context_set_fill_color(ctx, color);
    switch (shape) {
        case BADGE_SHAPE_CIRCLE:
            graphics_fill_circle(ctx, GPoint(r.origin.x + r.size.w / 2, r.origin.y + r.size.h / 2), r.size.w / 2);
            break;
        case BADGE_SHAPE_DIAMOND: {
            GPoint points[4] = {
                GPoint(r.origin.x + r.size.w / 2, r.origin.y),
                GPoint(r.origin.x + r.size.w, r.origin.y + r.size.h / 2),
                GPoint(r.origin.x + r.size.w / 2, r.origin.y + r.size.h),
                GPoint(r.origin.x, r.origin.y + r.size.h / 2),
            };
            GPathInfo info = { .num_points = 4, .points = points };
            GPath *path = gpath_create(&info);
            if (path) {
                gpath_draw_filled(ctx, path);
                gpath_destroy(path);
            }
            break;
        }
        case BADGE_SHAPE_ROUNDED_RECT:
            graphics_fill_rect(ctx, r, r.size.h < 12 ? 2 : 6, GCornersAll);
            break;
        default:
            graphics_fill_rect(ctx, r, 0, GCornerNone);
            break;
    }
}

int badge_draw(GContext *ctx, const Badge *badge, int x, int y, int height, bool compact) {
    int width = badge_width(badge, height, compact);

    if (badge->shape != BADGE_SHAPE_NONE) {
        fill_shape(ctx, badge->shape, GRect(x, y, width, height), badge->color);
    }

    GFont font = badge_font(badge, compact);
    bool small = font == fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
    int cap_height = small ? 9 : 11;
    int cap_top = small ? 5 : 7;
    int text_y = y + (height - cap_height + 1) / 2 - cap_top;
    graphics_context_set_text_color(ctx, badge->text_color);
    graphics_draw_text(ctx, badge->text, font, GRect(x + 1, text_y, width, cap_top + cap_height + 8),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    return width;
}
