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

#include "quick_launch.h"
#include "favorites.h"
#include "protocol.auto.h"

#define PERSIST_KEY_MODE 2

void quick_launch_open(void) {
    switch (persist_read_int(PERSIST_KEY_MODE)) {
        case QUICK_LAUNCH_NEARBY:
            break;
        case QUICK_LAUNCH_ENTRY:
            favorites_show_entry();
            break;
        default:
            favorites_show();
            break;
    }
}

void quick_launch_set_mode(int mode) {
    if (persist_read_int(PERSIST_KEY_MODE) != mode) {
        persist_write_int(PERSIST_KEY_MODE, mode);
    }
}
