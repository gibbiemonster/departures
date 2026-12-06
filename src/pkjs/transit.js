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

var Promise = require("bluebird");
var P = require("./protocol");
var api = require("./api");
var colors = require("./colors");
var settings = require("./settings");
var alerts = require("./alerts");
var favorites = require("./favorites");
var connections = require("./connections");

var headsignOf = connections.headsignOf;
var directionOf = connections.directionOf;
var isCancelled = connections.isCancelled;

var nearby = { trips: [], entities: [], credits: [] };
var favs = { trips: [], entities: [], credits: [], saved: [], legTrips: [], legEntities: [] };

var MAX_CREDITS = 4;
var NEARBY_STOPS = 10;
var NEARBY_DEPARTURES = 10;
var FAVORITE_DEPARTURES = 40;
var CONNECTION_VISITS = 50;
var LEG2_EXTRA_MINUTES = 90;
var END_EXTRA_MINUTES = 150;
var MAX_WINDOW_MINUTES = 360;
var VISIT_BATCH = 4;
var ALERT_BATCH = 6;
var WALK_METERS_PER_MINUTE = 80;
var WALK_DETOUR = 1.3;

var NEARBY_QUERY = "query Nearby($lat: Float!, $lon: Float!, $radius: Int!) {" +
    " nearbyStops(lat: $lat, lon: $lon, radius: $radius, limit: " + NEARBY_STOPS + ") {" +
    "  distanceMeters" +
    "  stop { " + api.STOP_FIELDS + " departures(window: \"%WINDOW%\", limit: " + NEARBY_DEPARTURES + ") {" +
    api.DEPARTURE_FIELDS +
    "  } }" +
    " } }";

var TRIP_QUERY = "query Trip($id: ID!) { trip(id: $id) {" +
    " vehicle { number carriages { label sequence } currentStopSequence currentStatus trip { id } }" +
    " stops { stopSequence stop { id name parentStation { id name } } arrival { scheduled estimated } }" +
    " } }";

var CHECK_TRIP_FIELDS = "stops { stop { id parentStation { id } } arrival { scheduled estimated source status } }";

var OCCUPANCY_LEVELS = {
    EMPTY: 1,
    MANY_SEATS_AVAILABLE: 2,
    FEW_SEATS_AVAILABLE: 3,
    STANDING_ROOM_ONLY: 4,
    CRUSHED_STANDING_ROOM_ONLY: 4,
    FULL: 4,
    NOT_ACCEPTING_PASSENGERS: 4
};

var MODE_CODES = {
    BUS: P.MODE_BUS, TROLLEYBUS: P.MODE_BUS,
    SUBWAY: P.MODE_SUBWAY, MONORAIL: P.MODE_SUBWAY,
    TRAM: P.MODE_TRAM, CABLE_TRAM: P.MODE_TRAM, FUNICULAR: P.MODE_TRAM,
    RAIL: P.MODE_RAIL,
    FERRY: P.MODE_FERRY
};

var INFO_FAVORITE = P.pack("STOP_INFO_FAVORITE", 1);
var INFO_NO_TRIPS = P.pack("STOP_INFO_NO_TRIPS", 1);
var INFO_CONNECTION = P.pack("STOP_INFO_CONNECTION", 1);
var INFO_SCHEDULED = P.pack("STOP_INFO_SCHEDULED", 1);
var INFO_LIVE = P.pack("STOP_INFO_LIVE", 1);
var INFO_NO_DELAY = P.pack("STOP_INFO_DELAY", P.DELAY_OFFSET);


function unique(list, key) {
    var seen = {};
    return list.filter(function (item) {
        var k = key ? key(item) : item;
        if (seen[k]) return false;
        seen[k] = true;
        return true;
    });
}

function values(object) {
    return Object.keys(object).map(function (k) { return object[k]; });
}

function routeName(d) {
    return (d.route && d.route.name) || "N/A";
}

function departureTime(d) {
    return d.departure && (d.departure.estimated || d.departure.scheduled);
}

function minutesUntil(iso) {
    var t = Date.parse(iso || "");
    return isNaN(t) ? null : connections.minutesFrom(Date.now(), t);
}

function cleanText(text, max) {
    return alerts.clipBytes(alerts.ascii(String(text || "")).replace(/\|/g, "/"), max);
}

function placeName(stop) {
    var name = (stop.parentStation && stop.parentStation.name) || stop.name || "";
    return alerts.clipBytes(alerts.ascii(name), P.PLACE_LEN);
}

function isBlackAndWhite() {
    return !!Pebble.getActiveWatchInfo && Pebble.getActiveWatchInfo().platform === "diorite";
}

function windowMinutes() {
    var m = /^PT(?:(\d+)H)?(?:(\d+)M)?$/.exec(settings.windowIso());
    return m ? parseInt(m[1] || "0", 10) * 60 + parseInt(m[2] || "0", 10) : 60;
}

function isoMinutes(minutes) {
    return "PT" + Math.min(MAX_WINDOW_MINUTES, Math.max(1, minutes)) + "M";
}


function occupancyLevel(vehicle) {
    if (!vehicle) return 0;
    if (vehicle.occupancyStatus && OCCUPANCY_LEVELS[vehicle.occupancyStatus]) {
        return OCCUPANCY_LEVELS[vehicle.occupancyStatus];
    }
    var p = vehicle.occupancyPercentage;
    if (typeof p === "number") {
        return p < 10 ? 1 : p < 50 ? 2 : p < 80 ? 3 : 4;
    }
    return 0;
}

function walkMinutes(meters) {
    if (typeof meters !== "number" || meters < 0) return 0;
    return Math.min(255, Math.max(1, Math.ceil(meters * WALK_DETOUR / WALK_METERS_PER_MINUTE)));
}

function packInfo(d, cancelled, meters) {
    var dep = d.departure || {};
    var live = !cancelled && !!dep.source && dep.source !== "SCHEDULE";
    var delay = 0;
    if (live && typeof dep.delaySeconds === "number") {
        delay = Math.max(-120, Math.min(120, Math.round(dep.delaySeconds / 60)));
    }
    return P.pack("STOP_INFO_LIVE", live ? 1 : 0) |
        P.pack("STOP_INFO_CANCELLED", cancelled ? 1 : 0) |
        P.pack("STOP_INFO_OCCUPANCY", settings.showCrowding() ? occupancyLevel(d.trip && d.trip.vehicle) : 0) |
        P.pack("STOP_INFO_DELAY", delay + P.DELAY_OFFSET) |
        P.pack("STOP_INFO_WALK", settings.showWalk() ? walkMinutes(meters) : 0);
}

function addCredit(into, stop) {
    var org = stop.feed && stop.feed.org;
    var line = org && org.attribution;
    if (!line) return;
    line = alerts.ascii(String(line).replace(/©/g, "(c)").replace(/\s+/g, " "));
    if (line && into.indexOf(line) < 0 && into.length < MAX_CREDITS) into.push(line);
}

function creditsLine(lines) {
    if (lines.length === 0) return "";
    var text = "Data: " + lines.join(" | ");
    return text.length > P.ATTRIBUTION_LEN ? text.substring(0, P.ATTRIBUTION_LEN - 3) + "..." : text;
}

function badgeOf(route, fallbackName) {
    var badge = (route && route.badge) || {};
    var fill = colors.toPebbleColor(colors.normalize(badge.color));
    return {
        text: alerts.clipBytes(alerts.ascii(String(badge.text || (route && route.name) || fallbackName || "?")).substring(0, 5), P.BADGE_LEN),
        shape: P["BADGE_SHAPE_" + badge.shape] || 0,
        color: fill,
        textColor: colors.toPebbleColor(colors.normalize(badge.textColor, "#000000")),
        background: colors.toPebbleBackground(colors.normalize(badge.backgroundColor, colors.normalize(badge.color)),
                                              undefined, fill, fill)
    };
}

function buildRow(d, stop, minutes, cancelled, meters, extra, then, bw) {
    var name = routeName(d);
    var badge = badgeOf(d.route, name);
    var color = badge.background;
    var highlight = colors.darken(color);
    if (extra & INFO_NO_TRIPS) {
        color = "#555555";
        highlight = "#AAAAAA";
    }
    if (bw) {
        color = "#AAAAAA";
        highlight = "#FFFFFF";
        badge.color = "#000000";
        badge.textColor = "#FFFFFF";
    }
    var row = {
        name: name,
        place: placeName(stop),
        time: minutes,
        destination: headsignOf(d),
        mode: MODE_CODES[d.route && d.route.mode] || P.MODE_UNKNOWN,
        badgeText: badge.text,
        badgeShape: badge.shape,
        badgeColor: colors.toInt(badge.color),
        badgeTextColor: colors.toInt(badge.textColor),
        color: colors.toInt(color),
        highlight: colors.toInt(highlight),
        info: ((extra & INFO_NO_TRIPS) ? 0 : packInfo(d, cancelled, meters)) | extra
    };
    if (typeof then === "number") row.then = then;
    return row;
}

function locate() {
    var where = settings.location();
    if (!where.gps) {
        return Promise.resolve({ lat: where.lat, lng: where.lng });
    }
    return new Promise(function (resolve, reject) {
        if (typeof navigator === "undefined" || !navigator.geolocation) {
            reject("No location");
            return;
        }
        navigator.geolocation.getCurrentPosition(
            function (position) { resolve({ lat: position.coords.latitude, lng: position.coords.longitude }); },
            function (error) { reject("No location: " + (error && error.message)); },
            { timeout: 15000, maximumAge: 60000 });
    });
}

function entityFor(d, stop) {
    return {
        routeId: d.route && d.route.id,
        routeName: routeName(d),
        stopId: stop.id,
        stopName: stop.name,
        direction: directionOf(d)
    };
}

function nearbyRows(data) {
    var rows = [];
    var seen = {};
    var seenCancelled = {};
    nearby = { trips: [], entities: [], credits: [] };
    var bw = isBlackAndWhite();
    var stops = data.nearbyStops || [];
    for (var i = 0; i < stops.length; i++) {
        var stop = stops[i].stop;
        var departures = stop.departures || [];
        for (var j = 0; j < departures.length; j++) {
            var d = departures[j];
            var minutes = minutesUntil(departureTime(d));
            if (minutes === null) continue;
            if (rows.length >= P.MAX_NEARBY_ROWS) return rows;
            var key = stop.name + "|" + routeName(d) + "|" + headsignOf(d);
            var cancelled = isCancelled(d);
            if (cancelled) {
                if (seen[key] || seenCancelled[key]) continue;
                seenCancelled[key] = true;
            } else {
                if (seen[key]) continue;
                seen[key] = true;
            }
            var entity = entityFor(d, stop);
            addCredit(nearby.credits, stop);
            nearby.trips.push({ id: d.trip && d.trip.id, stopName: stop.name });
            nearby.entities.push(entity);
            rows.push(buildRow(d, stop, minutes, cancelled, stops[i].distanceMeters,
                               favorites.has(entity) ? INFO_FAVORITE : 0, undefined, bw));
        }
    }
    return rows;
}

function data() {
    return locate().then(function (position) {
        var query = NEARBY_QUERY.replace("%WINDOW%", settings.windowIso());
        return api.gql(query, { lat: position.lat, lon: position.lng, radius: settings.radiusMeters() });
    }).then(nearbyRows);
}

function visitKey(r) {
    return r.kind + "|" + r.stopId + "|" + r.window + "|" + r.limit;
}

function departuresAt(stopId) {
    return { kind: "departures", stopId: stopId, window: settings.windowIso(), limit: FAVORITE_DEPARTURES };
}

function visitsField(r) {
    return "stop(id: " + JSON.stringify(r.stopId) + ") { " + api.STOP_FIELDS + " " + r.kind +
        "(window: \"" + r.window + "\", limit: " + r.limit + ") {" +
        (r.kind === "arrivals" ? api.ARRIVAL_FIELDS : api.DEPARTURE_FIELDS) + " } }";
}

function routeField(id) {
    return "route(id: " + JSON.stringify(id) + ") { " + api.ROUTE_FIELDS + " }";
}

function fetchVisits(requests, routeIds) {
    var lists = unique(requests, visitKey);
    routeIds = unique(routeIds);
    var batches = api.chunks(lists, VISIT_BATCH);
    if (batches.length === 0 && routeIds.length > 0) batches.push([]);
    var found = { visits: {}, routes: {} };
    return Promise.all(batches.map(function (batch, b) {
        var routes = b === 0 ? routeIds : [];
        return api.aliased({ s: batch.map(visitsField), r: routes.map(routeField) }).then(function (result) {
            batch.forEach(function (r, j) { found.visits[visitKey(r)] = result.s[j] || null; });
            routes.forEach(function (id, j) { found.routes[id] = result.r[j]; });
        });
    })).then(function () {
        return found;
    });
}

function connectionRequests(c) {
    var w = windowMinutes();
    var leg1 = c.legs[0];
    var leg2 = c.legs[1];
    var r = {
        dep1: departuresAt(leg1.boardStopId),
        arr1: { kind: "arrivals", stopId: leg1.alightStopId, window: isoMinutes(w + LEG2_EXTRA_MINUTES), limit: CONNECTION_VISITS },
        dep2: { kind: "departures", stopId: leg2.boardStopId, window: isoMinutes(w + LEG2_EXTRA_MINUTES), limit: CONNECTION_VISITS }
    };
    if (leg2.alightStopId) {
        r.arr2 = { kind: "arrivals", stopId: leg2.alightStopId, window: isoMinutes(w + END_EXTRA_MINUTES), limit: CONNECTION_VISITS };
    }
    return r;
}

function connectionRouteIds(c) {
    var ids = [];
    c.legs.forEach(function (leg) { leg.routes.forEach(function (r) { ids.push(r.routeId); }); });
    return ids;
}

function solveConnection(c, requests, found) {
    var stops = {};
    Object.keys(requests).forEach(function (k) { stops[k] = found.visits[visitKey(requests[k])] || null; });
    function arrivals(name) {
        var stop = stops[name];
        if (!stop) return null;
        var list = stop.arrivals || [];
        return { visits: list, full: list.length >= requests[name].limit };
    }
    var data = {
        dep1: stops.dep1 && stops.arr1 ? stops.dep1.departures || [] : null,
        arr1: arrivals("arr1"),
        dep2: stops.dep2 ? stops.dep2.departures || [] : null,
        arr2: requests.arr2 ? arrivals("arr2") : null,
        trips: {}
    };
    var now = Date.now();
    function finish(result) {
        return { connection: c, stops: stops, routes: found.routes, result: result, now: now };
    }
    var first = connections.solve(c, data, now);
    if (first.status !== connections.PENDING) return Promise.resolve(finish(first));

    var change = { id: c.legs[0].alightStopId, stationId: stops.arr1.parentStation && stops.arr1.parentStation.id };
    var leaves = {};
    data.dep1.forEach(function (d) {
        var when = connections.timeOf(d.departure);
        if (d.trip && when) leaves[d.trip.id] = when.time;
    });
    var fields = first.needs.map(function (id) { return "trip(id: " + JSON.stringify(id) + ") { " + CHECK_TRIP_FIELDS + " }"; });
    return api.aliased({ t: fields }).then(function (answer) {
        first.needs.forEach(function (id, i) {
            var trip = answer.t[i];
            data.trips[id] = trip ? connections.arrivalInTrip(trip.stops, change, leaves[id] || 0) : "error";
        });
    }, function (err) {
        console.log("Connection check error: " + err);
        first.needs.forEach(function (id) { data.trips[id] = "error"; });
    }).then(function () {
        return finish(connections.solve(c, data, now));
    });
}

function legRoutes(solved, legIndex) {
    return solved.connection.legs[legIndex].routes.map(function (r) {
        return solved.routes[r.routeId] || { id: r.routeId, name: "?" };
    });
}

function packBadge(bytes, badge, extra) {
    bytes.push(badge.shape, colors.toGColor8(badge.color), colors.toGColor8(badge.textColor));
    (extra || []).forEach(function (x) { bytes.push(x); });
    var text = alerts.toUtf8(badge.text);
    bytes.push(text.length);
    text.forEach(function (b) { bytes.push(b); });
}

function minuteByte(now, t) {
    return Math.min(P.NO_MINUTES - 1, connections.minutesFrom(now, t));
}

function statusText(status) {
    if (status === connections.NOT_FOUND) return "Stop not found";
    if (status === connections.ERROR) return "Couldn't check";
    return "No connection soon";
}

function connectionRow(solved) {
    var r = solved.result;
    var now = solved.now;
    var leg1 = legRoutes(solved, 0).map(function (route) { return badgeOf(route); });
    var leg2Routes = legRoutes(solved, 1);
    var pair = r.pairs[0];
    var mainIndex = pair ? pair.leg2.routeIndex : 0;
    var main = badgeOf(leg2Routes[mainIndex]);
    var info = INFO_FAVORITE | INFO_CONNECTION | INFO_NO_DELAY;
    var destination;
    if (pair) {
        info |= (pair.leg1.live && pair.arrive.live && pair.leg2.live) ? INFO_LIVE : INFO_SCHEDULED;
        destination = connections.leg2Line(pair, main.text, now);
    } else {
        info |= INFO_NO_TRIPS;
        destination = statusText(r.status);
    }
    var badges = [Math.max(0, leg1.length - P.CONN_ROW_BADGES)];
    leg1.slice(0, P.CONN_ROW_BADGES).forEach(function (b) { packBadge(badges, b); });
    return {
        name: main.text,
        place: connections.timesLine(r, function (i) { return leg1[i].text; }, now, P.CONN_ROW_BADGES),
        time: pair ? connections.minutesFrom(now, pair.leg1.time) : 0,
        destination: destination,
        mode: MODE_CODES[leg2Routes[mainIndex].mode] || P.MODE_UNKNOWN,
        badgeText: main.text,
        badgeShape: main.shape,
        badgeColor: colors.toInt(main.color),
        badgeTextColor: colors.toInt(main.textColor),
        color: 0x000000,
        highlight: 0x555555,
        info: info,
        connBadges: badges
    };
}

function connectionLegs(solved) {
    var pair = solved.result.pairs[0];
    if (!pair) return { trips: [null, null], entities: [null, null] };
    var c = solved.connection;
    var runs = [pair.leg1.visit, pair.leg2.visit];
    var boards = [solved.stops.dep1, solved.stops.dep2];
    return {
        trips: runs.map(function (d, i) { return { id: d.trip && d.trip.id, stopName: boards[i].name, stopId: c.legs[i].boardStopId }; }),
        entities: runs.map(function (d, i) {
            return { stopId: c.legs[i].boardStopId, routeId: d.route && d.route.id, direction: directionOf(d) };
        })
    };
}

function connectionDetail(solved) {
    var r = solved.result;
    var now = solved.now;
    var stops = solved.stops;
    var saved = connectionLegs(solved).entities.map(function (e) { return !!e && favorites.has(e); });
    var leg1 = legRoutes(solved, 0).map(function (route) { return badgeOf(route); });
    var leg2 = legRoutes(solved, 1).map(function (route) { return badgeOf(route); });
    var pair = r.pairs[0];

    var leg1Bytes = [Math.min(leg1.length, P.MAX_LEG_ROUTES)];
    leg1.slice(0, P.MAX_LEG_ROUTES).forEach(function (b, i) {
        var run = r.leg1Next[i];
        packBadge(leg1Bytes, b, [colors.toGColor8(b.background), run ? minuteByte(now, run.time) : P.NO_MINUTES]);
    });
    var main = leg2[pair ? pair.leg2.routeIndex : 0];
    var leg2Bytes = [];
    packBadge(leg2Bytes, main, [colors.toGColor8(main.background)]);

    var times = [];
    times[P.CONN_TIMES_STATUS] = r.status;
    times[P.CONN_TIMES_CHANGE] = solved.connection.changeMinutes;
    if (pair) {
        times[P.CONN_TIMES_LEAVE] = minuteByte(now, pair.leg1.time);
        times[P.CONN_TIMES_ARRIVE] = minuteByte(now, pair.arrive.time);
        times[P.CONN_TIMES_WAIT] = Math.min(P.NO_MINUTES - 1, connections.waitMinutes(pair.waitMs));
        times[P.CONN_TIMES_LEG2] = minuteByte(now, pair.leg2.time);
        times[P.CONN_TIMES_END] = pair.end ? minuteByte(now, pair.end.time) : P.NO_MINUTES;
        times[P.CONN_TIMES_FLAGS] = (pair.leg1.live ? P.CONN_FLAG_LEG1_LIVE : 0) |
            (pair.arrive.live ? P.CONN_FLAG_ARRIVE_LIVE : 0) |
            (pair.leg2.live ? P.CONN_FLAG_LEG2_LIVE : 0) |
            (pair.end && pair.end.live ? P.CONN_FLAG_END_LIVE : 0) |
            (saved[0] ? P.CONN_FLAG_LEG1_FAVORITE : 0) |
            (saved[1] ? P.CONN_FLAG_LEG2_FAVORITE : 0);
        times[P.CONN_TIMES_LEG1_ROUTE] = pair.leg1.routeIndex;
    } else {
        times[P.CONN_TIMES_LEAVE] = 0;
        times[P.CONN_TIMES_ARRIVE] = 0;
        times[P.CONN_TIMES_WAIT] = 0;
        times[P.CONN_TIMES_LEG2] = 0;
        times[P.CONN_TIMES_END] = P.NO_MINUTES;
        times[P.CONN_TIMES_FLAGS] = 0;
        times[P.CONN_TIMES_LEG1_ROUTE] = P.NO_MINUTES;
    }

    var names = [
        stops.dep1 ? placeName(stops.dep1) : "",
        stops.arr1 ? placeName(stops.arr1) : "",
        pair ? headsignOf(pair.leg1.visit) : "",
        pair ? headsignOf(pair.leg2.visit) : "",
        stops.arr2 ? placeName(stops.arr2) : ""
    ].map(function (n) { return cleanText(n, P.NAME_LEN); }).join("|");

    return {
        leg1: leg1Bytes,
        leg2: leg2Bytes,
        times: times,
        names: names,
        status: pair ? "" : statusText(r.status)
    };
}

function nextRuns(fav, stop) {
    var runs = [];
    (stop.departures || []).forEach(function (d) {
        if (!d.route || d.route.id !== fav.routeId || directionOf(d) !== fav.direction) return;
        var minutes = minutesUntil(departureTime(d));
        if (minutes !== null) runs.push({ d: d, minutes: minutes, cancelled: isCancelled(d) });
    });
    if (runs.length === 0) return null;
    for (var k = 1; k < runs.length; k++) {
        if (!runs[k].cancelled) return { first: runs[0], then: runs[k].minutes };
    }
    return { first: runs[0], then: undefined };
}

function favoriteRows(saved, perRow, found, solved) {
    var bw = isBlackAndWhite();
    var next = { trips: [], entities: [], credits: [], saved: saved, legTrips: [], legEntities: [] };
    var rows = [];
    saved.forEach(function (entry, i) {
        if (solved[i]) {
            var legs = connectionLegs(solved[i]);
            ["dep1", "dep2"].forEach(function (k) { if (solved[i].stops[k]) addCredit(next.credits, solved[i].stops[k]); });
            next.trips.push({ id: null, stopName: "" });
            next.entities.push(null);
            next.legTrips[i] = legs.trips;
            next.legEntities[i] = legs.entities;
            rows.push(connectionRow(solved[i]));
            return;
        }
        var stop = found.visits[visitKey(perRow[i])] || { id: entry.stopId, name: "Stop not found" };
        next.entities.push({ stopId: entry.stopId, routeId: entry.routeId, direction: entry.direction });
        var runs = nextRuns(entry, stop);
        if (runs) {
            addCredit(next.credits, stop);
            next.trips.push({ id: runs.first.d.trip && runs.first.d.trip.id, stopName: stop.name });
            rows.push(buildRow(runs.first.d, stop, runs.first.minutes, runs.first.cancelled, undefined, INFO_FAVORITE, runs.then, bw));
        } else {
            var route = found.routes[entry.routeId] || { id: entry.routeId, name: "?" };
            var placeholder = { route: route, headsign: "No trips soon", departure: {}, trip: null };
            next.trips.push({ id: null, stopName: stop.name });
            rows.push(buildRow(placeholder, stop, 0, false, undefined, INFO_FAVORITE | INFO_NO_TRIPS, undefined, bw));
        }
    });
    favs = next;
    return rows;
}

function favoritesData() {
    var saved = favorites.all();
    if (saved.length === 0) {
        favs = { trips: [], entities: [], credits: [], saved: [], legTrips: [], legEntities: [] };
        return Promise.resolve([]);
    }
    var requests = [];
    var routeIds = [];
    var perRow = saved.map(function (entry) {
        if (favorites.isConnection(entry)) {
            var lists = connectionRequests(entry);
            requests = requests.concat(values(lists));
            routeIds = routeIds.concat(connectionRouteIds(entry));
            return lists;
        }
        requests.push(departuresAt(entry.stopId));
        routeIds.push(entry.routeId);
        return departuresAt(entry.stopId);
    });
    return fetchVisits(requests, routeIds).then(function (found) {
        return Promise.all(saved.map(function (entry, i) {
            return favorites.isConnection(entry) ? solveConnection(entry, perRow[i], found) : null;
        })).then(function (solved) {
            return favoriteRows(saved, perRow, found, solved);
        });
    });
}

function connectionData(row) {
    var entry = favs.saved[row];
    if (!entry || !favorites.isConnection(entry)) return Promise.reject("No connection in row " + row);
    var lists = connectionRequests(entry);
    return fetchVisits(values(lists), connectionRouteIds(entry)).then(function (found) {
        return solveConnection(entry, lists, found);
    }).then(function (solved) {
        if (favs.saved[row] === entry) {
            var legs = connectionLegs(solved);
            favs.legTrips[row] = legs.trips;
            favs.legEntities[row] = legs.entities;
        }
        return connectionDetail(solved);
    });
}

function connectionLeg(list, index) {
    var k = index - P.CONNECTION_INDEX_BASE;
    var legs = list[k >> 1];
    return legs ? legs[k & 1] : null;
}

function toggleFavorite(index) {
    var result = favorites.UNKNOWN;
    if (index >= P.CONNECTION_INDEX_BASE) {
        var leg = connectionLeg(favs.legEntities, index);
        if (leg) result = favorites.toggle(leg);
    } else if (index >= P.FAVORITE_INDEX_BASE) {
        var row = index - P.FAVORITE_INDEX_BASE;
        var entry = favs.saved[row];
        if (entry && favorites.isConnection(entry)) {
            result = favorites.removeConnection(entry.id);
        } else if (favs.entities[row]) {
            result = favorites.toggle(favs.entities[row]);
        }
    } else if (nearby.entities[index]) {
        result = favorites.toggle(nearby.entities[index]);
    }
    return {
        result: result,
        count: favorites.count(),
        flags: nearby.entities.map(function (e) { return favorites.has(e) ? 1 : 0; })
    };
}

function isTripStop(stop, trip) {
    if (trip.stopId && (stop.id === trip.stopId || (stop.parentStation && stop.parentStation.id === trip.stopId))) return true;
    return stop.name === trip.stopName;
}

function tripStops(index) {
    var trip = index >= P.CONNECTION_INDEX_BASE ? connectionLeg(favs.legTrips, index)
        : index >= P.FAVORITE_INDEX_BASE ? favs.trips[index - P.FAVORITE_INDEX_BASE] : nearby.trips[index];
    if (!trip || !trip.id) {
        return Promise.resolve({ vehicle: "", stops: [] });
    }
    return api.gql(TRIP_QUERY, { id: trip.id }).then(function (data) {
        var node = data.trip;
        if (!node || !node.stops) return { vehicle: "", stops: [] };
        var v = node.vehicle;
        var onTrip = v && v.trip && v.trip.id === trip.id && typeof v.currentStopSequence === "number";
        var seq = onTrip ? v.currentStopSequence : null;
        var now = Date.now();
        var upcoming = node.stops.filter(function (s) {
            if (typeof seq === "number") return s.stopSequence >= seq;
            var t = Date.parse((s.arrival.estimated || s.arrival.scheduled) || "");
            return !isNaN(t) && t >= now - 60000;
        });

        var previous = 0;
        var stops = upcoming.slice(0, P.MAX_TRIP_STOPS).map(function (s, j) {
            var minutes = minutesUntil(s.arrival.estimated || s.arrival.scheduled);
            minutes = minutes === null ? 0 : minutes;
            if (j > 0) minutes = Math.max(minutes, previous, 1);
            previous = minutes;
            var here = j === 0 && onTrip;
            return {
                name: placeName(s.stop),
                minutes: minutes,
                flags: (isTripStop(s.stop, trip) ? P.TRIP_STOP_MINE : 0) |
                    (here ? P.TRIP_STOP_VEHICLE : 0) |
                    (here && v.currentStatus === "STOPPED_AT" ? P.TRIP_STOP_STOPPED : 0)
            };
        });
        var vehicle = "";
        if (onTrip) {
            var lead = null;
            (v.carriages || []).forEach(function (c) {
                if (c.label && (!lead || c.sequence < lead.sequence)) lead = c;
            });
            vehicle = lead ? String(lead.label) : (v.number ? String(v.number) : "");
        }
        return { vehicle: vehicle ? "#" + vehicle.substring(0, 7) : "", stops: stops };
    });
}


function loadAlerts() {
    var rows = nearby.entities;
    var entities = [];
    rows.forEach(function (r) {
        if (r.routeId) entities.push({ kind: "route", id: r.routeId });
        if (r.stopId) entities.push({ kind: "stop", id: r.stopId });
    });
    entities = unique(entities, function (e) { return e.kind + e.id; });
    var byEntity = {};
    return Promise.all(api.chunks(entities, ALERT_BATCH).map(function (batch) {
        var fields = batch.map(function (e) { return e.kind + "(id: " + JSON.stringify(e.id) + ") { id " + alerts.ALERT_FIELDS + " }"; });
        return api.aliased({ e: fields }).then(function (result) {
            batch.forEach(function (e, j) {
                var node = result.e[j];
                byEntity[e.kind + e.id] = (node && node.alerts) || [];
            });
        });
    })).then(function () {
        alerts.setRows(rows.map(function (r) {
            return alerts.forRow(byEntity["route" + r.routeId], r.routeName, byEntity["stop" + r.stopId], r.stopName);
        }));
    });
}

module.exports = {
    data: data,
    attribution: function () { return creditsLine(nearby.credits); },
    favoritesData: favoritesData,
    favoritesAttribution: function () { return creditsLine(favs.credits); },
    toggleFavorite: toggleFavorite,
    connectionData: connectionData,
    loadAlerts: loadAlerts,
    tripStops: tripStops
};
