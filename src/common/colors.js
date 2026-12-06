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

var LEVELS = [0x00, 0x55, 0xAA, 0xFF];

var PROFILES = {
    badge:      { hue: 6, saturation: 1, brightness: 1.5 },
    background: { hue: 6, saturation: 0.3, brightness: 1, deflectOlive: true }
};

function toHSV(rgb) {
    var r = rgb[0] / 255, g = rgb[1] / 255, b = rgb[2] / 255;
    var max = Math.max(r, g, b), min = Math.min(r, g, b), d = max - min;
    var h = 0;
    if (d) {
        if (max === r) h = ((g - b) / d) % 6;
        else if (max === g) h = (b - r) / d + 2;
        else h = (r - g) / d + 4;
        h *= 60;
        if (h < 0) h += 360;
    }
    return { h: h, s: max ? d / max : 0, v: max };
}

var PALETTE = (function () {
    var colors = [];
    for (var r = 0; r < 4; r++) {
        for (var g = 0; g < 4; g++) {
            for (var b = 0; b < 4; b++) {
                var rgb = [LEVELS[r], LEVELS[g], LEVELS[b]];
                colors.push({ rgb: rgb, hsv: toHSV(rgb) });
            }
        }
    }
    return colors;
})();

function parseHex(hex) {
    var m = /^#?([0-9a-fA-F]{6})$/.exec(hex || "");
    if (!m) return null;
    var n = parseInt(m[1], 16);
    return [(n >> 16) & 0xFF, (n >> 8) & 0xFF, n & 0xFF];
}

function toHex(rgb) {
    return "#" + ((1 << 24) + (rgb[0] << 16) + (rgb[1] << 8) + rgb[2]).toString(16).slice(1).toUpperCase();
}

function neutralFor(avoid) {
    return avoid && avoid.toUpperCase() === "#000000" ? "#555555" : "#000000";
}

function isOlive(hsv) {
    return hsv.s >= 0.45 && hsv.v < 0.8 && hsv.h >= 45 && hsv.h <= 100;
}

var HUE_LOCK_DEGREES = 15;

function hueDistance(a, b) {
    var d = Math.abs(a - b);
    return d > 180 ? 360 - d : d;
}

function lockedHue(hueRef) {
    var rgb = parseHex(hueRef);
    if (!rgb) return null;
    var hsv = toHSV(rgb);
    return hsv.s >= 0.3 ? hsv.h : null;
}

function nearest(hex, profile, fallback, avoid, hueRef) {
    var rgb = parseHex(hex);
    if (!rgb) return fallback === undefined ? hex : fallback;
    var want = toHSV(rgb);
    var lock = want.s >= 0.15 ? lockedHue(hueRef) : null;
    var best = PALETTE[0];
    var bestDistance = Infinity;
    for (var i = 0; i < PALETTE.length; i++) {
        var q = PALETTE[i].hsv;
        if (lock !== null && (q.s < 0.3 || hueDistance(lock, q.h) > HUE_LOCK_DEGREES)) continue;
        var dh = Math.abs(want.h - q.h);
        if (dh > 180) dh = 360 - dh;
        dh /= 180;
        if (q.s === 0) dh = 0.15;
        var chroma = want.s * want.v;
        var d = profile.hue * 4 * dh * dh * chroma +
                profile.saturation * (want.s - q.s) * (want.s - q.s) +
                profile.brightness * (want.v - q.v) * (want.v - q.v);
        if (d < bestDistance) {
            bestDistance = d;
            best = PALETTE[i];
        }
    }
    if (profile.deflectOlive && isOlive(best.hsv)) {
        return neutralFor(avoid);
    }
    if (avoid && toHex(best.rgb) === avoid.toUpperCase()) {
        return neutralFor(avoid);
    }
    return toHex(best.rgb);
}

function toPebbleColor(hex, fallback) {
    return nearest(hex, PROFILES.badge, fallback);
}

function toPebbleBackground(hex, fallback, avoid, hueRef) {
    return nearest(hex, PROFILES.background, fallback, avoid, hueRef);
}

function normalize(color, fallback) {
    fallback = fallback || "#AAAAAA";
    if (!color) return fallback;
    if (color.charAt(0) !== "#") color = "#" + color;
    return /^#[0-9a-fA-F]{6}$/.test(color) ? color : fallback;
}

function toInt(hex) {
    return parseInt(hex.substring(1), 16);
}

function toGColor8(hex) {
    var rgb = parseHex(hex);
    return 0xC0 | ((rgb[0] >> 6) << 4) | ((rgb[1] >> 6) << 2) | (rgb[2] >> 6);
}

function darken(hex) {
    var rgb = parseHex(hex);
    return toHex(rgb.map(function (c) { return Math.round(c * 0.8); }));
}

module.exports = {
    toPebbleColor: toPebbleColor,
    toPebbleBackground: toPebbleBackground,
    normalize: normalize,
    toInt: toInt,
    toGColor8: toGColor8,
    darken: darken
};
