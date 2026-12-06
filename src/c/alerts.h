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

#define ALERT_ICON_W 16
#define ALERT_ICON_H 15

void alerts_icon_draw(GContext *ctx, int x, int y);

void alerts_show(int scope);

void alerts_list_item(int index, int count, const char *header, const char *scope, int severity);
void alerts_body(int index, const char *body, const char *until);
