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


#define LIVE_W 11
#define LIVE_H 8
#define WALK_W 13
#define WALK_H 9
#define CAP_W 24
#define CAP_H 9

void glyph_live(GContext *ctx, int x, int y, GColor ink);

void glyph_walk(GContext *ctx, int x, int y, GColor ink);

void glyph_capacity(GContext *ctx, int x, int y, int filled, GColor ink);

#define DELAY_MIN_SHOWN 2

void glyph_delay_text(char *buffer, size_t size, int delay);

#define DELAY_BADGE_H 15
int glyph_delay_badge_width(const char *text);
void glyph_delay_badge(GContext *ctx, int left, int cy, const char *text);
