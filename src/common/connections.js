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

var MAX_CANDIDATES = 4; 
var MAX_PAIRS = 3;
var EARLY_MS = 30000;

var OK = P.CONN_STATUS_OK;
var NONE = P.CONN_STATUS_NONE;
var ERROR = P.CONN_STATUS_ERROR;
var NOT_FOUND = P.CONN_STATUS_NOT_FOUND;
var PENDING = -1;

function headsignOf(d) {
    return (d && (d.headsign || (d.trip && d.trip.headsign))) || "";
}

function directionOf(d) {
    var id = d.trip && d.trip.scheduledTrip && d.trip.scheduledTrip.directionId;
    if (typeof id === "number") return id;
    return headsignOf(d) || null;
}

function isCancelled(d) {
    return !!(d.departure && (d.departure.status === "CANCELED" || d.departure.status === "SKIPPED")) ||
        !!(d.trip && (d.trip.scheduleRelationship === "CANCELED" || d.trip.scheduleRelationship === "DELETED"));
}

function timeOf(estimate) {
    if (!estimate || estimate.status === "CANCELED" || estimate.status === "SKIPPED") return null;
    var t = Date.parse(estimate.estimated || estimate.scheduled || "");
    if (isNaN(t)) return null;
    return { time: t, live: !!estimate.source && estimate.source !== "SCHEDULE" };
}

function legRouteIndex(leg, d) {
    var routeId = d.route && d.route.id;
    if (!routeId) return -1;
    for (var i = 0; i < leg.routes.length; i++) {
        var r = leg.routes[i];
        if (r.routeId === routeId && (r.direction === null || r.direction === undefined || r.direction === directionOf(d))) return i;
    }
    return -1;
}

function legRuns(leg, departures, now) {
    var runs = [];
    (departures || []).forEach(function (d) {
        var routeIndex = legRouteIndex(leg, d);
        if (routeIndex < 0 || isCancelled(d)) return;
        var when = timeOf(d.departure);
        if (!when || when.time < now - EARLY_MS) return;
        runs.push({ visit: d, routeIndex: routeIndex, time: when.time, live: when.live });
    });
    runs.sort(function (a, b) { return a.time - b.time; });
    return runs;
}

function findArrival(arrivals, tripId, after) {
    var visits = (arrivals && arrivals.visits) || [];
    var best = null;
    visits.forEach(function (v) {
        if (!v.trip || v.trip.id !== tripId) return;
        var when = timeOf(v.arrival);
        if (when && when.time > after && (!best || when.time < best.time)) best = when;
    });
    return best;
}

function arrivalAtChange(run, data, i) {
    var tripId = run.visit.trip && run.visit.trip.id;
    if (!tripId) return "never";
    var arrivals = data.arr[i];
    var found = findArrival(arrivals, tripId, run.time);
    if (found) return found;
    if (arrivals && !arrivals.full) return "never";
    var checked = data.trips && data.trips[i] && data.trips[i][tripId];
    if (checked === undefined) return "unknown";
    if (checked === "never" || checked === "error") return checked;
    return checked.time > run.time ? checked : "never";
}

function follow(first, runs, data, changeMs) {
    var trip = { runs: [first], arrivals: [], waits: [], end: null };
    var run = first;
    for (var i = 0; i + 1 < runs.length; i++) {
        var arrival = arrivalAtChange(run, data, i);
        if (arrival === "unknown") return { need: { leg: i, tripId: run.visit.trip.id } };
        if (arrival === "never" || arrival === "error") return arrival;
        var next = null;
        for (var k = 0; k < runs[i + 1].length; k++) {
            if (runs[i + 1][k].time >= arrival.time + changeMs) {
                next = runs[i + 1][k];
                break;
            }
        }
        if (!next) return "never";
        trip.arrivals.push(arrival);
        trip.waits.push(next.time - arrival.time);
        trip.runs.push(next);
        run = next;
    }
    var endTrip = run.visit.trip && run.visit.trip.id;
    var ends = data.arr[runs.length - 1];
    if (ends && endTrip) trip.end = findArrival(ends, endTrip, run.time);
    return trip;
}

function solve(connection, data, now) {
    var changeMs = (connection.changeMinutes || 0) * 60000;
    var result = { status: OK, pairs: [], needs: [], leg1Next: [] };

    if (connection.legs.some(function (leg, i) { return !data.dep[i]; })) {
        result.status = NOT_FOUND;
        return result;
    }

    var runs = connection.legs.map(function (leg, i) { return legRuns(leg, data.dep[i], now); });

    result.leg1Next = connection.legs[0].routes.map(function (route, i) {
        for (var k = 0; k < runs[0].length; k++) {
            if (runs[0][k].routeIndex === i) return runs[0][k];
        }
        return null;
    });

    var unsure = false;
    var asked = {};
    var candidates = runs[0].slice(0, MAX_CANDIDATES);
    for (var c = 0; c < candidates.length && result.pairs.length < MAX_PAIRS; c++) {
        var trip = follow(candidates[c], runs, data, changeMs);
        if (trip === "never") continue;
        if (trip === "error" || trip.need) {
            if (trip.need && !asked[trip.need.leg + " " + trip.need.tripId]) {
                asked[trip.need.leg + " " + trip.need.tripId] = true;
                result.needs.push(trip.need);
            }
            if (result.pairs.length === 0) unsure = true;
            continue;
        }
        result.pairs.push(trip);
    }

    if (result.needs.length > 0) {
        result.status = PENDING;
        return result;
    }
    if (unsure) {
        result.status = ERROR;
        result.pairs = [];
    } else if (result.pairs.length === 0) {
        result.status = NONE;
    }
    return result;
}

function arrivalInTrip(stops, target, after) {
    var best = null;
    (stops || []).forEach(function (s) {
        var stop = s.stop || {};
        var station = stop.parentStation && stop.parentStation.id;
        var here = stop.id === target.id || (!!target.stationId && (station === target.stationId || stop.id === target.stationId));
        if (!here) return;
        var when = timeOf(s.arrival);
        if (when && when.time > after && (!best || when.time < best.time)) best = when;
    });
    return best || "never";
}

var SEP = ", ";

function minutesFrom(now, t) {
    return Math.max(0, Math.ceil((t - now) / 60000));
}

function waitMinutes(ms) {
    return Math.max(0, Math.floor(ms / 60000));
}

function timesLine(result, badgeText, now, max) {
    var parts = [];
    result.leg1Next.forEach(function (run, i) {
        if (run && parts.length < max) parts.push(badgeText(i) + " " + minutesFrom(now, run.time));
    });
    return parts.join(SEP);
}

function pairLine(pair, badgeText, now) {
    var last = pair.runs.length - 1;
    if (last === 0) return badgeText + " to " + headsignOf(pair.runs[0].visit);
    return badgeText + " " + minutesFrom(now, pair.runs[last].time) + "m" + SEP + "wait " + waitMinutes(pair.waits[last - 1]);
}

module.exports = {
    solve: solve,
    arrivalInTrip: arrivalInTrip,
    headsignOf: headsignOf,
    directionOf: directionOf,
    isCancelled: isCancelled,
    timeOf: timeOf,
    minutesFrom: minutesFrom,
    waitMinutes: waitMinutes,
    timesLine: timesLine,
    pairLine: pairLine,
    MAX_CANDIDATES: MAX_CANDIDATES,
    OK: OK,
    NONE: NONE,
    ERROR: ERROR,
    NOT_FOUND: NOT_FOUND,
    PENDING: PENDING
};
