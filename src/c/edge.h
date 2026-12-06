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


typedef void (*EdgeHandler)(void);

typedef struct EdgeClicks EdgeClicks;

EdgeClicks *edge_clicks_create(Window *window, MenuLayer *menu, EdgeHandler top, EdgeHandler bottom);
void edge_clicks_destroy(EdgeClicks *edge);

void edge_clicks_apply(EdgeClicks *edge);

void edge_clicks_update(EdgeClicks *edge, int row, int rows);
