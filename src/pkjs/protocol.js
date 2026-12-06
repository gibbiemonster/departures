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

var protocol = require("../common/protocol.json");

var flat = {};

Object.keys(protocol).forEach(function (name) {
    var value = protocol[name];
    if (typeof value === "number") {
        flat[name] = value;
    } else if (Array.isArray(value)) {
        value.forEach(function (item, i) { flat[name + "_" + item] = i; });
        flat[name + "_COUNT"] = value.length;
    } else if (value && typeof value === "object") {
        Object.keys(value).forEach(function (key) {
            var field = value[key];
            if (typeof field === "object") {
                flat[name + "_" + key + "_SHIFT"] = field.shift;
                flat[name + "_" + key + "_MASK"] = (1 << field.bits) - 1;
            } else {
                flat[name + "_" + key] = field;
            }
        });
    }
});

flat.pack = function (field, value) {
    return (value & flat[field + "_MASK"]) << flat[field + "_SHIFT"];
};

module.exports = flat;
