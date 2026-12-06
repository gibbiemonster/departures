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
#include "transit.h"
#include "scroller.h"
#include "connection.h"


void rows_init(void);

void rows_fill_stop(TransitStop *stop, const char *name, int minutes, const char *destination, int mode,
                    const Badge *badge, GColor color, GColor highlight_color, uint32_t info, int then);

#define ROW_PAD 8
#define ROW_SELECTION_BAR 4

#ifdef PBL_ROUND
#define FOCUSED_CELL_HEIGHT 118
#define PREVIEW_LEAN 5
#else
#define ROW_HEIGHT 76
#endif

int rows_height(bool selected);

void rows_draw(GContext *ctx, GRect bounds, const TransitStop *stop, const char *place, const ConnectionBadges *conn,
               Scroller *scroller, bool highlighted, bool above);

int rows_badge_group(GContext *ctx, int x, int y, int h1, int h2, const ConnectionBadges *conn, const Badge *leg2,
                     int max_leg1, int max_w, GColor ink, GColor background);

#define ROWS_ARROW_WIDTH(size) ((size) / 2 + 1)
void rows_draw_arrow(GContext *ctx, int x, int cy, int size, GColor ink);

GColor rows_quiet_ink(GColor ink);

int rows_footer_height(const char *text);
void rows_draw_footer(GContext *ctx, GRect bounds, const char *text, Scroller *scroller, bool highlighted);
