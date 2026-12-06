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
#include "motion.h"


GDrawCommandSequence *pdc_load(uint32_t resource_id, int size, uint32_t play_count);

void pdc_draw(GContext *ctx, GDrawCommandSequence *sequence, int32_t elapsed, GPoint origin);

void pdc_draw_rest(GContext *ctx, GDrawCommandSequence *sequence, GPoint origin);

