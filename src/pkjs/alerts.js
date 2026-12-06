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

var DISMISSED_KEY = "dismissed_alerts";
var DISMISS_FALLBACK_MS = 7 * 24 * 3600 * 1000;
var MAX_ROW_COUNT = 9;
var MAX_TOTAL = 99;

var ALERT_FIELDS = "alerts { id header description severity activePeriods { end } }";

var SEVERITY = { SEVERE: 3, WARNING: 2, INFO: 1 };

var MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];

var rows = [];
var current = [];

function loadDismissed() {
    try {
        var map = JSON.parse(localStorage.getItem(DISMISSED_KEY) || "{}");
        var now = Date.now();
        Object.keys(map).forEach(function (id) {
            if (!(map[id] > now)) delete map[id];
        });
        return map;
    } catch (e) {
        return {};
    }
}

function saveDismissed(map) {
    try {
        localStorage.setItem(DISMISSED_KEY, JSON.stringify(map));
    } catch (e) {}
}

function dismiss(alert) {
    var map = loadDismissed();
    map[alert.id] = alert.untilMs && alert.untilMs > Date.now() ? alert.untilMs : Date.now() + DISMISS_FALLBACK_MS;
    saveDismissed(map);
}

function stripHtml(text) {
    return String(text || "")
        .replace(/<\s*(br|\/p|\/div|\/li)\s*\/?>/gi, "\n")
        .replace(/<[^>]*>/g, "")
        .replace(/&nbsp;/gi, " ")
        .replace(/&amp;/gi, "&")
        .replace(/&lt;/gi, "<")
        .replace(/&gt;/gi, ">")
        .replace(/&quot;/gi, '"')
        .replace(/&#0?39;|&apos;/gi, "'");
}

function ascii(text) {
    return stripHtml(text)
        .replace(/[‘’‛]/g, "'")
        .replace(/[“”]/g, '"')
        .replace(/[–—]/g, "-")
        .replace(/…/g, "...")
        .replace(/[   ]/g, " ")
        .replace(/\r\n?/g, "\n")
        .replace(/[^\n\x20-\x7EÀ-ÿЀ-ӿ]/g, "")
        .replace(/[ \t]+\n/g, "\n")
        .replace(/\n{3,}/g, "\n\n")
        .trim();
}

function utf8Length(code) {
    return code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
}

function clipBytes(text, maxBytes) {
    var bytes = 0;
    var i = 0;
    while (i < text.length) {
        var code = text.codePointAt(i);
        var size = utf8Length(code);
        if (bytes + size > maxBytes) break;
        bytes += size;
        i += code > 0xFFFF ? 2 : 1;
    }
    return text.substring(0, i);
}

function toUtf8(text) {
    var out = [];
    for (var i = 0; i < text.length; i++) {
        var code = text.codePointAt(i);
        if (code > 0xFFFF) i++;
        if (code < 0x80) out.push(code);
        else if (code < 0x800) out.push(0xC0 | (code >> 6), 0x80 | (code & 63));
        else if (code < 0x10000) out.push(0xE0 | (code >> 12), 0x80 | ((code >> 6) & 63), 0x80 | (code & 63));
        else out.push(0xF0 | (code >> 18), 0x80 | ((code >> 12) & 63), 0x80 | ((code >> 6) & 63), 0x80 | (code & 63));
    }
    return out;
}

function clip(text, max) {
    if (toUtf8(text).length <= max) return text;
    var cut = clipBytes(text, max - 3);
    var space = cut.lastIndexOf(" ");
    if (space > cut.length / 2) cut = cut.substring(0, space);
    return cut + "...";
}

function formatUntil(ms) {
    if (!ms) return "";
    var d = new Date(ms);
    var h = d.getHours();
    var m = d.getMinutes();
    var hour12 = h % 12 === 0 ? 12 : h % 12;
    return "Until " + MONTHS[d.getMonth()] + " " + d.getDate() + ", " + hour12 + ":" + (m < 10 ? "0" : "") + m + (h < 12 ? " AM" : " PM");
}

function normalize(raw, scope) {
    var end = 0;
    (raw.activePeriods || []).forEach(function (p) {
        var t = p.end ? Date.parse(p.end) : NaN;
        if (!isNaN(t) && t > end) end = t;
    });
    var header = ascii(raw.header) || "Service alert";
    return {
        id: raw.id,
        header: clip(header, P.ALERT_HEADER_LEN),
        body: clip(ascii(raw.description) || header, P.ALERT_BODY_LEN),
        severity: SEVERITY[raw.severity] || 0,
        untilMs: end,
        until: formatUntil(end),
        scope: clipBytes(ascii(scope), P.ALERT_SCOPE_LEN)
    };
}

function forRow(routeAlerts, routeName, stopAlerts, stopName) {
    var seen = {};
    var out = [];
    (routeAlerts || []).forEach(function (raw) {
        if (!seen[raw.id]) { seen[raw.id] = true; out.push(normalize(raw, routeName)); }
    });
    (stopAlerts || []).forEach(function (raw) {
        if (!seen[raw.id]) { seen[raw.id] = true; out.push(normalize(raw, stopName)); }
    });
    return out;
}

function setRows(newRows) {
    rows = newRows;
    current = [];
}

function visible(list) {
    var dismissed = loadDismissed();
    return list.filter(function (a) { return !dismissed[a.id]; });
}

function bySeverity(list) {
    return list.map(function (a, i) { return { a: a, i: i }; })
        .sort(function (x, y) { return (y.a.severity - x.a.severity) || (x.i - y.i); })
        .map(function (x) { return x.a; });
}

function summary() {
    var dismissed = loadDismissed();
    var all = {};
    var counts = rows.map(function (list) {
        var n = 0;
        list.forEach(function (a) {
            if (dismissed[a.id]) return;
            all[a.id] = true;
            n++;
        });
        return Math.min(n, MAX_ROW_COUNT);
    });
    return { counts: counts, total: Math.min(Object.keys(all).length, MAX_TOTAL) };
}

function list(scope) {
    var source;
    if (scope >= 0) {
        source = rows[scope] || [];
    } else {
        var seen = {};
        source = [];
        rows.forEach(function (rowList) {
            rowList.forEach(function (a) {
                if (!seen[a.id]) { seen[a.id] = true; source.push(a); }
            });
        });
    }
    current = bySeverity(visible(source)).slice(0, P.MAX_ALERTS);
    return current;
}

function at(index) {
    return current[index] || null;
}

function dismissAt(index) {
    var alert = current[index];
    if (!alert) return;
    dismiss(alert);
    current.splice(index, 1);
}

module.exports = {
    ALERT_FIELDS: ALERT_FIELDS,
    ascii: ascii,
    clipBytes: clipBytes,
    toUtf8: toUtf8,
    forRow: forRow,
    setRows: setRows,
    summary: summary,
    list: list,
    at: at,
    dismissAt: dismissAt
};
