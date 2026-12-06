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


bool phone_send(uint32_t key, int value);

typedef void (*PhoneSent)(void);
void phone_send_retrying(uint32_t key, int value, int tries, uint32_t delay_ms, PhoneSent sent);

bool phone_send_with_tick(uint32_t key, int value);

typedef struct {
    uint32_t key;
    int value;
    uint32_t every_ms;
    AppTimer *timer;
} PhonePoll;

void phone_poll_start(PhonePoll *poll);
void phone_poll_stop(PhonePoll *poll);
