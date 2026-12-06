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

#include "motion.h"
#include "ui.h"

uint32_t motion_now_ms(void) {
    static bool s_started;
    static uint32_t s_last;
    static uint16_t s_lag;
    time_t seconds;
    uint16_t millis;
    time_ms(&seconds, &millis);
    uint32_t base = (uint32_t)seconds * 1000 + millis;
    uint32_t now = base + (millis < s_lag ? 1000 : 0);
    if (s_started && (int32_t)(now - s_last) < -500) {
        s_lag = millis + 1;
        now = base + 1000;
    }
    if (s_started && (int32_t)(now - s_last) < 0) {
        now = s_last;
    }
    s_started = true;
    s_last = now;
    return now;
}

static int32_t remaining(int32_t elapsed, int32_t duration) {
    if (elapsed <= 0) {
        return -MOTION_ONE;
    }
    if (elapsed >= duration) {
        return 0;
    }
    return elapsed * MOTION_ONE / duration - MOTION_ONE;
}

int motion_ease_out(int32_t elapsed, int32_t duration) {
    int32_t u = remaining(elapsed, duration);
    return MOTION_ONE + u * u / MOTION_ONE * u / MOTION_ONE;
}

int motion_ease_out_back(int32_t elapsed, int32_t duration) {
    int32_t u = remaining(elapsed, duration);
    int32_t u2 = u * u / MOTION_ONE;
    return MOTION_ONE + 2 * u2 * u / MOTION_ONE + u2;
}

int motion_ease_in_out(int32_t elapsed, int32_t duration) {
    if (elapsed <= 0) {
        return 0;
    }
    if (elapsed >= duration) {
        return MOTION_ONE;
    }
    int32_t t = elapsed * MOTION_ONE / duration;
    if (t < MOTION_ONE / 2) {
        return 4 * (t * t / MOTION_ONE) * t / MOTION_ONE;
    }
    int32_t u = 2 * t - 2 * MOTION_ONE;
    return MOTION_ONE + u * u / MOTION_ONE * u / MOTION_ONE / 2;
}

int motion_lerp(int a, int b, int t) {
    return a + (b - a) * t / MOTION_ONE;
}

void motion_draw_burst(GContext *ctx, GRect bounds, GColor fill, int32_t elapsed, int32_t duration) {
    graphics_context_set_fill_color(ctx, fill);
    if (elapsed >= duration) {
        graphics_fill_rect(ctx, bounds, 0, GCornerNone);
        return;
    }
    int full = isqrt(bounds.size.w * bounds.size.w + bounds.size.h * bounds.size.h) / 2 + 2;
    graphics_fill_circle(ctx, grect_center_point(&bounds), full * motion_ease_out(elapsed, duration) / MOTION_ONE);
}
