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
#include "badge.h"


void reminder_init(void);

bool reminder_schedule(const Badge *badge, GColor color, const char *destination, const char *stop_name, int seconds, int lead, int walk);

int reminder_lead_for(const Badge *badge, const char *destination, bool *leave);

void reminder_retime(const Badge *badge, const char *destination, int minutes_away);

void reminder_cancel(void);

void reminder_stops_loaded(void);
