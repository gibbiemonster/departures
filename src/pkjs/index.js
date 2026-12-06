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

var P = require("./protocol");
var api = require("./api");
var sender = require("./sender");
var transit = require("./transit");
var settings = require("./settings");
var alerts = require("./alerts");
var favorites = require("./favorites");

var CONFIG_URL = api.ROOT + "/config/";

function latestOnly() {
    var generation = 0;
    return function () {
        var mine = ++generation;
        return function () { return mine === generation; };
    };
}

var nearbyLoad = latestOnly();
var favoritesLoad = latestOnly();
var connectionLoad = latestOnly();

function load() {
    var current = nearbyLoad();
    sender.clearQueue("nearby");
    sender.sendReset();
    transit.data().then(function (rows) {
        if (!current()) return;
        if (rows.length === 0) {
            sender.sendError("No departures nearby");
            return;
        }
        sender.sendStops(rows, transit.attribution());
        transit.loadAlerts().then(function () {
            if (current()) sender.sendAlertsUpdate(alerts.summary());
        }).catch(function (err) {
            console.log("Alerts error: " + err);
        });
    }).catch(function (err) {
        if (!current()) return;
        console.log("Error: " + err);
        sender.sendError(String(err).indexOf("No location") === 0 ? "No location" : "Couldn't load");
    });
}

function loadFavorites() {
    var current = favoritesLoad();
    sender.clearQueue("favorites");
    transit.favoritesData().then(function (rows) {
        if (current()) sender.sendFavorites(rows, transit.favoritesAttribution());
    }).catch(function (err) {
        if (!current()) return;
        console.log("Favorites error: " + err);
        sender.sendFavoritesError("Couldn't load favorites");
    });
}

function loadConnection(row) {
    var current = connectionLoad();
    sender.clearQueue("connections");
    transit.connectionData(row).then(function (detail) {
        if (current()) sender.sendConnectionDetail(row, detail);
    }).catch(function (err) {
        if (!current()) return;
        console.log("Connection error: " + err);
        sender.sendConnectionError(row, "Couldn't load");
    });
}

function sendConfig() {
    sender.sendConfig(settings.labels(), favorites.count());
}

Pebble.addEventListener("ready", function () {
    sendConfig();
    load();
});

Pebble.addEventListener("appmessage", function (e) {
    var payload = e.payload;
    function has(key) {
        return payload.hasOwnProperty(key);
    }
    if (has("RequestTrip")) {
        transit.tripStops(payload.RequestTrip).then(function (trip) {
            sender.sendTripStops(trip.stops, trip.vehicle);
        }).catch(function (err) {
            console.log("Trip error: " + err);
            sender.sendTripStops([], "");
        });
    }
    if (has("RequestAlerts")) {
        sender.sendAlertList(alerts.list(payload.RequestAlerts));
    }
    if (has("RequestAlertBody")) {
        sender.sendAlertBody(alerts.at(payload.RequestAlertBody), payload.RequestAlertBody);
    }
    if (has("Alert_Dismiss")) {
        alerts.dismissAt(payload.Alert_Dismiss);
        sender.sendAlertsUpdate(alerts.summary());
    }
    if (has("RequestConnection")) {
        loadConnection(payload.RequestConnection);
    }
    if (has("RequestFavorites")) {
        loadFavorites();
    }
    if (has("Toggle_Favorite")) {
        sender.sendFavoriteResult(payload.Toggle_Favorite, transit.toggleFavorite(payload.Toggle_Favorite));
    }
    if (has("Cycle_Setting")) {
        settings.cycle(payload.Cycle_Setting);
        sendConfig();
    }
    if (has("Do_Refresh")) {
        load();
    }
});

Pebble.addEventListener("showConfiguration", function () {
    api.token().then(openConfig, function (err) {
        console.log("No API token for the settings page: " + err);
        openConfig(null);
    });
});

function openConfig(token) {
    var saved = favorites.all();
    var state = {
        settings: settings.pageValues(),
        options: settings.pageOptions(),
        api: { key: token },
        favorites: {
            max: P.MAX_FAVORITES,
            maxLegRoutes: P.MAX_LEG_ROUTES,
            count: saved.length,
            connections: saved.filter(favorites.isConnection),
            stopIds: saved.filter(function (e) { return !favorites.isConnection(e); }).map(function (f) { return f.stopId; })
        }
    };
    Pebble.openURL(CONFIG_URL + "#" + encodeURIComponent(JSON.stringify(state)));
}

function parseResponse(response) {
    if (!response || response === "CANCELLED") return null;
    try {
        return JSON.parse(response.charAt(0) === "{" ? response : decodeURIComponent(response));
    } catch (err) {
        console.log("Config page answer isn't JSON: " + err);
        return null;
    }
}

function applyPage(answer) {
    var rowsChanged = false;
    (Array.isArray(answer.remove) ? answer.remove : []).forEach(function (id) {
        if (favorites.removeConnection(String(id)) === favorites.REMOVED) rowsChanged = true;
    });
    if (answer.add && favorites.addConnection(answer.add).result === favorites.ADDED) {
        rowsChanged = true;
    }
    return { settings: settings.apply(answer.settings), rows: rowsChanged };
}

Pebble.addEventListener("webviewclosed", function (e) {
    var answer = parseResponse(e && e.response);
    if (!answer) return;
    var changed = applyPage(answer);
    if (!changed.settings && !changed.rows) return;
    sendConfig();
    if (changed.settings) sender.sendRefreshRequest();
});
