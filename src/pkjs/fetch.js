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

// emulator shenanigans
if (typeof fetch === "undefined") {
    globalThis.fetch = function (url, options) {
        options = options || {};
        return new Promise(function (resolve, reject) {
            var xhr = new XMLHttpRequest();
            xhr.open(options.method || "GET", String(url), true);
            Object.keys(options.headers || {}).forEach(function (name) {
                xhr.setRequestHeader(name, options.headers[name]);
            });
            xhr.onload = function () {
                resolve({
                    status: xhr.status,
                    text: function () { return Promise.resolve(xhr.responseText); }
                });
            };
            xhr.onerror = function () { reject(new TypeError("fetch failed: " + url)); };
            xhr.ontimeout = xhr.onerror;
            xhr.send(options.body === undefined ? null : options.body);
        });
    };
}
