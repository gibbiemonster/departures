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


#define MOTION_FRAME_MS 33
#define MOTION_ONE 1000

uint32_t motion_now_ms(void);

int motion_ease_out(int32_t elapsed, int32_t duration);

int motion_ease_out_back(int32_t elapsed, int32_t duration);

int motion_ease_in_out(int32_t elapsed, int32_t duration);

int motion_lerp(int a, int b, int t);

void motion_draw_burst(GContext *ctx, GRect bounds, GColor fill, int32_t elapsed, int32_t duration);
