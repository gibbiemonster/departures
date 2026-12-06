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

const path = require("path");

const base = {
    mode: "production",
    target: ["web", "es2017"],
    devtool: false,
    optimization: { minimize: false, concatenateModules: false },
    resolve: { extensions: [".js", ".json"] },
    performance: { hints: false },
    output: { globalObject: "this", chunkLoading: false }
};

const plugin = {
    ...base,
    name: "plugin",
    entry: path.resolve(__dirname, "src/plugin/index.js"),
    output: { ...base.output, path: __dirname, filename: "plugin.js" }
};

const pkjs = {
    ...base,
    name: "pkjs",
    entry: path.resolve(__dirname, "src/pkjs/index.js"),
    devtool: "source-map",
    output: { ...base.output, path: path.resolve(__dirname, "build"), filename: "pebble-js-app.js" }
};

module.exports = [pkjs, plugin];
