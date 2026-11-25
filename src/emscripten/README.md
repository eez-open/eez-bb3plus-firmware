# BB3+ web simulator

The BB3+ simulator built with [Emscripten](https://emscripten.org), so it runs in a web browser. It is the same
code as the desktop simulator (`src/simulator`): the BB3+ application, the EEZ Framework and the simulator builds
of the modules. Everything that is only for this build is in this folder.

## Build

The Emscripten SDK (emsdk) and CMake are needed. On Windows the build runs in WSL.

```
./build.sh
```

`build.sh` takes the SDK from `$EMSDK`, or from `~/emsdk`. It does this:

```
emcmake cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The result is the folder `build/web`:

| File | |
| --- | --- |
| `index.html`, `main.css`, `main.js` | the web page (from `web/`) |
| `bb3-plus.js`, `bb3-plus.wasm` | BB3+ |
| `module-*.wasm` | the modules |
| `modules.json` | the list of the module files, the page loads them from it |

## Run

```
python3 serve.py
```

and open <http://localhost:8080/>. On Windows `serve.py` can run in Windows or in WSL.

The folder can be served by any web server, but it must send these two headers, because the threads of BB3+ need
`SharedArrayBuffer`, which a browser gives only to such a page:

```
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

The page has the simulator window (the front panel with the display) and a console. The console is the serial
SCPI interface of BB3+: type a SCPI command and press Enter. The mouse wheel is the encoder and the middle mouse
button is its switch. The keyboard goes to BB3+ while the simulator has the focus.

The first time it starts with DCP405+ in the slots 1 and 2 and MIO168+ in the slot 3 (`DEFAULT_SLOT_TYPES` in
`pre.js`). The module of a slot is selected with the `#1` to `#5` buttons of the front panel; reload the page to
apply the change. The settings, the files of the storage and the EEPROM contents of the modules are kept by the browser
(IndexedDB), for each site (address and port) separately.

## Modules

`modules.cmake` builds the modules. Each one is the folder of the simulator build of a module: the `CMakeLists.txt`
that makes the module library (`module-<name>.dll`, `.so`) for the desktop simulator. The same file is used here,
without changes, to make `module-<name>.wasm`. The default list is DCP405+, MIO168+ and the demo PSU example, all in
`modules`. Another list is given with `BB3_WEB_MODULES`:

```
emcmake cmake -S . -B build "-DBB3_WEB_MODULES=/path/to/module-a/simulator;/path/to/module-b/simulator"
```

The list stays in `CMakeCache.txt` of the build folder; `-UBB3_WEB_MODULES` goes back to the default list. A folder
of the list without a `CMakeLists.txt` stops the configuration with an error.

In the desktop simulator a module is a shared library loaded into the BB3+ process. Here a module is a WebAssembly
module of its own, and BB3+ makes one instance of it for each slot with that module. So every slot has a module
with its own memory, like the processor of a real module, and the same module type can be in several slots. The
frames are exchanged through the same `bb3_module_library_t` functions as in the desktop simulator.

A module needs nothing for this build if it uses the helpers of `bb3-module-sim.c` (the time, the module instance,
the EEPROM file). There is no simulated mainboard here: `init` gets the slot and a NULL board.
What a module can use besides them: the C library without files, sockets and threads; `printf`
goes to the console of the page.

## How it works

| File | |
| --- | --- |
| `CMakeLists.txt`, `modules.cmake` | the build |
| `module-bridge-wasm.cpp` | the modules: replaces `src/bb3/module/module-bridge-local.cpp` of the desktop simulator |
| `module-host.js` | makes the instances of the modules and calls them, gives them the clock, `printf` and the files |
| `web-page.cpp`, `web-page-library.js` | the functions the web page calls: the display, the keyboard, the console |
| `pre.js` | before BB3+ starts: the kept files (`/data`) and the module files (`/modules`) |
| `web/` | the web page |
| `serve.py` | a web server for local use |

- **Threads.** BB3+ is built with `-pthread`, its threads are real threads (web workers), as in the desktop
  simulator. `main()` runs in its own thread (`PROXY_TO_PTHREAD`), so the main thread of the page never waits.
- **Display.** There is no SDL window. The page asks for the last finished frame on every animation frame and
  draws it on the canvas (`bb3_web_page_draw_frame`).
- **Modules.** An instance of a WebAssembly module belongs to the thread that made it, so each module instance has
  a thread that makes all the calls into it. `transmit_start` gives the frame to that thread and `transmit_poll`
  gets the result.
- **Files.** `/data` is kept in IndexedDB; the page saves the changes every few seconds.

## Not available

- The network: the SCPI server, the debugger of EEZ Studio, MQTT and NTP (a web page has no sockets).
- The sound.
