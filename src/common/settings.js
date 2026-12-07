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

var DEV_MODE = false; // TODO: you will forget this when you publish

var RADIUS = [
    { meters: 250, label: "250 m" },
    { meters: 500, label: "500 m" },
    { meters: 1000, label: "1 km" }
];

var WINDOW = [
    { iso: "PT30M", label: "30 min" },
    { iso: "PT1H", label: "1 hour" },
    { iso: "PT2H", label: "2 hours" }
];

var LOCATIONS = [
    { name: "GPS", gps: true },
    { name: "Rosslyn", lat: 38.896, lng: -77.0711 },
    { name: "White House", lat: 38.9010499, lng: -77.0320079 },
    { name: "Penn Station NYC", lat: 40.7506, lng: -73.9935 },
    { name: "Phoenix Central", lat: 33.4484, lng: -112.0740 },
    { name: "Phoenix 1st Ave", lat: 33.4467, lng: -112.0777 },
    { name: "Phoenix Van Buren", lat: 33.4513, lng: -112.0735 },
    { name: "Rochester", lat: 43.1538687, lng: -77.6062194},
    { name: "Gatineau Costco", lat: 45.4749864, lng: -75.70049594},
    { name: "Sofia BG", lat: 42.6972122, lng: 23.3211111},
    { name: "Lansing MI", lat: 42.732535, lng: -84.555534},
];

var DEFAULTS = { radius: 1, window: 1, location: 1, walk: true, crowding: true };
var STORAGE_KEY = "settings";

var current = (function () {
    var saved = {};
    try {
        saved = JSON.parse(localStorage.getItem(STORAGE_KEY)) || {};
    } catch (e) {}
    function pick(name, list) {
        var i = saved[name];
        return (typeof i === "number" && i >= 0 && i < list.length) ? i : DEFAULTS[name];
    }
    function flag(name) {
        return typeof saved[name] === "boolean" ? saved[name] : DEFAULTS[name];
    }
    return {
        radius: pick("radius", RADIUS),
        window: pick("window", WINDOW),
        location: pick("location", LOCATIONS),
        walk: flag("walk"),
        crowding: flag("crowding"),
        quickLaunch: validQuickLaunch(saved.quickLaunch) ? saved.quickLaunch : { mode: P.QUICK_LAUNCH_FAVORITES, key: null }
    };
})();

function validQuickLaunch(q) {
    if (!q) return false;
    if (q.mode === P.QUICK_LAUNCH_ENTRY) return typeof q.key === "string";
    return (q.mode === P.QUICK_LAUNCH_FAVORITES || q.mode === P.QUICK_LAUNCH_NEARBY) && q.key === null;
}

function save() {
    try {
        localStorage.setItem(STORAGE_KEY, JSON.stringify(current));
    } catch (e) {}
}

function radiusMeters() {
    return RADIUS[current.radius].meters;
}

function windowIso() {
    return WINDOW[current.window].iso;
}

function location() {
    if (!DEV_MODE) return { gps: true };
    return LOCATIONS[current.location];
}

function showWalk() {
    return current.walk;
}

function showCrowding() {
    return current.crowding;
}

function onOff(on) {
    return on ? "Shown" : "Hidden";
}

function labels() {
    return {
        radius: RADIUS[current.radius].label,
        window: WINDOW[current.window].label,
        location: DEV_MODE ? LOCATIONS[current.location].name : "",
        walk: onOff(current.walk),
        crowding: onOff(current.crowding)
    };
}

function cycle(which) {
    if (which === P.SETTING_RADIUS) current.radius = (current.radius + 1) % RADIUS.length;
    else if (which === P.SETTING_WINDOW) current.window = (current.window + 1) % WINDOW.length;
    else if (which === P.SETTING_WALK) current.walk = !current.walk;
    else if (which === P.SETTING_CROWDING) current.crowding = !current.crowding;
    else if (which === P.SETTING_LOCATION && DEV_MODE) current.location = (current.location + 1) % LOCATIONS.length;
    save();
}

function quickLaunch() {
    return current.quickLaunch;
}

function setQuickLaunch(next) {
    if (!validQuickLaunch(next)) return false;
    if (next.mode === current.quickLaunch.mode && next.key === current.quickLaunch.key) return false;
    current.quickLaunch = { mode: next.mode, key: next.key };
    save();
    return true;
}

var KEYS = {
    radius: function (r) { return String(r.meters); },
    window: function (w) { return w.iso; },
    location: function (l) { return l.name; }
};

function lists() {
    var out = { radius: RADIUS, window: WINDOW };
    if (DEV_MODE) out.location = LOCATIONS;
    return out;
}

function pageOptions() {
    var all = lists();
    var options = {};
    Object.keys(all).forEach(function (name) {
        options[name] = all[name].map(function (item) { return { label: item.label || item.name, value: KEYS[name](item) }; });
    });
    return options;
}

function pageValues() {
    var all = lists();
    var values = { walk: current.walk, crowding: current.crowding };
    Object.keys(all).forEach(function (name) { values[name] = KEYS[name](all[name][current[name]]); });
    return values;
}

function apply(values) {
    values = values || {};
    var all = lists();
    var next = {
        radius: current.radius,
        window: current.window,
        location: current.location,
        walk: typeof values.walk === "boolean" ? values.walk : current.walk,
        crowding: typeof values.crowding === "boolean" ? values.crowding : current.crowding
    };
    Object.keys(all).forEach(function (name) {
        all[name].forEach(function (item, i) {
            if (KEYS[name](item) === values[name]) next[name] = i;
        });
    });
    var changed = false;
    Object.keys(next).forEach(function (key) {
        if (next[key] !== current[key]) {
            current[key] = next[key];
            changed = true;
        }
    });
    if (changed) save();
    return changed;
}

module.exports = {
    radiusMeters: radiusMeters,
    windowIso: windowIso,
    location: location,
    showWalk: showWalk,
    showCrowding: showCrowding,
    quickLaunch: quickLaunch,
    setQuickLaunch: setQuickLaunch,
    labels: labels,
    cycle: cycle,
    pageOptions: pageOptions,
    pageValues: pageValues,
    apply: apply
};
