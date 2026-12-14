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

var ROOT = "https://departures-api-282379823777.us-central1.run.app";

var TOKEN_KEY = "apiToken";

var REQUEST_TIMEOUT_MS = 15000;
var NETWORK_ERROR = "Network error reaching " + ROOT;

function offline() {
    return typeof navigator !== "undefined" && navigator.onLine === false;
}

function withTimeout(promise, ms) {
    var timer;
    var timeout = new Promise(function (resolve, reject) {
        timer = setTimeout(function () { reject(new Error("timed out after " + ms + "ms")); }, ms);
    });
    return Promise.race([promise, timeout]).then(
        function (value) { clearTimeout(timer); return value; },
        function (err) { clearTimeout(timer); throw err; });
}

var ROUTE_FIELDS = "id name mode badge { text shape color textColor backgroundColor }";

var DEPARTURE_FIELDS =
    "   headsign route { " + ROUTE_FIELDS + " }" +
    "   departure { scheduled estimated delaySeconds source status }" +
    "   trip { id headsign scheduleRelationship scheduledTrip { directionId } vehicle { occupancyStatus occupancyPercentage } }";

var ARRIVAL_FIELDS = "route { id } arrival { scheduled estimated source status } trip { id scheduleRelationship }";

var STOP_FIELDS = "id name parentStation { id name } feed { org { attribution } }";

async function post(path, token, payload) {
    var headers = { "Content-Type": "application/json" };
    if (token) headers["X-Api-Key"] = token;
    if (offline()) throw NETWORK_ERROR;
    try {
        return await withTimeout(fetch(ROOT + path, {
            method: "POST",
            headers: headers,
            body: payload === undefined ? "" : JSON.stringify(payload)
        }).then(function (res) {
            return res.text().then(function (text) { return { status: res.status, text: text }; });
        }), REQUEST_TIMEOUT_MS);
    } catch (err) {
        console.log("fetch failed: " + (err && (err.name + ": " + err.message)));
        throw NETWORK_ERROR;
    }
}

var registering = null;

async function register() {
    try {
        var res = await post("/v1/register");
        if (res.status !== 201) throw "Couldn't register: HTTP " + res.status + ": " + res.text;
        var t = JSON.parse(res.text).token;
        localStorage.setItem(TOKEN_KEY, t);
        return t;
    } finally {
        registering = null;
    }
}

async function token() {
    var saved = localStorage.getItem(TOKEN_KEY);
    if (saved) return saved;
    if (!registering) registering = register();
    return registering;
}

async function gql(query, variables, retried) {
    var t = await token();
    var res = await post("/graphql", t, { query: query, variables: variables });
    if (res.status === 401 && !retried) {
        if (localStorage.getItem(TOKEN_KEY) === t) localStorage.removeItem(TOKEN_KEY);
        return gql(query, variables, true);
    }
    if (res.status !== 200) throw "HTTP " + res.status + ": " + res.text;
    var body = JSON.parse(res.text);
    if (body.errors && body.errors.length) throw body.errors[0].message;
    return body.data;
}

function chunks(list, size) {
    var out = [];
    for (var i = 0; i < list.length; i += size) out.push(list.slice(i, i + size));
    return out;
}

async function aliased(groups) {
    var parts = [];
    Object.keys(groups).forEach(function (prefix) {
        groups[prefix].forEach(function (field, i) { parts.push(prefix + i + ": " + field); });
    });
    var data = await gql("{" + parts.join(" ") + "}");
    var out = {};
    Object.keys(groups).forEach(function (prefix) {
        out[prefix] = groups[prefix].map(function (field, i) { return data[prefix + i]; });
    });
    return out;
}

module.exports = {
    ROOT: ROOT,
    token: token,
    ROUTE_FIELDS: ROUTE_FIELDS,
    DEPARTURE_FIELDS: DEPARTURE_FIELDS,
    ARRIVAL_FIELDS: ARRIVAL_FIELDS,
    STOP_FIELDS: STOP_FIELDS,
    gql: gql,
    chunks: chunks,
    aliased: aliased
};
