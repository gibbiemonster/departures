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

#include "phone.h"

#define POLL_RETRY_MS 1000

bool phone_send(uint32_t key, int value) {
    DictionaryIterator *iter;
    if (app_message_outbox_begin(&iter) != APP_MSG_OK) {
        return false;
    }
    dict_write_int32(iter, key, value);
    return app_message_outbox_send() == APP_MSG_OK;
}

typedef struct {
    uint32_t key;
    int value;
    int tries;
    uint32_t delay_ms;
    PhoneSent sent;
} Retry;

static void retry(void *data) {
    Retry *r = data;
    if (phone_send(r->key, r->value)) {
        if (r->sent) {
            r->sent();
        }
    } else if (r->tries-- > 0) {
        app_timer_register(r->delay_ms, retry, r);
        return;
    }
    free(r);
}

void phone_send_retrying(uint32_t key, int value, int tries, uint32_t delay_ms, PhoneSent sent) {
    Retry *r = malloc(sizeof(Retry));
    if (!r) {
        return;
    }
    *r = (Retry) { .key = key, .value = value, .tries = tries, .delay_ms = delay_ms, .sent = sent };
    retry(r);
}

bool phone_send_with_tick(uint32_t key, int value) {
    static const uint32_t tick[] = { 40 };
    if (!phone_send(key, value)) {
        vibes_double_pulse();
        return false;
    }
    vibes_enqueue_custom_pattern((VibePattern) { .durations = tick, .num_segments = 1 });
    return true;
}

static void poll(void *data) {
    PhonePoll *p = data;
    p->timer = app_timer_register(phone_send(p->key, p->value) ? p->every_ms : POLL_RETRY_MS, poll, p);
}

void phone_poll_start(PhonePoll *p) {
    phone_poll_stop(p);
    poll(p);
}

void phone_poll_stop(PhonePoll *p) {
    if (p->timer) {
        app_timer_cancel(p->timer);
        p->timer = NULL;
    }
}
