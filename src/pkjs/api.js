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

var ROOT = "https://departures-api-282379823777.us-central1.run.app";

var TOKEN_KEY = "apiToken";

var ROUTE_FIELDS = "id name mode badge { text shape color textColor backgroundColor }";

var DEPARTURE_FIELDS =
    "   headsign route { " + ROUTE_FIELDS + " }" +
    "   departure { scheduled estimated delaySeconds source status }" +
    "   trip { id headsign scheduleRelationship scheduledTrip { directionId } vehicle { occupancyStatus occupancyPercentage } }";

var ARRIVAL_FIELDS = "route { id } arrival { scheduled estimated source status } trip { id scheduleRelationship }";

var STOP_FIELDS = "id name parentStation { id name } feed { org { attribution } }";

function post(path, token, payload) {
    return new Promise(function (resolve, reject) {
        var xhr = new XMLHttpRequest();
        xhr.open("POST", ROOT + path, true);
        xhr.setRequestHeader("Content-Type", "application/json");
        if (token) xhr.setRequestHeader("X-Api-Key", token);
        xhr.onreadystatechange = function () {
            if (xhr.readyState !== 4) return;
            if (xhr.status === 0) reject("Network error reaching " + ROOT);
            else resolve({ status: xhr.status, text: xhr.responseText });
        };
        xhr.onerror = function () {
            reject("Network error reaching " + ROOT);
        };
        xhr.send(payload === undefined ? "" : JSON.stringify(payload));
    });
}

var registering = null;

function token() {
    var saved = localStorage.getItem(TOKEN_KEY);
    if (saved) return Promise.resolve(saved);
    if (!registering) {
        registering = post("/v1/register").then(function (res) {
            if (res.status !== 201) throw "Couldn't register: HTTP " + res.status + ": " + res.text;
            var t = JSON.parse(res.text).token;
            localStorage.setItem(TOKEN_KEY, t);
            return t;
        }).finally(function () {
            registering = null;
        });
    }
    return registering;
}

function gql(query, variables, retried) {
    return token().then(function (t) {
        return post("/graphql", t, { query: query, variables: variables }).then(function (res) {
            if (res.status === 401 && !retried) {
                if (localStorage.getItem(TOKEN_KEY) === t) localStorage.removeItem(TOKEN_KEY);
                return gql(query, variables, true);
            }
            if (res.status !== 200) throw "HTTP " + res.status + ": " + res.text;
            var body = JSON.parse(res.text);
            if (body.errors && body.errors.length) throw body.errors[0].message;
            return body.data;
        });
    });
}

function chunks(list, size) {
    var out = [];
    for (var i = 0; i < list.length; i += size) out.push(list.slice(i, i + size));
    return out;
}

function aliased(groups) {
    var parts = [];
    Object.keys(groups).forEach(function (prefix) {
        groups[prefix].forEach(function (field, i) { parts.push(prefix + i + ": " + field); });
    });
    return gql("{" + parts.join(" ") + "}").then(function (data) {
        var out = {};
        Object.keys(groups).forEach(function (prefix) {
            out[prefix] = groups[prefix].map(function (field, i) { return data[prefix + i]; });
        });
        return out;
    });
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
