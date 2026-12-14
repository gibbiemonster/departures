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

#include <pebble.h>
#include "transit.h"
#include "detail.h"
#include "settings.h"
#include "alerts.h"
#include "reminder.h"
#include "favorites.h"
#include "rows.h"
#include "connection.h"
#include "quick_launch.h"
#include "ui.h"

static bool has(DictionaryIterator *iter, uint32_t key) {
    return dict_find(iter, key) != NULL;
}

static const char *string_at(DictionaryIterator *iter, uint32_t key) {
    Tuple *t = dict_find(iter, key);
    return t ? t->value->cstring : "";
}

static int32_t int_at(DictionaryIterator *iter, uint32_t key, int32_t fallback) {
    Tuple *t = dict_find(iter, key);
    return t ? t->value->int32 : fallback;
}

static const uint8_t *bytes_at(DictionaryIterator *iter, uint32_t key, int *len) {
    Tuple *t = dict_find(iter, key);
    *len = t ? t->length : 0;
    return t ? t->value->data : NULL;
}

static void stop_received(DictionaryIterator *iter) {
    if (!has(iter, MESSAGE_KEY_Stop_Name) || !has(iter, MESSAGE_KEY_Stop_Next_Time_Minutes) ||
        !has(iter, MESSAGE_KEY_Stop_Destination) || !has(iter, MESSAGE_KEY_Stop_Color) ||
        !has(iter, MESSAGE_KEY_Stop_Highlight)) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Stop message is missing fields");
        return;
    }
    const char *name = string_at(iter, MESSAGE_KEY_Stop_Name);
    GColor color = GColorFromHEX(int_at(iter, MESSAGE_KEY_Stop_Color, 0));
    Badge badge;
    copy_string(badge.text, sizeof(badge.text), has(iter, MESSAGE_KEY_Stop_Badge_Text) ? string_at(iter, MESSAGE_KEY_Stop_Badge_Text) : name);
    badge.shape = int_at(iter, MESSAGE_KEY_Stop_Badge_Shape, BADGE_SHAPE_NONE);
    badge.color = has(iter, MESSAGE_KEY_Stop_Badge_Color) ? GColorFromHEX(int_at(iter, MESSAGE_KEY_Stop_Badge_Color, 0)) : color;
    badge.text_color = GColorFromHEX(int_at(iter, MESSAGE_KEY_Stop_Badge_TextColor, 0x000000));

    TransitStop stop;
    Tuple *info = dict_find(iter, MESSAGE_KEY_Stop_Info);
    rows_fill_stop(&stop, name, int_at(iter, MESSAGE_KEY_Stop_Next_Time_Minutes, 0), string_at(iter, MESSAGE_KEY_Stop_Destination),
                   int_at(iter, MESSAGE_KEY_Stop_Mode, MODE_UNKNOWN), &badge, color,
                   GColorFromHEX(int_at(iter, MESSAGE_KEY_Stop_Highlight, 0)), info ? info->value->uint32 : 0,
                   int_at(iter, MESSAGE_KEY_Stop_Then, -1));
    const char *place = string_at(iter, MESSAGE_KEY_Stop_Place);
    if (!has(iter, MESSAGE_KEY_Stop_List)) {
        transit_add_stop(&stop, place);
    } else if (stop.flags & STOP_CONNECTION) {
        int len;
        const uint8_t *data = bytes_at(iter, MESSAGE_KEY_Conn_Badges, &len);
        ConnectionBadges badges;
        connection_read_badges(&badges, data, len, place);
        favorites_add_stop(&stop, "", &badges);
    } else {
        favorites_add_stop(&stop, place, NULL);
    }
}

static void inbox_received(DictionaryIterator *iter, void *context) {
    int len;
    const uint8_t *data;

    if (has(iter, MESSAGE_KEY_Fav_Count)) {
        favorites_set_count(int_at(iter, MESSAGE_KEY_Fav_Count, 0));
    }

    if (has(iter, MESSAGE_KEY_RefreshMenu)) {
        transit_show_rows();
    } else if (has(iter, MESSAGE_KEY_ResetStops)) {
        transit_reset();
    } else if (has(iter, MESSAGE_KEY_Do_Refresh)) {
        transit_request_refresh();
    } else if (has(iter, MESSAGE_KEY_Conn_Row)) {
        connection_received(iter);
    } else if (has(iter, MESSAGE_KEY_Fav_Result)) {
        data = bytes_at(iter, MESSAGE_KEY_Fav_Flags, &len);
        transit_set_favorite_flags(data, len);
        favorites_toggled(int_at(iter, MESSAGE_KEY_Fav_Index, -1), int_at(iter, MESSAGE_KEY_Fav_Result, FAV_RESULT_UNKNOWN));
    } else if (has(iter, MESSAGE_KEY_Fav_Reset)) {
        favorites_begin();
    } else if (has(iter, MESSAGE_KEY_Fav_Done)) {
        favorites_done(string_at(iter, MESSAGE_KEY_Fav_Done), int_at(iter, MESSAGE_KEY_Fav_Quick, -1));
    } else if (has(iter, MESSAGE_KEY_Fav_Error)) {
        favorites_error(string_at(iter, MESSAGE_KEY_Fav_Error));
    } else if (has(iter, MESSAGE_KEY_Alerts_Update)) {
        data = bytes_at(iter, MESSAGE_KEY_Alert_Row_Counts, &len);
        transit_set_alerts(data, len, int_at(iter, MESSAGE_KEY_Alerts_Total, 0));
    } else if (has(iter, MESSAGE_KEY_Alert_Body) && has(iter, MESSAGE_KEY_Alert_Index)) {
        alerts_body(int_at(iter, MESSAGE_KEY_Alert_Index, 0), string_at(iter, MESSAGE_KEY_Alert_Body),
                    string_at(iter, MESSAGE_KEY_Alert_Until));
    } else if (has(iter, MESSAGE_KEY_Alert_Count) && has(iter, MESSAGE_KEY_Alert_Index)) {
        alerts_list_item(int_at(iter, MESSAGE_KEY_Alert_Index, 0), int_at(iter, MESSAGE_KEY_Alert_Count, 0),
                         string_at(iter, MESSAGE_KEY_Alert_Header), string_at(iter, MESSAGE_KEY_Alert_Scope),
                         int_at(iter, MESSAGE_KEY_Alert_Severity, 0));
    } else if (has(iter, MESSAGE_KEY_Config_Radius)) {
        settings_set_labels(string_at(iter, MESSAGE_KEY_Config_Radius), string_at(iter, MESSAGE_KEY_Config_Window),
                            string_at(iter, MESSAGE_KEY_Config_Location), string_at(iter, MESSAGE_KEY_Config_Walk),
                            string_at(iter, MESSAGE_KEY_Config_Crowding));
        if (has(iter, MESSAGE_KEY_Quick_Launch)) {
            quick_launch_set_mode(int_at(iter, MESSAGE_KEY_Quick_Launch, QUICK_LAUNCH_FAVORITES));
        }
        favorites_phone_ready();
    } else if (has(iter, MESSAGE_KEY_Attribution)) {
        transit_set_attribution(string_at(iter, MESSAGE_KEY_Attribution));
    } else if (has(iter, MESSAGE_KEY_Error)) {
        transit_show_error(string_at(iter, MESSAGE_KEY_Error));
    } else if (has(iter, MESSAGE_KEY_Trip_Stop_Count)) {
        if (has(iter, MESSAGE_KEY_Trip_Stop_Index) && has(iter, MESSAGE_KEY_Trip_Stop_Name)) {
            detail_trip_stop(int_at(iter, MESSAGE_KEY_Trip_Stop_Index, 0), int_at(iter, MESSAGE_KEY_Trip_Stop_Count, 0),
                             string_at(iter, MESSAGE_KEY_Trip_Stop_Name), int_at(iter, MESSAGE_KEY_Trip_Stop_Minutes, 0),
                             int_at(iter, MESSAGE_KEY_Trip_Stop_Flags, 0), string_at(iter, MESSAGE_KEY_Trip_Vehicle));
        }
    } else {
        stop_received(iter);
    }
}

static void outbox_failed(DictionaryIterator *iter, AppMessageResult reason, void *context) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Outbox send failed: %d", (int)reason);
}

static void phone_connection(bool connected) {
    transit_phone_connection(connected);
    favorites_phone_connection(connected);
}

static void init(void) {
    app_message_register_inbox_received(inbox_received);
    app_message_register_outbox_failed(outbox_failed);
    app_message_open(512, 64);
    transit_init();
    if (launch_reason() == APP_LAUNCH_QUICK_LAUNCH) {
        quick_launch_open();
    }
    connection_service_subscribe((ConnectionHandlers) { .pebble_app_connection_handler = phone_connection });
    if (!connection_service_peek_pebble_app_connection()) {
        phone_connection(false);
    }
    reminder_init();
}

static void deinit(void) {
    connection_service_unsubscribe();
    transit_update_glance();
    transit_deinit();
    app_message_deregister_callbacks();
}

int main(void) {
    init();
    app_event_loop();
    deinit();
}
