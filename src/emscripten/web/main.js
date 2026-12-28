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
// in its own threads. This page shows it in 3D (front-panel.js) and passes the
// display, the user switches, the knob of the encoder and the keyboard to it,
// changes the modules in the slots and the loads on them, and has the console: the serial SCPI
// interface of BB3+.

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
// The front panel

var frontPanel = null;

try {
    frontPanel = new FrontPanel(canvasElement, {
        onDisplayPointer: function (x, y, pressed, isPinch) {
            (isPinch ? Module._onShiftPointerEvent : Module._onPointerEvent)(x, y, pressed ? 1 : 0);
        },
        // The mouse wheel over the display is the encoder too, but a list scrolls
        // with it as in other programs.
        onDisplayWheel: function (steps) {
            Module._onMouseWheelEvent(steps, 0);
        },
        onDisplayClick: function () {
            Module._bb3_web_page_click_knob();
        },
        onUserSwitch: function (index, pressed) {
            Module._bb3_web_page_set_user_switch(index, pressed ? 1 : 0);
        },
        onKnobTurn: function (detents) {
            Module._bb3_web_page_turn_knob(detents);
        },
        onKnobClick: function () {
            Module._bb3_web_page_click_knob();
        }
    });

    // off by default: only the front is seen. The rest of the enclosure is loaded when
    // it is turned on for the first time.
    var isRearLoaded = false;
    document.getElementById("rotation-toggle").addEventListener("change", function (event) {
        frontPanel.setRotation(event.target.checked);
        if (event.target.checked && !isRearLoaded) {
            isRearLoaded = true;
            frontPanel.loadEnclosure("enclosure-rear.mesh").catch(function (error) {
                isRearLoaded = false;
                consoleAppend("The rear of the enclosure is not loaded: " + error, "error");
            });
        }
    });

    frontPanel.loadEnclosure("enclosure.mesh").catch(function (error) {
        consoleAppend("The enclosure is not loaded: " + error, "error");
    });

    // the modules in 3D: { file: "module-<library>.wasm", mesh }
    fetch("modules.json")
        .then(function (response) {
            return response.json();
        })
        .then(function (modules) {
            modules.forEach(function (item) {
                if (item.mesh) {
                    var library = item.file.replace(/^module-/, "").replace(/\.wasm$/, "");
                    frontPanel.loadModule(library, item.mesh).catch(function (error) {
                        consoleAppend("The picture of a module is not loaded: " + error, "error");
                    });
                }
            });
        })
        .catch(function (error) {
            consoleAppend("modules.json is not loaded: " + error, "error");
        });
} catch (error) {
    setStatus(error.message, true);
}

function drawFrame() {
    if (running) {
        Module._bb3_web_page_update_display();
        updateSlots();
        if (frontPanel) {
            frontPanel.setKnobPosition(Module._bb3_web_page_get_knob_position());
        }
    }
    if (frontPanel) {
        frontPanel.draw();
        requestAnimationFrame(drawFrame);
    }
}

requestAnimationFrame(drawFrame);

////////////////////////////////////////////////////////////////////////////////
// The screenshots: the display in its own size, or BB3+ with its enclosure

var copyDisplayElement = document.getElementById("copy-display");
var copyEnclosureElement = document.getElementById("copy-enclosure");
var COPIED_TIME_MS = 1500;

// the last picture of the display: { pixels, width, height }
var displayFrame = null;

function getDisplayPicture() {
    var canvas = document.createElement("canvas");
    canvas.width = displayFrame.width;
    canvas.height = displayFrame.height;
    var context = canvas.getContext("2d");
    var image = context.createImageData(canvas.width, canvas.height);
    image.data.set(displayFrame.pixels);
    for (var i = 3; i < image.data.length; i += 4) {
        image.data[i] = 255;
    }
    context.putImageData(image, 0, 0);
    return canvas;
}

function getPng(canvas) {
    return new Promise(function (resolve, reject) {
        canvas.toBlob(function (blob) {
            if (blob) {
                resolve(blob);
            } else {
                reject(new Error("no PNG"));
            }
        }, "image/png");
    });
}

// getPicture returns a canvas
function initCopyButton(button, getPicture) {
    var text = button.textContent;
    var timer;
    button.addEventListener("click", function () {
        // what this throws is reported as the other errors
        new Promise(function (resolve) {
            // the promise and not the PNG: Safari allows the write only in the click
            resolve(navigator.clipboard.write([new ClipboardItem({ "image/png": getPng(getPicture()) })]));
        })
            .then(function () {
                // the button keeps its width
                button.style.minWidth = button.offsetWidth + "px";
                button.textContent = "Copied";
                clearTimeout(timer);
                timer = setTimeout(function () {
                    button.textContent = text;
                }, COPIED_TIME_MS);
            })
            .catch(function (error) {
                consoleAppend("The screenshot is not copied: " + error.message, "error");
            });
    });
}

initCopyButton(copyDisplayElement, getDisplayPicture);
initCopyButton(copyEnclosureElement, function () {
    return frontPanel.getPicture();
});

////////////////////////////////////////////////////////////////////////////////
// The modules in the slots. They can be changed while BB3+ runs.

var slotSelects = [];
// module type -> { type, library, name, width, leds }
var moduleTypes = {};

function getSlotType(slotIndex) {
    return Module._bb3_web_page_get_slot_module_type(slotIndex);
}

// Called when BB3+ has booted.
function initSlots() {
    var types = JSON.parse(Module.ccall("bb3_web_page_get_module_types", "string", [], []));
    var sizePtr = Module._malloc(8);
    types.forEach(function (type) {
        moduleTypes[type.type] = type;
        var pixels = Module._bb3_web_page_get_module_mask(type.type, sizePtr);
        if (pixels) {
            var width = Module.HEAP32[sizePtr >> 2];
            var height = Module.HEAP32[(sizePtr >> 2) + 1];
            // a copy, not shared between the threads
            type.mask = { width: width, height: height, pixels: Uint8Array.from(Module.HEAPU8.subarray(pixels, pixels + width * height * 4)) };
        }
    });
    Module._free(sizePtr);
    if (frontPanel) {
        frontPanel.setModuleTypes(types);
    }

    initLoadPanel();

    var numSlots = Module._bb3_web_page_get_num_slots();
    for (var i = 0; i < numSlots; i++) {
        addSlotSelect(i, types);
        if (frontPanel) {
            frontPanel.setSlot(i, getSlotType(i), false);
        }
    }
}

function addSlotSelect(slotIndex, types) {
    var label = document.createElement("label");
    label.append("Slot " + (slotIndex + 1));
    var select = document.createElement("select");
    select.id = "slot-" + (slotIndex + 1);

    function addOption(type, name) {
        var option = document.createElement("option");
        option.value = type;
        option.textContent = name;
        select.append(option);
        return option;
    }
    addOption(0, "Empty");
    types.forEach(function (type) {
        // the names end with " Sim", it is clear here
        var option = addOption(type.type, type.name.replace(/ Sim$/, ""));
        if (!Module._bb3_web_page_fits_in_slot(slotIndex, type.type)) {
            option.disabled = true;
        }
    });

    select.addEventListener("change", function () {
        Module._bb3_web_page_set_slot_module_type(slotIndex, parseInt(select.value));
        saveFiles();
    });
    label.append(select);

    var loadButton = document.createElement("button");
    loadButton.type = "button";
    loadButton.id = "load-" + (slotIndex + 1);
    loadButton.textContent = "Load";
    loadButton.title = "The load on the terminals of slot " + (slotIndex + 1);
    loadButton.hidden = true;
    loadButton.addEventListener("click", function () {
        showLoadPanel(loadSlot == slotIndex ? -1 : slotIndex);
    });

    var slot = document.createElement("div");
    slot.className = "slot";
    slot.append(label, loadButton);
    document.getElementById("slots").append(slot);
    slotSelects.push(select);
    loadButtons.push(loadButton);
}

// Called for every frame of the page.
function updateSlots() {
    slotSelects.forEach(function (select, slotIndex) {
        var type = getSlotType(slotIndex);
        if (frontPanel) {
            frontPanel.setSlot(slotIndex, type, true);
            frontPanel.setLeds(slotIndex, Module._bb3_web_page_get_slot_leds(slotIndex));
        }

        // a type that is not in the list, e.g. a module without firmware, is shown
        // as nothing
        if (select.value != String(type) && !(select.selectedIndex == -1 && moduleTypes[type] === undefined && type != 0)) {
            select.value = type;
        }
        var coveringSlot = Module._bb3_web_page_get_covering_slot(slotIndex);
        var disabled = coveringSlot != -1 || !running;
        if (select.disabled != disabled) {
            select.disabled = disabled;
            select.title = coveringSlot != -1 ? "Covered by the module in slot " + (coveringSlot + 1) : "";
        }

        var hasLoad = Module._bb3_web_page_has_power_output(slotIndex) != 0;
        if (loadButtons[slotIndex].hidden == hasLoad) {
            loadButtons[slotIndex].hidden = !hasLoad;
            if (!hasLoad && loadSlot == slotIndex) {
                showLoadPanel(-1);
            }
        }
    });
    if (loadSlot != -1 && performance.now() - loadUpdateTime >= LOAD_UPDATE_INTERVAL_MS) {
        updateLoadPanel();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The load panel: the load on the terminals of a slot with its parameters

var LOAD_UPDATE_INTERVAL_MS = 200;

var loadPanelElement = document.getElementById("load-panel");
var loadTypeElement = document.getElementById("load-type");
var loadConnectedElement = document.getElementById("load-connected");
var loadParamsElement = document.getElementById("load-params");
var loadValuesElement = document.getElementById("load-values");

var loadButtons = [];
// [{ name, params: [{ name, unit, min, max, options }, ...] }, ...]
var loadTypes = [];
// the slot of the panel, -1 if it is closed
var loadSlot = -1;
var loadUpdateTime = 0;
// the type and the parameters that have the inputs, and the inputs: index -> element
var shownLoadParams = "";
var loadInputs = {};

function initLoadPanel() {
    loadTypes = JSON.parse(Module.ccall("bb3_web_page_get_load_types", "string", [], []));
    loadTypes.forEach(function (type, i) {
        loadTypeElement.append(new Option(type.name, i));
    });
}

function showLoadPanel(slotIndex) {
    loadSlot = slotIndex;
    loadPanelElement.hidden = slotIndex == -1;
    loadButtons.forEach(function (button, i) {
        button.classList.toggle("open", i == slotIndex);
    });
    if (slotIndex != -1) {
        document.getElementById("load-title").textContent = "Load of slot " + (slotIndex + 1);
        // new inputs: an old one can have the focus and a value that is not entered yet
        shownLoadParams = "";
        updateLoadPanel();
    }
}

function addLoadInput(type, index) {
    var param = loadTypes[type].params[index];
    var input;
    if (param.options) {
        input = document.createElement("select");
        param.options.forEach(function (name, i) {
            input.append(new Option(name, i));
        });
    } else {
        input = document.createElement("input");
        input.type = "number";
        input.step = "any";
        input.min = param.min;
        input.max = param.max;
        input.title = param.min + " to " + param.max + " " + param.unit;
        input.placeholder = "open";
    }
    input.addEventListener("change", function () {
        if (running && loadSlot != -1 && input.value !== "") {
            Module._bb3_web_page_set_load_param(loadSlot, type, index, parseFloat(input.value));
        }
        updateLoadPanel(input);
    });
    loadInputs[index] = input;

    var unit = document.createElement("span");
    unit.textContent = param.unit;
    var label = document.createElement("label");
    label.className = "load-row";
    label.append(param.name, input, unit);
    loadParamsElement.append(label);
}

function formatLoadNumber(value, decimals, unit) {
    // without the minus of -0.000
    return value.toFixed(decimals).replace(/^-(0\.0*)$/, "$1") + " " + unit;
}

function addLoadValue(name, text) {
    var term = document.createElement("dt");
    term.textContent = name;
    var value = document.createElement("dd");
    value.textContent = text;
    loadValuesElement.append(term, value);
}

// Shows the state of the load. An input that is being edited keeps its text, unless it
// is changedInput.
function updateLoadPanel(changedInput) {
    if (!running || loadSlot == -1) {
        return;
    }
    loadUpdateTime = performance.now();
    var state = JSON.parse(Module.ccall("bb3_web_page_get_load_state", "string", ["number"], [loadSlot]));

    if (document.activeElement != loadTypeElement) {
        loadTypeElement.value = state.type;
    }
    loadConnectedElement.checked = state.isConnected;

    var params = JSON.stringify([state.type, state.isParamUsed]);
    if (shownLoadParams != params) {
        shownLoadParams = params;
        loadInputs = {};
        loadParamsElement.replaceChildren();
        state.isParamUsed.forEach(function (isUsed, index) {
            if (isUsed) {
                addLoadInput(state.type, index);
            }
        });
    }
    Object.keys(loadInputs).forEach(function (index) {
        var input = loadInputs[index];
        var value = state.params[index] === null ? "" : String(state.params[index]);
        if (input.value !== value && (input == changedInput || input != document.activeElement)) {
            input.value = value;
        }
    });

    loadValuesElement.replaceChildren();
    addLoadValue("Voltage", formatLoadNumber(state.voltage, 3, "V"));
    addLoadValue("Current", Math.abs(state.current) < 0.1 ? formatLoadNumber(state.current * 1000, 3, "mA") : formatLoadNumber(state.current, 4, "A"));
    addLoadValue("Power", formatLoadNumber(state.voltage * state.current, 3, "W"));
    state.values.forEach(function (value) {
        addLoadValue(value.name, value.text);
    });
}

loadTypeElement.addEventListener("change", function () {
    if (running && loadSlot != -1) {
        Module._bb3_web_page_set_load_type(loadSlot, parseInt(loadTypeElement.value));
        updateLoadPanel();
    }
});

loadConnectedElement.addEventListener("change", function () {
    if (running && loadSlot != -1) {
        Module._bb3_web_page_set_load_connected(loadSlot, loadConnectedElement.checked ? 1 : 0);
        updateLoadPanel();
    }
});

document.getElementById("load-reset").addEventListener("click", function () {
    if (running && loadSlot != -1) {
        Module._bb3_web_page_reset_load(loadSlot);
        updateLoadPanel();
    }
});

document.getElementById("load-close").addEventListener("click", function () {
    showLoadPanel(-1);
});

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

function stop() {
    running = false;
    consoleInputElement.disabled = true;
    consoleSendElement.disabled = true;
    slotSelects.forEach(function (select) {
        select.disabled = true;
    });
    showLoadPanel(-1);
    loadButtons.forEach(function (button) {
        button.disabled = true;
    });
    if (frontPanel) {
        frontPanel.setEnabled(false);
    }
}

var Module = {
    // the picture of the display, see web-page-library.js
    onDisplayFrame: function (pixels, width, height) {
        displayFrame = { pixels: pixels, width: width, height: height };
        copyDisplayElement.disabled = false;
        if (frontPanel) {
            copyEnclosureElement.disabled = false;
            frontPanel.setDisplayPicture(pixels, width, height);
        }
    },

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

        setInterval(saveFiles, SAVE_FILES_INTERVAL_MS);

        var bootTimer = setInterval(function () {
            if (!running) {
                clearInterval(bootTimer);
            } else if (Module._bb3_web_page_is_booted()) {
                clearInterval(bootTimer);
                setStatus("Running");
                initSlots();
                if (frontPanel) {
                    frontPanel.setEnabled(true);
                }
                consoleInputElement.disabled = false;
                consoleSendElement.disabled = false;
            }
        }, 100);
    },

    // BB3+ is shut down or restarted
    onExit: function () {
        stop();
        saveFiles(function () {
            setStatus("Stopped. Reload the page to start it again.");
        });
    },

    onAbort: function (what) {
        stop();
        setStatus("Failed: " + what, true);
    }
};

if (!window.crossOriginIsolated) {
    // the threads of BB3+ need SharedArrayBuffer
    setStatus("This page must be served with the Cross-Origin-Opener-Policy: same-origin and Cross-Origin-Embedder-Policy: require-corp headers (see serve.py).", true);
}
