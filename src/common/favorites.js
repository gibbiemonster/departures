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

var STORAGE_KEY = "favorites";
var MAX = P.MAX_FAVORITES;
var MAX_CHANGE_MINUTES = 30;

var REMOVED = P.FAV_RESULT_REMOVED;
var ADDED = P.FAV_RESULT_ADDED;
var FULL = P.FAV_RESULT_FULL;
var UNKNOWN = P.FAV_RESULT_UNKNOWN;

function validDirection(d) {
    return typeof d === "number" || typeof d === "string" || d === null;
}

function validFavorite(f) {
    return !!f && typeof f.stopId === "string" && typeof f.routeId === "string" && validDirection(f.direction);
}

function validLeg(leg, last) {
    return !!leg && typeof leg.boardStopId === "string" &&
        (typeof leg.alightStopId === "string" || (last && leg.alightStopId === null)) &&
        Array.isArray(leg.routes) && leg.routes.length > 0 && leg.routes.length <= P.MAX_LEG_ROUTES &&
        leg.routes.every(function (r) { return !!r && typeof r.routeId === "string" && validDirection(r.direction); });
}

function validLegs(c) {
    return !!c && Array.isArray(c.legs) && c.legs.length >= 1 && c.legs.length <= P.MAX_LEGS &&
        c.legs.every(function (leg, i) { return validLeg(leg, i === c.legs.length - 1); });
}

function validConnection(c) {
    return validLegs(c) && typeof c.id === "string" &&
        typeof c.changeMinutes === "number" && c.changeMinutes >= 0 && c.changeMinutes <= MAX_CHANGE_MINUTES;
}

function isConnection(entry) {
    return !!entry && Array.isArray(entry.legs);
}

function valid(entry) {
    return isConnection(entry) ? validConnection(entry) : validFavorite(entry);
}

var list = (function () {
    try {
        var saved = JSON.parse(localStorage.getItem(STORAGE_KEY));
        return Array.isArray(saved) ? saved.filter(valid).slice(0, MAX) : [];
    } catch (e) {
        return [];
    }
})();

function save() {
    try {
        localStorage.setItem(STORAGE_KEY, JSON.stringify(list));
    } catch (e) {}
}

function same(a, b) {
    return a.stopId === b.stopId && a.routeId === b.routeId && a.direction === b.direction;
}

function indexOf(entity) {
    for (var i = 0; i < list.length; i++) {
        if (!isConnection(list[i]) && same(list[i], entity)) return i;
    }
    return -1;
}

function has(entity) {
    return !!entity && indexOf(entity) >= 0;
}

function toggle(entity) {
    if (!entity || !entity.stopId || !entity.routeId) return UNKNOWN;
    var i = indexOf(entity);
    if (i >= 0) {
        list.splice(i, 1);
        save();
        return REMOVED;
    }
    if (list.length >= MAX) return FULL;
    list.push({ stopId: entity.stopId, routeId: entity.routeId, direction: entity.direction === undefined ? null : entity.direction });
    save();
    return ADDED;
}

function addFavorite(entity) {
    if (!validFavorite(entity)) return UNKNOWN;
    return has(entity) ? UNKNOWN : toggle(entity);
}

function removeFavorite(entity) {
    return validFavorite(entity) && has(entity) ? toggle(entity) : UNKNOWN;
}

function nextConnectionId() {
    var highest = 0;
    list.forEach(function (e) {
        var n = isConnection(e) ? parseInt(String(e.id).substring(1), 10) : NaN;
        if (!isNaN(n) && n > highest) highest = n;
    });
    return "c" + (highest + 1);
}

function addConnection(connection) {
    if (!connection) return { result: UNKNOWN, id: null };
    var entry = {
        id: nextConnectionId(),
        legs: (connection.legs || []).map(function (leg) {
            return {
                boardStopId: leg && leg.boardStopId,
                alightStopId: leg && leg.alightStopId !== undefined ? leg.alightStopId : null,
                routes: ((leg && leg.routes) || []).map(function (r) {
                    return { routeId: r && r.routeId, direction: r && r.direction !== undefined ? r.direction : null };
                })
            };
        }),
        changeMinutes: connection.changeMinutes
    };
    if (!validConnection(entry)) return { result: UNKNOWN, id: null };
    if (list.length >= MAX) return { result: FULL, id: null };
    list.push(entry);
    save();
    return { result: ADDED, id: entry.id };
}

function removeConnection(id) {
    for (var i = 0; i < list.length; i++) {
        if (isConnection(list[i]) && list[i].id === id) {
            list.splice(i, 1);
            save();
            return REMOVED;
        }
    }
    return UNKNOWN;
}

function identity(entry) {
    if (!isConnection(entry)) return JSON.stringify([entry.stopId, entry.routeId, entry.direction]);
    return JSON.stringify([entry.legs.map(function (leg) {
        return [leg.boardStopId, leg.alightStopId, leg.routes.map(function (r) { return [r.routeId, r.direction]; })];
    }), entry.changeMinutes]);
}

function rowOf(entries, key) {
    for (var i = 0; i < entries.length; i++) {
        if (identity(entries[i]) === key) return i;
    }
    return -1;
}

function validEntry(entry) {
    return isConnection(entry) ? validLegs(entry) : validFavorite(entry);
}

function reorder(order) {
    var rest = list.slice();
    var next = [];
    order.filter(validEntry)
        .forEach(function (wanted) {
            var key = identity(wanted);
            for (var i = 0; i < rest.length; i++) {
                if (identity(rest[i]) === key) {
                    next.push(rest.splice(i, 1)[0]);
                    return;
                }
            }
        });
    next = next.concat(rest);
    if (next.every(function (entry, i) { return entry === list[i]; })) return false;
    list = next;
    save();
    return true;
}

function all() {
    return list.slice();
}

function count() {
    return list.length;
}

module.exports = {
    has: has,
    toggle: toggle,
    addFavorite: addFavorite,
    removeFavorite: removeFavorite,
    reorder: reorder,
    addConnection: addConnection,
    removeConnection: removeConnection,
    isConnection: isConnection,
    validEntry: validEntry,
    identity: identity,
    rowOf: rowOf,
    all: all,
    count: count,
    MAX: MAX,
    REMOVED: REMOVED,
    ADDED: ADDED,
    FULL: FULL,
    UNKNOWN: UNKNOWN
};
