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

#include "notch.h"

#define NOTCH_RADIUS 6

static void notch_update(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    graphics_context_set_fill_color(ctx, *(GColor *)layer_get_data(layer));
    graphics_fill_circle(ctx, GPoint(bounds.size.w, bounds.size.h / 2), NOTCH_RADIUS);
}

Layer *notch_create(GRect window_bounds, GColor color) {
    Layer *layer = layer_create_with_data(GRect(window_bounds.size.w - NOTCH_RADIUS, window_bounds.size.h / 2 - NOTCH_RADIUS,
                                                NOTCH_RADIUS, 2 * NOTCH_RADIUS + 1), sizeof(GColor));
    *(GColor *)layer_get_data(layer) = color;
    layer_set_update_proc(layer, notch_update);
    return layer;
}

void notch_destroy(Layer *notch) {
    layer_destroy(notch);
}
