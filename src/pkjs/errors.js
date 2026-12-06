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

// android error shim copied from sdk
if (typeof window !== "undefined" && window.addEventListener) {
    window.addEventListener("error", function (event) {
        if (event.error && event.error.stack) {
            console.error("" + event.error + "\n" + event.error.stack);
        }
    });
    window.addEventListener("unhandledrejection", function (event) {
        var reason = event.reason;
        console.error("Unhandled rejection: " + (reason && reason.stack ? reason.stack : reason));
    });
}
