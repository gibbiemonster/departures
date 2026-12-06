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

#pragma once

#include <pebble.h>
#include "protocol.auto.h"


void copy_string(char *dst, size_t size, const char *src);

int isqrt(int n);

int text_width(const char *text, GFont font);
int text_height(GFont font);

void minutes_text(char *buffer, size_t size, int minutes);

StatusBarLayer *ui_status_bar(Layer *root, GRect *list);

void draw_dotted_line(GContext *ctx, GPoint from, GPoint to);


typedef void (*ActionDone)(int action);

void actions_add(ActionMenuLevel *level, const char *label, int action);

void actions_open(ActionMenuLevel *root, GColor background, ActionDone done);

#ifdef PBL_ROUND
#define ROUND_HEADER_R 100
#define ROUND_HEADER_BOTTOM 76
#define ROUND_DISC_R 86

int round_u(int units);

int round_avail_width(int cy, int half_h);

void round_draw_header(GContext *ctx, GColor color);

typedef struct {
    GPoint dot;
    int text_x;
    int right;
} RoundRow;
RoundRow round_list_row(int i, int row_h);
#endif
