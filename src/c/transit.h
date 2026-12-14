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
#include "badge.h"

typedef struct {
    char name[12];
    int next_time_minutes;
    char destination[NAME_LEN + 1];
    uint8_t place;
    Badge badge;
    uint8_t alerts;
    uint8_t mode;
    uint8_t flags;
    uint8_t occupancy;
    int8_t delay;
    uint8_t walk;
    uint8_t then_minutes;
    GColor color;
    GColor highlight_color;
} TransitStop;

#define STOP_LIVE 1
#define STOP_CANCELLED 2
#define STOP_FAVORITE 4
#define STOP_NO_TRIPS 8
#define STOP_CONNECTION 16
#define STOP_SCHEDULED 32

#define STOP_CAPACITY(stop) ((stop)->occupancy > 0 ? (stop)->occupancy - 1 : 0)
#define STOP_SHOWS_CAPACITY(stop) ((stop)->occupancy > 0 && !((stop)->flags & STOP_CANCELLED))

void transit_init(void);
void transit_deinit(void);

void transit_reset(void);
void transit_add_stop(const TransitStop *stop, const char *place);
void transit_set_attribution(const char *text);
void transit_set_alerts(const uint8_t *counts, int len, int total);
void transit_show_rows(void);
void transit_show_error(const char *message);

void transit_request_refresh(void);

TransitStop *transit_stop_at(int index);

void transit_set_favorite_flags(const uint8_t *flags, int len);

bool transit_open_departure(const char *badge_text, const char *destination);

void transit_favorites_changed(void);
void transit_dismiss_hint(void);

void transit_update_glance(void);

void transit_pick_departure(const TransitStop *stop, int index);
void transit_retime_departure(const TransitStop *stop, int minutes_away);

void transit_phone_connection(bool connected);

typedef const TransitStop *(*StopAt)(int i);
int find_departure(StopAt at, int count, const char *badge_text, const char *destination);
