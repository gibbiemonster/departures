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

require("./errors");
require("./fetch");
var P = require("../common/protocol");
var api = require("../common/api");
var sender = require("./sender");
var transit = require("../common/transit");
var settings = require("../common/settings");
var alerts = require("../common/alerts");
var favorites = require("../common/favorites");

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

async function loadAlerts(current) {
    try {
        await transit.loadAlerts();
        if (current()) sender.sendAlertsUpdate(alerts.summary());
    } catch (err) {
        console.log("Alerts error: " + err);
    }
}

async function load() {
    var current = nearbyLoad();
    sender.clearQueue("nearby");
    sender.sendReset();
    try {
        var rows = await transit.data();
        if (!current()) return;
        if (rows.length === 0) {
            sender.sendError("No departures nearby");
            return;
        }
        sender.sendStops(rows, transit.attribution());
        loadAlerts(current);
    } catch (err) {
        if (!current()) return;
        console.log("Error: " + err);
        sender.sendError(String(err).indexOf("No location") === 0 ? "No location" : "Couldn't load");
    }
}

async function loadFavorites() {
    var current = favoritesLoad();
    sender.clearQueue("favorites");
    try {
        var rows = await transit.favoritesData();
        if (current()) sender.sendFavorites(rows, transit.favoritesAttribution(), transit.quickLaunchRow());
    } catch (err) {
        if (!current()) return;
        console.log("Favorites error: " + err);
        sender.sendFavoritesError("Couldn't load favorites");
    }
}

async function loadConnection(row) {
    var current = connectionLoad();
    sender.clearQueue("connections");
    try {
        var detail = await transit.connectionData(row);
        if (current()) sender.sendConnectionDetail(row, detail);
    } catch (err) {
        if (!current()) return;
        console.log("Connection error: " + err);
        sender.sendConnectionError(row, "Couldn't load");
    }
}

async function loadTrip(index) {
    try {
        var trip = await transit.tripStops(index);
        sender.sendTripStops(trip.stops, trip.vehicle);
    } catch (err) {
        console.log("Trip error: " + err);
        sender.sendTripStops([], "");
    }
}

function sendConfig() {
    sender.sendConfig(settings.labels(), favorites.count(), settings.quickLaunch().mode);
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
        loadTrip(payload.RequestTrip);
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

Pebble.addEventListener("showConfiguration", async function () {
    try {
        openConfig(await api.token());
    } catch (err) {
        console.log("No API token for the settings page: " + err);
        openConfig(null);
    }
});

function openConfig(token) {
    var saved = favorites.all();
    var state = {
        settings: settings.pageValues(),
        options: settings.pageOptions(),
        api: { key: token },
        quickLaunch: pageQuickLaunch(saved),
        favorites: {
            max: P.MAX_FAVORITES,
            maxLegRoutes: P.MAX_LEG_ROUTES,
            maxLegs: P.MAX_LEGS,
            count: saved.length,
            entries: saved,
            connections: saved.filter(favorites.isConnection),
            stopIds: saved.filter(function (e) { return !favorites.isConnection(e); }).map(function (f) { return f.stopId; })
        }
    };
    Pebble.openURL(CONFIG_URL + "#" + encodeURIComponent(JSON.stringify(state)));
}

var QUICK_LAUNCH_NAMES = {};
QUICK_LAUNCH_NAMES[P.QUICK_LAUNCH_FAVORITES] = "favorites";
QUICK_LAUNCH_NAMES[P.QUICK_LAUNCH_NEARBY] = "nearby";
QUICK_LAUNCH_NAMES[P.QUICK_LAUNCH_ENTRY] = "entry";

function pageQuickLaunch(saved) {
    var quick = settings.quickLaunch();
    if (quick.mode !== P.QUICK_LAUNCH_ENTRY) return { mode: QUICK_LAUNCH_NAMES[quick.mode] };
    var row = favorites.rowOf(saved, quick.key);
    return row < 0 ? { mode: "favorites" } : { mode: "entry", entry: saved[row] };
}

function applyQuickLaunch(answer) {
    if (!answer) return false;
    if (answer.mode === "nearby") return settings.setQuickLaunch({ mode: P.QUICK_LAUNCH_NEARBY, key: null });
    if (answer.mode === "favorites") return settings.setQuickLaunch({ mode: P.QUICK_LAUNCH_FAVORITES, key: null });
    if (answer.mode !== "entry" || !favorites.validEntry(answer.entry)) return false;
    return settings.setQuickLaunch({ mode: P.QUICK_LAUNCH_ENTRY, key: favorites.identity(answer.entry) });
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

function listOf(value) {
    return Array.isArray(value) ? value : [];
}

function applyPage(answer) {
    var rowsChanged = false;
    var starsChanged = false;
    listOf(answer.remove).forEach(function (id) {
        if (favorites.removeConnection(String(id)) === favorites.REMOVED) rowsChanged = true;
    });
    listOf(answer.removeFavorites).forEach(function (entity) {
        if (favorites.removeFavorite(entity) === favorites.REMOVED) starsChanged = true;
    });
    listOf(answer.additions).concat(answer.add || []).forEach(function (entry) {
        if (favorites.isConnection(entry)) {
            if (favorites.addConnection(entry).result === favorites.ADDED) rowsChanged = true;
        } else if (favorites.addFavorite(entry) === favorites.ADDED) {
            starsChanged = true;
        }
    });
    if (favorites.reorder(listOf(answer.order))) rowsChanged = true;
    return {
        settings: settings.apply(answer.settings),
        quickLaunch: applyQuickLaunch(answer.quickLaunch),
        rows: rowsChanged || starsChanged,
        stars: starsChanged
    };
}

Pebble.addEventListener("webviewclosed", function (e) {
    var answer = parseResponse(e && e.response);
    if (!answer) return;
    var changed = applyPage(answer);
    if (!changed.settings && !changed.rows && !changed.quickLaunch) return;
    sendConfig();
    if (changed.settings || changed.stars) sender.sendRefreshRequest();
});
