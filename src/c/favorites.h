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
#include "connection.h"


void favorites_show(void);
void favorites_show_entry(void);

int favorites_count(void);
void favorites_set_count(int count);

void favorites_begin(void);
void favorites_add_stop(const TransitStop *stop, const char *place, const ConnectionBadges *conn);
void favorites_done(const char *attribution, int quick_row);
void favorites_error(const char *message);

void favorites_toggled(int index, int result);

void favorites_phone_ready(void);
void favorites_phone_connection(bool connected);

TransitStop *favorites_stop_at(int row);
bool favorites_open_departure(const char *badge_text, const char *destination);
