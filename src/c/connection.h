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


#define CONN_TIMES_TEXT_LEN 32

typedef struct {
    Badge badges[CONN_ROW_BADGES];
    uint8_t count;
    uint8_t more;
    uint8_t legs;
    char times[CONN_TIMES_TEXT_LEN];
} ConnectionBadges;

void connection_read_badges(ConnectionBadges *out, const uint8_t *data, int len, const char *times);

void connection_show(int row, const TransitStop *stop, const ConnectionBadges *badges);

void connection_received(DictionaryIterator *iter);

TransitStop *connection_leg_stop(int index);
