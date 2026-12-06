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

#include "pdc.h"


typedef struct {
    int size;
    int source;
} Fit;

static int16_t scale(int16_t value, const Fit *fit) {
    int32_t scaled = (int32_t)value * fit->size;
    return (int16_t)((scaled + (scaled >= 0 ? fit->source / 2 : -fit->source / 2)) / fit->source);
}

static bool fit_command(GDrawCommand *command, uint32_t index, void *context) {
    const Fit *fit = context;
    uint16_t points = gdraw_command_get_num_points(command);
    for (uint16_t i = 0; i < points; i++) {
        GPoint p = gdraw_command_get_point(command, i);
        gdraw_command_set_point(command, i, GPoint(scale(p.x, fit), scale(p.y, fit)));
    }
    if (gdraw_command_get_type(command) == GDrawCommandTypeCircle) {
        int16_t radius = scale(gdraw_command_get_radius(command), fit);
        gdraw_command_set_radius(command, radius > 0 ? radius : 1);
    }
    uint8_t width = gdraw_command_get_stroke_width(command);
    if (width > 0) {
        int scaled = scale(width, fit);
        gdraw_command_set_stroke_width(command, scaled > 0 ? scaled : 1);
    }
    return true;
}

GDrawCommandSequence *pdc_load(uint32_t resource_id, int size, uint32_t play_count) {
    GDrawCommandSequence *sequence = gdraw_command_sequence_create_with_resource(resource_id);
    if (!sequence) {
        return NULL;
    }
    GSize box = gdraw_command_sequence_get_bounds_size(sequence);
    Fit fit = { .size = size, .source = box.w > 0 ? box.w : size };
    uint32_t frames = fit.size == fit.source ? 0 : gdraw_command_sequence_get_num_frames(sequence);
    for (uint32_t i = 0; i < frames; i++) {
        GDrawCommandFrame *frame = gdraw_command_sequence_get_frame_by_index(sequence, i);
        gdraw_command_list_iterate(gdraw_command_frame_get_command_list(frame), fit_command, &fit);
    }
    gdraw_command_sequence_set_bounds_size(sequence, GSize(size, size));
    if (play_count > 0) {
        gdraw_command_sequence_set_play_count(sequence, play_count);
    }
    return sequence;
}

void pdc_draw(GContext *ctx, GDrawCommandSequence *sequence, int32_t elapsed, GPoint origin) {
    if (!sequence) {
        return;
    }
    GDrawCommandFrame *frame = elapsed <= 0
        ? gdraw_command_sequence_get_frame_by_index(sequence, 0)
        : gdraw_command_sequence_get_frame_by_elapsed(sequence, elapsed);
    if (!frame) {
        frame = gdraw_command_sequence_get_frame_by_index(sequence, gdraw_command_sequence_get_num_frames(sequence) - 1);
    }
    if (frame) {
        gdraw_command_frame_draw(ctx, sequence, frame, origin);
    }
}

void pdc_draw_rest(GContext *ctx, GDrawCommandSequence *sequence, GPoint origin) {
    pdc_draw(ctx, sequence, 0, origin);
}

