# BB3+ debug log viewer

Web app for browsing the BB3+ debug log (`Debug/debug_*.jsonl`, see
`eez/src/bb3/debug_log.h` for the format) and for analyzing the module
communication.

## Start

Node.js 20 or newer, no packages to install:

```
node server.mjs
```

and open http://127.0.0.1:8080/. The server lists the debug logs of BB3+ and of
the simulator (`~/.bb3_plus/sd_card/Debug`, `~/.bb3_plus_sim_64bit/sd_card/Debug`,
`~/.bb3_plus_sim/sd_card/Debug`), so the browser needs no access to the local
files.

Options:

| option | |
|---|---|
| `--dir <folder>` | Debug folder (can be repeated), instead of the default ones |
| `--port <port>` | default 8080 |
| `--host <address>` | default 127.0.0.1, `0.0.0.0` to open the viewer from another computer (e.g. the server runs on BB3+) |

`npm start -- --dir <folder>` works too. Without the server, `public/index.html`
needs an HTTP server anyway (ES modules), the files can then be opened with
*Open files…* or dropped on the page.

## Debug log levels

The level is set with `DEBUg:LOG:LEVel <0-4>` (saved, so it applies also to the
next boot) and read with `DEBUg:LOG:LEVel?`:

| level | logged |
|---|---|
| 0 | nothing |
| 1 | firmware messages, MicroPython output, event queue events, module boot and errors |
| 2 | + every SCPI command and its result |
| 3 | + module communication: fields sent and received (a received field when it changes), forwarded SCPI commands, assets metadata |
| 4 | + module frames |

To get the module metadata (module field names and types, SCPI commands) the
level must be at least 3 at the module boot. Without it, the module field names
are taken from the field records.

## Log view

- Logs: the sessions (one run of the firmware, all the parts of it) in the
  Debug folders, the list is refreshed every 5 s. *Follow* reads the new records
  of the loaded session every second (also the next part) and keeps the list at
  the end; scrolled up, the list stays where it is and the *↓ new* button shows
  the number of the new records and goes to the end.
- Filters: text search (in the record text and the JSON, optionally a regular
  expression), module field (part of the field name or the tag number, shows the
  field records and the frames with the field), the maximum level, severity,
  category, slot, module record type and direction (Alt+click: only this value).
- Overview above the list: the number of the records in time (all and the
  shown ones, errors red and warnings orange at the top, the visible part of
  the list framed). Click: go to the time, drag: show only the time range,
  double click: clear the range.
- List: Δ ms is the time since the previous shown record. Arrow keys,
  Page Up/Down, Home and End move the selection.
- Details of the selected record:
  - frame: the decoded fields (click a field for its details) and the hex dump,
    the field and its bytes are highlighted together on hover, *compare* marks
    the fields that are new or changed since the previous frame of the same slot
    and direction (the unchanged ones are dimmed), *prev/next* go to the frames
    of the same slot and direction, *plot* shows the field values in the
    analysis
  - field record: the decoded value (SCPI chunks, power state, samples, list
    points, ...)
  - SCPI command: the output and the errors with their text (from the firmware
    sources, read by the server)

## Module analysis

Of all the records, or of the time range selected in the overview. From the
frames (level 4), from the field records where the level was 3.

- Modules: the module metadata (channels, module fields, SCPI commands and
  enums).
- Frames: per slot and direction the number of the frames, frames per second,
  bytes, the time between the frames (percentiles and histogram) and the fields
  in the frames (click: filter the log by the field).
- Fields: every field (slot, direction, channel) with the number of values and
  the last value; the chart of the selected one (power state: select the value)
  and its value changes. Wheel: zoom, drag: pan, double click: all, click: go to
  the record.
- Sample streams: the FIELD_SAMPLES streams (field and FIELD_STREAM generation)
  with the sample rate, the lost samples (gaps in the sequence numbers) and the
  chart of the samples.
- Module SCPI: the SCPI commands forwarded to the modules, assembled from the
  SCPI_REQUEST and SCPI_RESPONSE chunks, decoded with the module metadata, with
  the latency.

## Files

- `server.mjs`: the server (Node.js, no packages)
- `public/js/protocol.js`: module protocol (fields, values, module metadata),
  follows `eez-bb3plus-module-interface/bb3-module.h`; the module field values
  are decoded by the type in the metadata (boolean, int8 .. uint64, float,
  double, see `bb3-module.h`), without the metadata by their length
- `public/js/model.js`: loading, indexing and filtering of the records
- `public/js/detail.js`: details of the selected record, frame view
- `public/js/analysis.js`: module analysis
- `public/js/widgets.js`: virtual list, overview, chart (no libraries)
- `public/js/app.js`: the app
