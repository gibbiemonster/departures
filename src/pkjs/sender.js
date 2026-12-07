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

var MAX_TRIES = 4;
var RETRY_DELAY_MS = 250;
var queue = [];
var sending = false;

function enqueue(message, list) {
    queue.push({ message: message, tries: 0, list: list });
    pump();
}

function pump() {
    if (sending || queue.length === 0) {
        return;
    }
    sending = true;
    var item = queue[0];
    Pebble.sendAppMessage(item.message,
        function () {
            queue.shift();
            sending = false;
            pump();
        },
        function (e) {
            item.tries++;
            console.log("AppMessage failed (try " + item.tries + "/" + MAX_TRIES + "): " + JSON.stringify(e));
            if (item.tries >= MAX_TRIES) {
                queue.shift();
            }
            sending = false;
            setTimeout(pump, RETRY_DELAY_MS);
        }
    );
}

function clearQueue(list) {
    queue = queue.filter(function (item, i) {
        return (i === 0 && sending) || item.list !== list;
    });
}

function sendList(items, countKey, indexKey, toMessage, empty) {
    if (items.length === 0) {
        empty[countKey] = 0;
        empty[indexKey] = 0;
        enqueue(empty);
        return;
    }
    items.forEach(function (item, i) {
        var message = toMessage(item);
        message[countKey] = items.length;
        message[indexKey] = i;
        enqueue(message);
    });
}

function stopMessage(stop) {
    var message = {
        "Stop_Name": stop.name, "Stop_Next_Time_Minutes": stop.time, "Stop_Destination": stop.destination,
        "Stop_Mode": stop.mode, "Stop_Badge_Text": stop.badgeText, "Stop_Badge_Shape": stop.badgeShape,
        "Stop_Badge_Color": stop.badgeColor, "Stop_Badge_TextColor": stop.badgeTextColor, "Stop_Color": stop.color,
        "Stop_Highlight": stop.highlight, "Stop_Place": stop.place, "Stop_Info": stop.info
    };
    if (typeof stop.then === "number") {
        message.Stop_Then = stop.then;
    }
    if (stop.connBadges) {
        message.Conn_Badges = stop.connBadges;
    }
    return message;
}

function sendReset() {
    enqueue({ "ResetStops": 1 }, "nearby");
}

function sendRefreshRequest() {
    enqueue({ "Do_Refresh": 1 });
}

function sendConfig(labels, favoriteCount, quickLaunch) {
    enqueue({
        "Config_Radius": labels.radius, "Config_Window": labels.window, "Config_Location": labels.location,
        "Config_Walk": labels.walk, "Config_Crowding": labels.crowding, "Fav_Count": favoriteCount,
        "Quick_Launch": quickLaunch
    });
}

function sendStops(stops, attribution) {
    stops.forEach(function (stop) { enqueue(stopMessage(stop), "nearby"); });
    enqueue({ "Attribution": attribution || "" }, "nearby");
    enqueue({ "RefreshMenu": 1 }, "nearby");
}

function sendError(message) {
    enqueue({ "Error": message }, "nearby");
}

function sendFavorites(stops, attribution, quickRow) {
    enqueue({ "Fav_Reset": 1 }, "favorites");
    stops.forEach(function (stop) {
        var message = stopMessage(stop);
        message.Stop_List = 1;
        enqueue(message, "favorites");
    });
    enqueue({ "Fav_Done": attribution || "", "Fav_Quick": quickRow }, "favorites");
}

function sendFavoritesError(message) {
    enqueue({ "Fav_Error": message }, "favorites");
}

function sendFavoriteResult(index, toggled) {
    var message = { "Fav_Result": toggled.result, "Fav_Index": index, "Fav_Count": toggled.count };
    if (toggled.flags.length > 0) {
        message.Fav_Flags = toggled.flags;
    }
    enqueue(message);
}

function sendConnectionDetail(row, detail) {
    enqueue({
        "Conn_Row": row, "Conn_Chips": detail.chips, "Conn_Legs": detail.legs, "Conn_Times": detail.times,
        "Conn_Names": detail.names, "Conn_Status": detail.status
    }, "connections");
}

function sendConnectionError(row, message) {
    enqueue({ "Conn_Row": row, "Conn_Status": message }, "connections");
}

function sendAlertsUpdate(alerts) {
    enqueue({ "Alerts_Update": 1, "Alert_Row_Counts": alerts.counts, "Alerts_Total": alerts.total }, "nearby");
}

function sendAlertList(list) {
    sendList(list, "Alert_Count", "Alert_Index", function (alert) {
        return { "Alert_Header": alert.header, "Alert_Scope": alert.scope, "Alert_Severity": alert.severity };
    }, { "Alert_Header": "", "Alert_Scope": "", "Alert_Severity": 0 });
}

function sendAlertBody(alert, index) {
    enqueue({
        "Alert_Index": index, "Alert_Body": alert ? alert.body : "This alert is no longer active.",
        "Alert_Until": alert ? alert.until : ""
    });
}

function sendTripStops(stops, vehicle) {
    sendList(stops, "Trip_Stop_Count", "Trip_Stop_Index", function (stop) {
        return { "Trip_Stop_Name": stop.name, "Trip_Stop_Minutes": stop.minutes, "Trip_Stop_Flags": stop.flags, "Trip_Vehicle": vehicle };
    }, { "Trip_Stop_Name": "", "Trip_Stop_Minutes": 0, "Trip_Stop_Flags": 0, "Trip_Vehicle": vehicle });
}

module.exports = {
    clearQueue: clearQueue,
    sendReset: sendReset,
    sendConfig: sendConfig,
    sendRefreshRequest: sendRefreshRequest,
    sendStops: sendStops,
    sendError: sendError,
    sendFavorites: sendFavorites,
    sendFavoritesError: sendFavoritesError,
    sendFavoriteResult: sendFavoriteResult,
    sendConnectionDetail: sendConnectionDetail,
    sendConnectionError: sendConnectionError,
    sendAlertsUpdate: sendAlertsUpdate,
    sendAlertList: sendAlertList,
    sendAlertBody: sendAlertBody,
    sendTripStops: sendTripStops
};
