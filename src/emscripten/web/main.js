/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// The page of the BB3+ web simulator. BB3+ (bb3-plus.js, bb3-plus.wasm) runs
// in its own threads. This page draws its display on the canvas, passes the
// mouse, the mouse wheel (the encoder) and the keyboard to it, and has the
// console: the serial SCPI interface of BB3+.

"use strict";

var statusElement = document.getElementById("status");
var canvasElement = document.getElementById("canvas");
var consoleOutputElement = document.getElementById("console-output");
var consoleFormElement = document.getElementById("console-form");
var consoleInputElement = document.getElementById("console-input");
var consoleSendElement = document.getElementById("console-send");

// how often the changed files are saved in the browser
var SAVE_FILES_INTERVAL_MS = 3000;

var running = false;

function setStatus(text, isError) {
    statusElement.textContent = text;
    statusElement.className = isError ? "error" : "";
}

////////////////////////////////////////////////////////////////////////////////
// The console

var MAX_CONSOLE_LINES = 1000;

function consoleAppend(text, className) {
    var atEnd = consoleOutputElement.scrollTop + consoleOutputElement.clientHeight >= consoleOutputElement.scrollHeight - 4;

    var line = document.createElement("div");
    line.textContent = text;
    if (className) {
        line.className = className;
    }
    consoleOutputElement.appendChild(line);

    while (consoleOutputElement.childElementCount > MAX_CONSOLE_LINES) {
        consoleOutputElement.removeChild(consoleOutputElement.firstChild);
    }

    if (atEnd) {
        consoleOutputElement.scrollTop = consoleOutputElement.scrollHeight;
    }
}

var consoleHistory = [];
var consoleHistoryPosition = 0;

consoleFormElement.addEventListener("submit", function (event) {
    event.preventDefault();
    var text = consoleInputElement.value.trim();
    if (!running || !text) {
        return;
    }
    consoleAppend("> " + text, "input");
    Module.ccall("bb3_web_page_console_input", null, ["string"], [text + "\n"]);

    if (consoleHistory[consoleHistory.length - 1] != text) {
        consoleHistory.push(text);
    }
    consoleHistoryPosition = consoleHistory.length;
    consoleInputElement.value = "";
});

consoleInputElement.addEventListener("keydown", function (event) {
    if (event.key == "ArrowUp" && consoleHistoryPosition > 0) {
        consoleInputElement.value = consoleHistory[--consoleHistoryPosition];
        event.preventDefault();
    } else if (event.key == "ArrowDown" && consoleHistoryPosition < consoleHistory.length) {
        consoleHistoryPosition++;
        consoleInputElement.value = consoleHistoryPosition < consoleHistory.length ? consoleHistory[consoleHistoryPosition] : "";
        event.preventDefault();
    }
});

////////////////////////////////////////////////////////////////////////////////
// The display

function drawFrame() {
    if (!running) {
        return;
    }
    Module._bb3_web_page_draw_frame();
    requestAnimationFrame(drawFrame);
}

////////////////////////////////////////////////////////////////////////////////
// The mouse and the mouse wheel

var pointerPressed = false;

function sendPointerEvent(event) {
    if (!running) {
        return;
    }
    // the canvas is scaled to fit the page
    var rect = canvasElement.getBoundingClientRect();
    var x = Math.round(((event.clientX - rect.left) * canvasElement.width) / rect.width);
    var y = Math.round(((event.clientY - rect.top) * canvasElement.height) / rect.height);
    Module._onPointerEvent(x, y, pointerPressed ? 1 : 0);
}

canvasElement.addEventListener("pointerdown", function (event) {
    canvasElement.focus();
    if (event.button == 0) {
        pointerPressed = true;
        canvasElement.setPointerCapture(event.pointerId);
    } else if (event.button == 1 && running) {
        // the middle button is the encoder switch
        Module._onMouseWheelEvent(0, 1);
    }
    sendPointerEvent(event);
    event.preventDefault();
});

canvasElement.addEventListener("pointermove", sendPointerEvent);

function onPointerUp(event) {
    if (event.button == 0 || event.type == "pointercancel") {
        pointerPressed = false;
    }
    sendPointerEvent(event);
}

canvasElement.addEventListener("pointerup", onPointerUp);
canvasElement.addEventListener("pointercancel", onPointerUp);

canvasElement.addEventListener("contextmenu", function (event) {
    event.preventDefault();
});

// The mouse wheel is the encoder: one step for a notch of the wheel (100
// pixels, or 3 lines)
var wheelRemainder = 0;

canvasElement.addEventListener(
    "wheel",
    function (event) {
        event.preventDefault();
        if (!running) {
            return;
        }
        var notches = event.deltaMode == WheelEvent.DOM_DELTA_PIXEL ? event.deltaY / 100 : event.deltaMode == WheelEvent.DOM_DELTA_LINE ? event.deltaY / 3 : event.deltaY;
        // down is negative for the encoder
        wheelRemainder -= notches;
        var steps = Math.trunc(wheelRemainder);
        if (steps != 0) {
            wheelRemainder -= steps;
            Module._onMouseWheelEvent(Math.max(-99, Math.min(99, steps)), 0);
        }
    },
    { passive: false }
);

////////////////////////////////////////////////////////////////////////////////
// The keyboard: KeyboardEvent.code to the USB HID usage of the key

var KEY_CODES = {
    Enter: 0x28, Escape: 0x29, Backspace: 0x2a, Tab: 0x2b, Space: 0x2c,
    Minus: 0x2d, Equal: 0x2e, BracketLeft: 0x2f, BracketRight: 0x30, Backslash: 0x31,
    Semicolon: 0x33, Quote: 0x34, Backquote: 0x35, Comma: 0x36, Period: 0x37, Slash: 0x38,
    CapsLock: 0x39, PrintScreen: 0x46, ScrollLock: 0x47, Pause: 0x48,
    Insert: 0x49, Home: 0x4a, PageUp: 0x4b, Delete: 0x4c, End: 0x4d, PageDown: 0x4e,
    ArrowRight: 0x4f, ArrowLeft: 0x50, ArrowDown: 0x51, ArrowUp: 0x52,
    NumLock: 0x53, NumpadDivide: 0x54, NumpadMultiply: 0x55, NumpadSubtract: 0x56, NumpadAdd: 0x57,
    NumpadEnter: 0x58, Numpad0: 0x62, NumpadDecimal: 0x63, IntlBackslash: 0x64
};

(function () {
    var i;
    for (i = 0; i < 26; i++) {
        KEY_CODES["Key" + String.fromCharCode(65 + i)] = 0x04 + i;
    }
    for (i = 1; i <= 9; i++) {
        KEY_CODES["Digit" + i] = 0x1e + i - 1;
        KEY_CODES["Numpad" + i] = 0x59 + i - 1;
    }
    KEY_CODES["Digit0"] = 0x27;
    for (i = 1; i <= 12; i++) {
        KEY_CODES["F" + i] = 0x3a + i - 1;
    }
})();

var KEY_MOD_LCTRL = 1 << 0;
var KEY_MOD_LSHIFT = 1 << 1;
var KEY_MOD_LALT = 1 << 2;

canvasElement.addEventListener("keydown", function (event) {
    var code = KEY_CODES[event.code];
    if (!running || !code) {
        return;
    }
    // Tab stays in the simulator while it has the focus
    event.preventDefault();
    var mod = (event.ctrlKey ? KEY_MOD_LCTRL : 0) | (event.shiftKey ? KEY_MOD_LSHIFT : 0) | (event.altKey ? KEY_MOD_LALT : 0);
    Module._bb3_web_page_on_key_down(mod, code);
});

////////////////////////////////////////////////////////////////////////////////
// The files BB3+ keeps (the settings, the storage) are saved in the browser

function saveFiles(callback) {
    if (Module.bb3SaveFiles) {
        Module.bb3SaveFiles(callback);
    } else if (callback) {
        callback();
    }
}

document.addEventListener("visibilitychange", function () {
    if (document.visibilityState == "hidden") {
        saveFiles();
    }
});

////////////////////////////////////////////////////////////////////////////////

var Module = {
    canvas: canvasElement,

    print: function (text) {
        consoleAppend(text);
    },

    printErr: function (text) {
        console.error(text);
        consoleAppend(text, "error");
    },

    setStatus: function (text) {
        if (text) {
            setStatus(text);
        }
    },

    onRuntimeInitialized: function () {
        running = true;
        setStatus("Starting...");

        canvasElement.width = Module._bb3_web_page_get_display_width();
        canvasElement.height = Module._bb3_web_page_get_display_height();

        requestAnimationFrame(drawFrame);
        setInterval(saveFiles, SAVE_FILES_INTERVAL_MS);

        var bootTimer = setInterval(function () {
            if (!running) {
                clearInterval(bootTimer);
            } else if (Module._bb3_web_page_is_booted()) {
                clearInterval(bootTimer);
                setStatus("Running");
                consoleInputElement.disabled = false;
                consoleSendElement.disabled = false;
            }
        }, 100);
    },

    // BB3+ is shut down or restarted
    onExit: function () {
        running = false;
        consoleInputElement.disabled = true;
        consoleSendElement.disabled = true;
        saveFiles(function () {
            setStatus("Stopped. Reload the page to start it again.");
        });
    },

    onAbort: function (what) {
        running = false;
        setStatus("Failed: " + what, true);
    }
};

if (!window.crossOriginIsolated) {
    // the threads of BB3+ need SharedArrayBuffer
    setStatus("This page must be served with the Cross-Origin-Opener-Policy: same-origin and Cross-Origin-Embedder-Policy: require-corp headers (see serve.py).", true);
}
