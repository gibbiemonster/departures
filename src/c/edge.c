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

#include "edge.h"

struct EdgeClicks {
    Window *window;
    MenuLayer *menu;
    EdgeHandler top;
    EdgeHandler bottom;
    ClickConfigProvider menu_provider;
    void *menu_context;
    bool at_top;
    bool at_bottom;
    bool held_up;
    bool held_down;
    bool pending;
};

#define MAX_EDGES 2
static EdgeClicks *s_edges[MAX_EDGES];

static EdgeClicks *find(void *menu_context) {
    for (int i = 0; i < MAX_EDGES; i++) {
        if (s_edges[i] && s_edges[i]->menu_context == menu_context) {
            return s_edges[i];
        }
    }
    return NULL;
}

static void top_hold(ClickRecognizerRef recognizer, void *context) {
    EdgeClicks *edge = find(context);
    if (edge && edge->at_top && edge->top) {
        edge->top();
    }
}

static void bottom_hold(ClickRecognizerRef recognizer, void *context) {
    EdgeClicks *edge = find(context);
    if (edge && edge->at_bottom && edge->bottom) {
        edge->bottom();
    }
}

static void install(EdgeClicks *edge);

static void raw_down(ClickRecognizerRef recognizer, void *context) {
    EdgeClicks *edge = context;
    if (click_recognizer_get_button_id(recognizer) == BUTTON_ID_UP) {
        edge->held_up = true;
    } else {
        edge->held_down = true;
    }
}

static void raw_up(ClickRecognizerRef recognizer, void *context) {
    EdgeClicks *edge = context;
    if (click_recognizer_get_button_id(recognizer) == BUTTON_ID_UP) {
        edge->held_up = false;
    } else {
        edge->held_down = false;
    }
    if (edge->pending && !edge->held_up && !edge->held_down) {
        install(edge);
    }
}

static void config(void *context) {
    EdgeClicks *edge = context;
    edge->menu_provider(edge->menu_context);
    window_set_click_context(BUTTON_ID_UP, edge->menu_context);
    window_set_click_context(BUTTON_ID_DOWN, edge->menu_context);
    window_set_click_context(BUTTON_ID_SELECT, edge->menu_context);
    if (edge->at_top) {
        window_long_click_subscribe(BUTTON_ID_UP, 0, top_hold, NULL);
    }
    if (edge->at_bottom) {
        window_long_click_subscribe(BUTTON_ID_DOWN, 0, bottom_hold, NULL);
    }
    window_raw_click_subscribe(BUTTON_ID_UP, raw_down, raw_up, edge);
    window_raw_click_subscribe(BUTTON_ID_DOWN, raw_down, raw_up, edge);
}

static void install(EdgeClicks *edge) {
    edge->pending = false;
    edge->held_up = false;
    edge->held_down = false;
    window_set_click_config_provider_with_context(edge->window, config, edge);
}

EdgeClicks *edge_clicks_create(Window *window, MenuLayer *menu, EdgeHandler top, EdgeHandler bottom) {
    EdgeClicks *edge = calloc(1, sizeof(EdgeClicks));
    if (!edge) {
        return NULL;
    }
    edge->window = window;
    edge->menu = menu;
    edge->top = top;
    edge->bottom = bottom;
    for (int i = 0; i < MAX_EDGES; i++) {
        if (!s_edges[i]) {
            s_edges[i] = edge;
            break;
        }
    }
    return edge;
}

void edge_clicks_destroy(EdgeClicks *edge) {
    if (!edge) {
        return;
    }
    for (int i = 0; i < MAX_EDGES; i++) {
        if (s_edges[i] == edge) {
            s_edges[i] = NULL;
        }
    }
    free(edge);
}

void edge_clicks_apply(EdgeClicks *edge) {
    menu_layer_set_click_config_onto_window(edge->menu, edge->window);
    edge->menu_provider = window_get_click_config_provider(edge->window);
    edge->menu_context = window_get_click_config_context(edge->window);
    install(edge);
}

void edge_clicks_update(EdgeClicks *edge, int row, int rows) {
    bool top = rows > 0 && row == 0;
    bool bottom = rows > 0 && row == rows - 1;
    if (top == edge->at_top && bottom == edge->at_bottom) {
        return;
    }
    edge->at_top = top;
    edge->at_bottom = bottom;
    if (edge->menu_provider && window_get_click_config_provider(edge->window) == config) {
        if (edge->held_up || edge->held_down) {
            edge->pending = true;
        } else {
            install(edge);
        }
    }
}
