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

typedef struct {
    char text[BADGE_LEN + 1];
    uint8_t shape;
    GColor color;
    GColor text_color;
} Badge;

GColor badge_readable_text(GColor background);

Badge badge_on(const Badge *badge, GColor background);

int badge_width(const Badge *badge, int height, bool compact);
int badge_draw(GContext *ctx, const Badge *badge, int x, int y, int height, bool compact);
