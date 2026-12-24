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

// A push port client (src/bb3/push/push_protocol.h): the frames it got and
// the SCPI command lines it sends.

import net from "node:net";
import { setTimeout as sleep } from "node:timers/promises";

export const FRAME_SCPI_OUTPUT = 1;
export const FRAME_SCPI_DONE = 2;
export const FRAME_FIELD_CATALOG = 5;
export const FRAME_DISPLAY = 9;

export const DISPLAY_FLAG_ON = 1 << 0;
export const DISPLAY_ENCODING_RAW = 0;
export const DISPLAY_ENCODING_QOI = 1;

const QOI_END_MARKER = Buffer.from([0, 0, 0, 0, 0, 0, 0, 1]);

// A QOI image (https://qoiformat.org) with 3 channels: { width, height,
// pixels } (3 bytes each, R, G, B).
export function decodeQoi(data) {
    if (data.toString("latin1", 0, 4) !== "qoif" || data[12] !== 3) {
        throw new Error("QOI: not a QOI image of 3 channels");
    }
    if (!data.subarray(data.length - 8).equals(QOI_END_MARKER)) {
        throw new Error("QOI: no end marker");
    }
    const width = data.readUInt32BE(4);
    const height = data.readUInt32BE(8);
    const pixels = Buffer.alloc(width * height * 3);
    // the seen pixels, R, G, B, A
    const index = new Uint8Array(64 * 4);
    const end = data.length - 8;
    let p = 14;
    let r = 0;
    let g = 0;
    let b = 0;
    let a = 255;
    let run = 0;
    for (let i = 0; i < width * height; i++) {
        if (run > 0) {
            run--;
        } else {
            if (p >= end) {
                throw new Error("QOI: the chunks end before the last pixel");
            }
            const b1 = data[p++];
            if (b1 === 0xfe) {
                r = data[p++];
                g = data[p++];
                b = data[p++];
            } else if (b1 === 0xff) {
                r = data[p++];
                g = data[p++];
                b = data[p++];
                a = data[p++];
            } else if ((b1 & 0xc0) === 0x00) {
                r = index[b1 * 4];
                g = index[b1 * 4 + 1];
                b = index[b1 * 4 + 2];
                a = index[b1 * 4 + 3];
            } else if ((b1 & 0xc0) === 0x40) {
                r = (r + ((b1 >> 4) & 3) - 2) & 0xff;
                g = (g + ((b1 >> 2) & 3) - 2) & 0xff;
                b = (b + (b1 & 3) - 2) & 0xff;
            } else if ((b1 & 0xc0) === 0x80) {
                const b2 = data[p++];
                const dg = (b1 & 0x3f) - 32;
                r = (r + dg - 8 + (b2 >> 4)) & 0xff;
                g = (g + dg) & 0xff;
                b = (b + dg - 8 + (b2 & 0x0f)) & 0xff;
            } else {
                run = b1 & 0x3f;
            }
            const k = ((r * 3 + g * 5 + b * 7 + a * 11) % 64) * 4;
            index[k] = r;
            index[k + 1] = g;
            index[k + 2] = b;
            index[k + 3] = a;
        }
        pixels[i * 3] = r;
        pixels[i * 3 + 1] = g;
        pixels[i * 3 + 2] = b;
    }
    if (p !== end) {
        throw new Error(`QOI: ${end - p} bytes after the last pixel`);
    }
    return { width, height, pixels };
}

// the pixels of a rectangle of FRAME_DISPLAY, 3 bytes each (R, G, B)
export function decodeDisplayRect(rect) {
    if (rect.encoding === DISPLAY_ENCODING_RAW) {
        if (rect.data.length !== rect.w * rect.h * 3) {
            throw new Error(`raw rectangle ${rect.w} x ${rect.h} with ${rect.data.length} bytes`);
        }
        return rect.data;
    }
    if (rect.encoding === DISPLAY_ENCODING_QOI) {
        const image = decodeQoi(rect.data);
        if (image.width !== rect.w || image.height !== rect.h) {
            throw new Error(`QOI image ${image.width} x ${image.height} in a rectangle ${rect.w} x ${rect.h}`);
        }
        return image.pixels;
    }
    throw new Error(`unknown encoding ${rect.encoding}`);
}

// FRAME_DISPLAY: { width, height, frame, flags, rects: [{ x, y, w, h,
// encoding, data }], size (bytes of the payload) }
export function parseDisplayFrame(payload) {
    const result = {
        size: payload.length,
        width: payload.readUInt16LE(0),
        height: payload.readUInt16LE(2),
        frame: payload.readUInt32LE(4),
        flags: payload[8],
        rects: []
    };
    const count = payload.readUInt16LE(9);
    let offset = 11;
    for (let i = 0; i < count; i++) {
        const size = payload.readUInt32LE(offset + 9);
        result.rects.push({
            x: payload.readUInt16LE(offset),
            y: payload.readUInt16LE(offset + 2),
            w: payload.readUInt16LE(offset + 4),
            h: payload.readUInt16LE(offset + 6),
            encoding: payload[offset + 8],
            data: payload.subarray(offset + 13, offset + 13 + size)
        });
        offset += 13 + size;
    }
    if (offset !== payload.length) {
        throw new Error(`FRAME_DISPLAY: ${payload.length} bytes, the rectangles end at ${offset}`);
    }
    return result;
}

// The image of the display a client keeps: the rectangles of the frames
// copied into it. pixels: width * height pixels of 3 bytes (R, G, B).
export class DisplayImage {
    constructor() {
        this.width = 0;
        this.height = 0;
        this.pixels = Buffer.alloc(0);
        // the number of the last frame applied, 0: none
        this.frame = 0;
    }

    apply(frame) {
        if (frame.width !== this.width || frame.height !== this.height) {
            this.width = frame.width;
            this.height = frame.height;
            this.pixels = Buffer.alloc(frame.width * frame.height * 3);
        }
        for (const rect of frame.rects) {
            const pixels = decodeDisplayRect(rect);
            for (let row = 0; row < rect.h; row++) {
                const target = ((rect.y + row) * this.width + rect.x) * 3;
                pixels.copy(this.pixels, target, row * rect.w * 3, (row + 1) * rect.w * 3);
            }
        }
        this.frame = frame.frame;
    }

    // the pixel at x, y: 0xRRGGBB
    pixel(x, y) {
        return this.pixels.readUIntBE((y * this.width + x) * 3, 3);
    }

    equals(image) {
        return this.width === image.width && this.height === image.height && this.pixels.equals(image.pixels);
    }

    // the image as it is now: later frames don't change the copy
    clone() {
        const image = new DisplayImage();
        image.width = this.width;
        image.height = this.height;
        image.pixels = Buffer.from(this.pixels);
        image.frame = this.frame;
        return image;
    }
}

// The two screens of a slide animation or of a page swipe in the image
// (eez/gui/transition.h). Both move the way of the direction ("up", "down",
// "left" or "right"): the old screen goes out and the new one comes in after
// it. Returns { offset, match, isSure }: the px the screens have gone, for
// which most of the pixels looked at (10 columns or rows
// along the way) are those of the two screens there, and that part of them (1:
// all). isSure: no offset more than 16 px away fits nearly as well (within
// 0.02); in the first frames it can, when the old screen has changed a bit.
// offset 0 is the old screen alone, the height or width of the display the new
// one. Both screens are drawn in every frame and their pixels can differ a bit
// from the images: an image that is one of the two screens alone nearly as well
// (within 0.02) as the two of them on the way is taken as that screen, also the
// screens a few px from an end.
export function slideScreens(image, oldImage, newImage, direction) {
    const vertical = direction === "up" || direction === "down";
    const forward = direction === "down" || direction === "right";
    const extent = vertical ? image.height : image.width;
    const across = vertical ? image.width : image.height;

    // the pixels of the lines along the way
    const lines = [];
    for (let i = 0; i < 10; i++) {
        const at = Math.floor(((i + 0.5) * across) / 10);
        const line = source => {
            const pixels = new Int32Array(extent);
            for (let j = 0; j < extent; j++) {
                pixels[j] = vertical ? source.pixel(at, j) : source.pixel(j, at);
            }
            return pixels;
        };
        lines.push({ now: line(image), old: line(oldImage), new: line(newImage) });
    }

    const matches = [];
    for (let offset = 0; offset <= extent; offset++) {
        let same = 0;
        for (const line of lines) {
            for (let j = 0; j < extent; j++) {
                // the new screen is in the first (forward) or in the last
                // `offset` px
                const isNew = forward ? j < offset : j >= extent - offset;
                const screen = isNew ? line.new : line.old;
                const distance = isNew ? extent - offset : -offset;
                const expected = screen[forward ? j + distance : j - distance];
                if (line.now[j] === expected) {
                    same++;
                }
            }
        }
        matches.push(same / (lines.length * extent));
    }

    const end = matches[extent] >= matches[0] ? extent : 0;
    let best = end;
    for (let offset = 1; offset < extent; offset++) {
        if (matches[offset] > matches[best] && matches[offset] > matches[end] + 0.02) {
            best = offset;
        }
    }
    const isSure = matches.every((match, offset) => Math.abs(offset - best) <= 16 || match < matches[best] - 0.02);
    return { offset: best, match: matches[best], isSure };
}

// The display image of a client subscribed to the display (SUBS:DISP), once
// no display frame has come for 500 ms; fails when the display keeps changing
// for 10 s.
export async function stableDisplayImage(push) {
    let count = -1;
    let changedAt = Date.now();
    for (const start = Date.now(); Date.now() - start < 10000; ) {
        const frames = push.displayFrames();
        if (frames.length !== count) {
            count = frames.length;
            changedAt = Date.now();
        } else if (count > 0 && Date.now() - changedAt >= 500) {
            const image = new DisplayImage();
            for (const frame of frames) {
                image.apply(frame);
            }
            return image;
        }
        await sleep(50);
    }
    throw new Error("the display keeps changing");
}

// the SCPI errors of FRAME_SCPI_DONE
function parseDoneErrors(payload) {
    const count = payload.readUInt16LE(4);
    const errors = [];
    for (let i = 0; i < count; i++) {
        errors.push(payload.readInt16LE(6 + 2 * i));
    }
    return errors;
}

// The payload of FRAME_HISTORY_DATA: the points of a segment are { min, max, avg, valid }
export function parseHistoryData(payload) {
    const segments = [];
    let offset = 10;
    for (let i = payload.readUInt32LE(6); i > 0; i--) {
        const time = payload.readDoubleLE(offset);
        const period = payload.readDoubleLE(offset + 8);
        const count = payload.readUInt32LE(offset + 16);
        const samples = payload[offset + 20] === 0;
        offset += 21;
        const points = [];
        for (let j = 0; j < count; j++) {
            const value = k => payload.readFloatLE(offset + 4 * k);
            points.push(samples
                ? { min: value(0), max: value(0), avg: value(0), valid: period }
                : { min: value(0), max: value(1), avg: value(2), valid: value(3) });
            offset += samples ? 4 : 16;
        }
        segments.push({ time, period, samples, points });
    }
    if (offset !== payload.length) {
        throw new Error(`FRAME_HISTORY_DATA: ${payload.length} bytes, not ${offset}`);
    }
    return { id: payload.readUInt32LE(0), error: payload.readInt16LE(4), segments };
}

// the frames of a push port connection: [type, payload]
export class PushClient {
    // the push thread opens the port a bit after the SCPI port; localAddress:
    // the address the connection is made from (default: the system chooses)
    static async connect(host, port, localAddress) {
        for (let i = 0; ; i++) {
            try {
                return await new Promise((resolve, reject) => {
                    const client = new PushClient();
                    client.socket = net.connect({ host, port, localAddress }, () => resolve(client));
                    client.socket.on("error", reject);
                    client.socket.on("data", data => client.onData(data));
                });
            } catch (err) {
                if (i == 50) {
                    throw err;
                }
            }
            await sleep(100);
        }
    }

    constructor() {
        this.buffer = Buffer.alloc(0);
        this.frames = [];
    }

    onData(data) {
        this.buffer = Buffer.concat([this.buffer, data]);
        while (this.buffer.length >= 5) {
            const length = this.buffer.readUInt32LE(0);
            if (this.buffer.length < 4 + length) {
                break;
            }
            this.frames.push([this.buffer[4], this.buffer.subarray(5, 4 + length)]);
            this.buffer = this.buffer.subarray(4 + length);
        }
    }

    // a command line, until its FRAME_SCPI_DONE: the SCPI errors of the line
    async command(line) {
        const done = this.frames.filter(([type]) => type === FRAME_SCPI_DONE).length;
        this.socket.write(line + "\n");
        for (let i = 0; i < 100; i++) {
            const doneFrames = this.frames.filter(([type]) => type === FRAME_SCPI_DONE);
            if (doneFrames.length > done) {
                return parseDoneErrors(doneFrames[done][1]);
            }
            await sleep(50);
        }
        throw new Error(`no answer to ${line}`);
    }

    // the FRAME_DISPLAY frames from the frame index on, parsed
    displayFrames(from = 0) {
        return this.frames
            .slice(from)
            .filter(([type]) => type === FRAME_DISPLAY)
            .map(([, payload]) => parseDisplayFrame(payload));
    }

    // the FRAME_SCPI_OUTPUT texts from the frame index on
    outputs(from = 0) {
        return this.frames
            .slice(from)
            .filter(([type]) => type === FRAME_SCPI_OUTPUT)
            .map(([, payload]) => payload.toString("utf8").trim());
    }

    // the catalogs (FRAME_FIELD_CATALOG) of the slot, the oldest first
    catalogs(slot) {
        return this.frames
            .filter(([type]) => type === FRAME_FIELD_CATALOG)
            .map(([, payload]) => JSON.parse(payload.toString("utf8")))
            .filter(catalog => catalog.slot === slot);
    }

    close() {
        this.socket.destroy();
    }
}
