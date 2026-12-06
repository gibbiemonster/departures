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

#include "scroller.h"
#include "ui.h"

#define STEP_MS 150
#define START_STEPS 7
#define END_STEPS 7

struct Scroller {
    AppTimer *timer;
    int step;
    int longest;
    ScrollerRedraw redraw;
    void *context;
};

static void step_callback(void *data) {
    Scroller *scroller = data;
    scroller->timer = NULL;
    if (scroller->longest == 0) {
        return;
    }
    scroller->step++;
    if (scroller->step >= START_STEPS + scroller->longest + END_STEPS) {
        scroller->step = 0;
    }
    scroller->redraw(scroller->context);
    scroller->timer = app_timer_register(STEP_MS, step_callback, scroller);
}

Scroller *scroller_create(ScrollerRedraw redraw, void *context) {
    Scroller *scroller = malloc(sizeof(Scroller));
    if (scroller) {
        scroller->timer = NULL;
        scroller->step = 0;
        scroller->longest = 0;
        scroller->redraw = redraw;
        scroller->context = context;
    }
    return scroller;
}

void scroller_destroy(Scroller *scroller) {
    if (!scroller) {
        return;
    }
    if (scroller->timer) {
        app_timer_cancel(scroller->timer);
    }
    free(scroller);
}

void scroller_restart(Scroller *scroller) {
    if (!scroller) {
        return;
    }
    scroller->step = 0;
    scroller->longest = 0;
    if (scroller->timer) {
        app_timer_cancel(scroller->timer);
    }
    scroller->timer = app_timer_register(STEP_MS, step_callback, scroller);
}

static const char *skip(const char *text, int offset) {
    const char *p = text + offset;
    while (*p && ((unsigned char)*p & 0xC0) == 0x80) {
        p++;
    }
    return p;
}

static int overflow_chars(const char *text, GFont font, int width) {
    if (text_width(text, font) <= width) {
        return 0;
    }
    int low = 1;
    int high = (int)strlen(text);
    while (low < high) {
        int middle = (low + high) / 2;
        if (text_width(skip(text, middle), font) <= width) {
            high = middle;
        } else {
            low = middle + 1;
        }
    }
    return low;
}

bool scroller_fits(const char *text, GFont font, int width) {
    return text_width(text, font) <= width;
}

const char *scroller_text(Scroller *scroller, const char *text, GFont font, int width) {
    int overflow = overflow_chars(text, font, width);
    if (overflow == 0) {
        return text;
    }
    if (overflow > scroller->longest) {
        scroller->longest = overflow;
    }
    int offset = scroller->step - START_STEPS;
    if (offset < 0) {
        offset = 0;
    } else if (offset > overflow) {
        offset = overflow;
    }
    return skip(text, offset);
}
