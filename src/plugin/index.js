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

var transit = require("../common/transit");

var CATEGORY = "transit";
var SOURCES = [CATEGORY + "/nearby_departure", CATEGORY + "/favorite_departure"];
var VALID_MS = 60 * 1000;

var LOADERS = {
    nearby_departure: transit.data,
    favorite_departure: transit.favoritesData
};

function minutesText(minutes) {
    return minutes + "m";
}

function instanceFor(row, i) {
    return {
        instanceId: String(i),
        properties: {
            route: { shortText: { text: row.badgeText || row.name } },
            next_minutes: {
                numericValue: { value: row.time, unit: "min", min: 0 },
                shortText: { text: minutesText(row.time) }
            },
            destination: { shortText: { text: row.destination }, longText: { text: row.destination } },
            stop: { shortText: { text: row.place }, longText: { text: row.place } }
        }
    };
}

Pebble.registerSourceHandler(async function (request, respond) {
    var load = request.category === CATEGORY && LOADERS[request.item];
    if (!load) {
        respond.error("INVALID_REQUEST", "Unsupported transit source.");
        return;
    }
    try {
        var rows = await load();
        var limit = request.limit > 0 ? request.limit : rows.length;
        respond.data({
            validUntilMs: Date.now() + VALID_MS,
            instances: rows.slice(0, limit).map(instanceFor)
        });
    } catch (err) {
        console.error("Transit source error: " + err);
        if (String(err).indexOf("No location") === 0) {
            respond.error("PERMISSION_DENIED", "No location");
        } else {
            respond.error("PLUGIN_UNAVAILABLE", "Couldn't load departures.");
        }
    }
});

Pebble.registerActionHandler(async function (request, respond) {
    if (request.action !== "refresh") {
        console.error("Unsupported action: " + request.action);
        respond.error("INVALID_REQUEST", "Unsupported action.");
        return;
    }
    Pebble.refreshSources(SOURCES);
    respond.ok({ text: "Refreshing departures", refreshed: SOURCES });
});
