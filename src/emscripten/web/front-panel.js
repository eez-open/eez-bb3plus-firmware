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

// The front of BB3+ in 3D (WebGL 2): the enclosure with the display, the user switches, the
// knob of the encoder and the modules with their LEDs. It knows nothing about
// BB3+: main.js gives it the picture of the display, the state of the knob, the
// modules and the LEDs, and gets what the user does from the callbacks.
//
//   var frontPanel = new FrontPanel(canvas, {
//       onDisplayPointer(x, y, pressed)     pixels of the display
//       onDisplayWheel(steps)               notches, away from the user is positive
//       onDisplayClick()                    the middle button
//       onUserSwitch(index, pressed)
//       onKnobTurn(detents)                 clockwise is positive
//       onKnobClick()
//   });
//
// The meshes are made by tools/make-front-panel.py (the file format is there).
// All sizes are in mm: X to the right, Y into the enclosure, Z up.
//
// Only what changes is drawn: a new picture of the display is put on the picture
// of everything else, which is drawn again when a part of it changes.

"use strict";

var FrontPanel = (function () {
    ////////////////////////////////////////////////////////////////////////////
    // Geometry of the front panel

    // the picture of the display on the glass
    var DISPLAY = { x: 18.3, z: 98.65, width: 108, height: 64.8, y: 0.15 };

    var KNOB = { x: 72.5, z: 13.58, radius: 11.5, front: -18.8, back: -2 };
    var KNOB_DEGREES_PER_DETENT = 15;

    var SWITCH_COUNT = 4;
    var SWITCH = { x1: -0.8, x2: 11.3, z1: 85.7, height: 15, pitch: 18, front: -4.3 };

    // The slots are in 6 places next to each other. A wide module (width 2) has
    // two places: it covers the slot in the next one.
    var NUM_PLACES = 6;
    var PLACE_PITCH = 17.75;
    var SLOT_PLACES = [0, 2, 3, 4, 5];

    // The masks in the place 0 and the pixels of their pictures (bb3_sim_front_t in
    // modules/interface/bb3-module-library.h)
    var MASK_X = 133.45;
    var MASK_FRONT = -0.2;
    var MASK_TOP = 109;
    var MASK_HEIGHT = 111.5;
    var MASK_PIXELS_PER_MM = 800 / 108;

    // what the camera shows from straight in front
    var VIEW_BOX = { x1: -13, x2: 251, z1: -19, z2: 119, y1: -19 };
    var FIELD_OF_VIEW = (24 * Math.PI) / 180;
    // --background of main.css
    var BACKGROUND = [0x16, 0x18, 0x1d];
    // of getPicture, pixels: a pixel of the display is about a pixel of the picture
    var PICTURE_SIZE = 2000;

    // azimuth and elevation in degrees; x, y, z: how far the target of the camera is
    // moved. It is changed only while the rotation is enabled (setRotation).
    var FRONT_VIEW = { azimuth: 0, elevation: 0, zoom: 1, x: 0, y: 0, z: 0 };
    var VIEW_RETURN_TIME_MS = 300;

    var SLIDE_DISTANCE = 70;
    var SLIDE_TIME_MS = 350;

    // how far in a pressed user switch and the pressed knob go, mm. The cap of a
    // switch stands 2.5 mm out of the front panel: pressed, it is in its hole.
    var SWITCH_TRAVEL = 3.4;
    var KNOB_TRAVEL = 3;
    var PRESS_TIME_MS = 60;
    var RELEASE_TIME_MS = 110;

    // a longer move is a drag of the knob and not a click, pixels of the page
    var KNOB_DRAG_DISTANCE = 4;
    var KNOB_DEAD_RADIUS = 2; // mm, no angle so close to the center

    ////////////////////////////////////////////////////////////////////////////
    // Vectors, 4 x 4 matrices by columns

    function dot(a, b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    function cross(a, b) {
        return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
    }

    function normalize(a) {
        var length = Math.hypot(a[0], a[1], a[2]);
        return [a[0] / length, a[1] / length, a[2] / length];
    }

    function multiply(a, b) {
        var result = new Float32Array(16);
        for (var column = 0; column < 4; column++) {
            for (var row = 0; row < 4; row++) {
                var sum = 0;
                for (var k = 0; k < 4; k++) {
                    sum += a[k * 4 + row] * b[column * 4 + k];
                }
                result[column * 4 + row] = sum;
            }
        }
        return result;
    }

    // world -> camera; right, up and back are its axes
    function viewMatrix(right, up, back, eye) {
        return new Float32Array([
            right[0], up[0], back[0], 0,
            right[1], up[1], back[1], 0,
            right[2], up[2], back[2], 0,
            -dot(right, eye), -dot(up, eye), -dot(back, eye), 1
        ]);
    }

    function invert3(m) {
        var c0 = m[4] * m[8] - m[5] * m[7];
        var c1 = m[5] * m[6] - m[3] * m[8];
        var c2 = m[3] * m[7] - m[4] * m[6];
        var d = 1 / (m[0] * c0 + m[1] * c1 + m[2] * c2);
        return new Float32Array([
            c0 * d, (m[2] * m[7] - m[1] * m[8]) * d, (m[1] * m[5] - m[2] * m[4]) * d,
            c1 * d, (m[0] * m[8] - m[2] * m[6]) * d, (m[2] * m[3] - m[0] * m[5]) * d,
            c2 * d, (m[1] * m[6] - m[0] * m[7]) * d, (m[0] * m[4] - m[1] * m[3]) * d
        ]);
    }

    function toLinear(value) {
        value /= 255;
        return value <= 0.04045 ? value / 12.92 : Math.pow((value + 0.055) / 1.055, 2.4);
    }

    // 0xRRGGBB
    function linearColor(rgb) {
        return [toLinear((rgb >> 16) & 0xff), toLinear((rgb >> 8) & 0xff), toLinear(rgb & 0xff)];
    }

    ////////////////////////////////////////////////////////////////////////////
    // Shaders

    var VERTEX_HEAD =
        "#version 300 es\n" +
        "layout(location = 0) in vec3 a_position;\n" +
        "layout(location = 1) in vec2 a_normal;\n" +
        "uniform vec3 u_lo, u_size, u_offset;\n" +
        // the turn about the axis along Y through u_center: cosine and sine
        "uniform vec2 u_turn;\n" +
        "uniform vec3 u_center;\n" +
        "uniform mat4 u_viewProjection;\n" +
        "vec3 turn(vec3 v) { return vec3(v.x * u_turn.x + v.z * u_turn.y, v.y, v.z * u_turn.x - v.x * u_turn.y); }\n" +
        "vec3 getPosition() { return turn(u_lo + u_size * a_position - u_center) + u_center + u_offset; }\n";

    var SCENE_VERTEX =
        VERTEX_HEAD +
        "out vec3 v_position;\n" +
        "out vec3 v_normal;\n" +
        "void main() {\n" +
        "    vec3 n = vec3(a_normal, 1.0 - abs(a_normal.x) - abs(a_normal.y));\n" +
        "    float t = max(-n.z, 0.0);\n" +
        "    n.x += n.x >= 0.0 ? -t : t;\n" +
        "    n.y += n.y >= 0.0 ? -t : t;\n" +
        "    v_normal = turn(n);\n" +
        "    v_position = getPosition();\n" +
        "    gl_Position = u_viewProjection * vec4(v_position, 1.0);\n" +
        "}\n";

    var SCENE_FRAGMENT =
        "#version 300 es\n" +
        "precision highp float;\n" +
        "precision highp sampler2DShadow;\n" +
        "uniform vec3 u_eye, u_light, u_albedo, u_emission;\n" +
        "uniform float u_roughness, u_alpha;\n" +
        "uniform mat4 u_lightMatrix;\n" +
        "uniform sampler2DShadow u_shadowMap;\n" +
        "in vec3 v_position;\n" +
        "in vec3 v_normal;\n" +
        "out vec4 o_color;\n" +
        "float lit(vec3 n) {\n" +
        "    vec3 p = (u_lightMatrix * vec4(v_position + n * 0.5, 1.0)).xyz * 0.5 + 0.5;\n" +
        "    vec2 texel = 1.0 / vec2(textureSize(u_shadowMap, 0));\n" +
        "    float sum = 0.0;\n" +
        "    for (int y = -1; y <= 1; y++) {\n" +
        "        for (int x = -1; x <= 1; x++) {\n" +
        "            sum += texture(u_shadowMap, vec3(p.xy + vec2(x, y) * texel * 1.5, p.z - 0.0012));\n" +
        "        }\n" +
        "    }\n" +
        "    return sum / 9.0;\n" +
        "}\n" +
        "void main() {\n" +
        "    vec3 n = normalize(v_normal);\n" +
        "    if (!gl_FrontFacing) n = -n;\n" +
        "    vec3 v = normalize(u_eye - v_position);\n" +
        "    vec3 h = normalize(v + u_light);\n" +
        "    float key = max(dot(n, u_light), 0.0) * lit(n);\n" +
        // from the front and the sky more than from the floor; dark deep in the
        // openings of the front panel
        "    float ambient = 0.42 + 0.16 * n.z - 0.12 * n.y;\n" +
        "    if (v_position.y > 3.0 && n.y < 0.5 && v_position.y < 215.0 && v_position.z > -4.0 && v_position.z < 110.0 && v_position.x > -3.0 && v_position.x < 241.0)\n" +
        "        ambient *= max(exp(-(v_position.y - 3.0) / 14.0), 0.12);\n" +
        "    float power = 2.0 / pow(u_roughness, 4.0);\n" +
        "    float specular = pow(max(dot(n, h), 0.0), power) * (power + 8.0) / 60.0 * key;\n" +
        "    float fresnel = 0.04 + 0.5 * pow(1.0 - max(dot(n, v), 0.0), 5.0) * (1.0 - u_roughness);\n" +
        "    vec3 color = u_albedo * (ambient + 0.85 * key) + fresnel * (specular + 0.35 * ambient) + u_emission;\n" +
        "    color = color / (1.0 + max(color - 0.8, 0.0));\n" +
        "    color = mix(color * 12.92, 1.055 * pow(max(color, 0.0), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, color));\n" +
        "    o_color = vec4(color, u_alpha);\n" +
        "}\n";

    var SHADOW_VERTEX = VERTEX_HEAD + "void main() { gl_Position = u_viewProjection * vec4(getPosition(), 1.0); }\n";
    var SHADOW_FRAGMENT = "#version 300 es\nprecision highp float;\nvoid main() {}\n";

    // a rectangle parallel to the front panel: a picture, a disc or the light
    // around an LED
    var DECAL_VERTEX =
        "#version 300 es\n" +
        // left, top, width, height
        "uniform vec4 u_rect;\n" +
        "uniform vec3 u_offset;\n" +
        "uniform mat4 u_viewProjection;\n" +
        "out vec2 v_uv;\n" +
        "void main() {\n" +
        "    v_uv = vec2(gl_VertexID & 1, gl_VertexID >> 1);\n" +
        "    vec3 p = vec3(u_rect.x + v_uv.x * u_rect.z, 0.0, u_rect.y - v_uv.y * u_rect.w) + u_offset;\n" +
        "    gl_Position = u_viewProjection * vec4(p, 1.0);\n" +
        "}\n";
    var DECAL_FRAGMENT =
        "#version 300 es\n" +
        "precision highp float;\n" +
        // 0: picture, 1: disc, 2: glow, 3: rectangle
        "uniform int u_kind;\n" +
        "uniform vec4 u_color;\n" +
        "uniform sampler2D u_picture;\n" +
        "in vec2 v_uv;\n" +
        "out vec4 o_color;\n" +
        "void main() {\n" +
        "    float r = length(v_uv * 2.0 - 1.0);\n" +
        "    if (u_kind == 0) {\n" +
        "        o_color = texture(u_picture, v_uv);\n" +
        "    } else if (u_kind == 1) {\n" +
        "        float edge = fwidth(r);\n" +
        "        float a = 1.0 - smoothstep(1.0 - edge, 1.0, r);\n" +
        "        o_color = vec4(u_color.rgb * a, a);\n" +
        "    } else if (u_kind == 2) {\n" +
        "        float a = max(1.0 - r, 0.0);\n" +
        "        o_color = vec4(u_color.rgb * a * a * u_color.a, 0.0);\n" +
        "    } else {\n" +
        "        o_color = u_color;\n" +
        "    }\n" +
        "}\n";

    var FULL_VERTEX =
        "#version 300 es\n" +
        "out vec2 v_ndc;\n" +
        "void main() {\n" +
        "    v_ndc = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2) * 2.0 - 1.0;\n" +
        "    gl_Position = vec4(v_ndc, 0.0, 1.0);\n" +
        "}\n";
    // The picture of everything else has the alpha 0 where the display is seen, and
    // around BB3+ if the picture is transparent there.
    var FULL_FRAGMENT =
        "#version 300 es\n" +
        "precision highp float;\n" +
        "uniform sampler2D u_scene, u_display;\n" +
        "uniform mat3 u_displayFromNdc;\n" +
        "uniform bool u_transparent;\n" +
        "in vec2 v_ndc;\n" +
        "out vec4 o_color;\n" +
        "void main() {\n" +
        "    vec4 scene = texelFetch(u_scene, ivec2(gl_FragCoord.xy), 0);\n" +
        "    vec3 p = u_displayFromNdc * vec3(v_ndc, 1.0);\n" +
        "    vec2 uv = p.xy / p.z;\n" +
        "    vec3 display = texture(u_display, uv, -0.6).rgb;\n" +
        // with a bit of what is around the display: the edge of its place is smoothed
        "    bool isDisplay = p.z > 0.0 && all(lessThan(abs(uv - 0.5), vec2(0.52)));\n" +
        "    if (u_transparent && !isDisplay)\n" +
        "        o_color = scene;\n" +
        "    else\n" +
        "        o_color = vec4(scene.rgb + display * (1.0 - scene.a), 1.0);\n" +
        "}\n";

    var ROUGHNESS = { metal: 0.55, plastic: 0.5, knob: 0.42, silicone: 0.85, print: 0.9, pcb: 0.5, screen: 0.25, led: 0.4 };

    ////////////////////////////////////////////////////////////////////////////

    function FrontPanel(canvas, callbacks) {
        this.canvas = canvas;
        this.callbacks = callbacks;
        this.enabled = false;

        var gl = (this.gl = canvas.getContext("webgl2", { antialias: false, alpha: true, depth: false }));
        if (!gl) {
            throw new Error("This browser can't show the simulator: it needs WebGL 2.");
        }

        this.enclosure = null;
        // library name -> pieces
        this.moduleMeshes = {};
        // module type -> { name, library, width, leds, ... }
        this.moduleTypes = {};
        this.slots = SLOT_PLACES.map(function () {
            // type: what the slot has, shown: what is drawn (the old module until
            // it is out), offset: how far out it is
            return { type: 0, shown: 0, leds: 0, slideStart: 0, slidingOut: false, offset: 0 };
        });
        this.knobPosition = 0;
        this.rotationEnabled = false;
        this.view = Object.assign({}, FRONT_VIEW);
        // the way back to the front view: { from, start }
        this.viewReturn = null;
        // depth: how far in it is, 0 to 1
        this.knobButton = { pressed: false, depth: 0 };
        this.switchButtons = [];
        for (var i = 0; i < SWITCH_COUNT; i++) {
            this.switchButtons.push({ pressed: false, depth: 0 });
        }
        this.lastDrawTime = 0;

        this.sceneChanged = true;
        this.shadowChanged = true;
        this.displayChanged = false;
        this.contextLost = false;

        this.initGl();
        this.initInput();

        var self = this;
        canvas.addEventListener("webglcontextlost", function (event) {
            event.preventDefault();
            self.contextLost = true;
        });
        canvas.addEventListener("webglcontextrestored", function () {
            self.contextLost = false;
            self.initGl();
            self.uploadPieces(self.enclosure || []);
            Object.keys(self.moduleMeshes).forEach(function (library) {
                self.uploadPieces(self.moduleMeshes[library]);
            });
            Object.keys(self.moduleTypes).forEach(function (type) {
                self.moduleTypes[type].decal = null;
            });
            self.sceneChanged = self.shadowChanged = true;
        });
        new ResizeObserver(function () {
            self.sceneChanged = true;
        }).observe(canvas);
    }

    ////////////////////////////////////////////////////////////////////////////
    // WebGL

    FrontPanel.prototype.createProgram = function (vertexSource, fragmentSource) {
        var gl = this.gl;
        var program = gl.createProgram();
        [
            [gl.VERTEX_SHADER, vertexSource],
            [gl.FRAGMENT_SHADER, fragmentSource]
        ].forEach(function (item) {
            var shader = gl.createShader(item[0]);
            gl.shaderSource(shader, item[1]);
            gl.compileShader(shader);
            if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS) && !gl.isContextLost()) {
                throw new Error("shader: " + gl.getShaderInfoLog(shader));
            }
            gl.attachShader(program, shader);
        });
        gl.linkProgram(program);
        if (!gl.getProgramParameter(program, gl.LINK_STATUS) && !gl.isContextLost()) {
            throw new Error("program: " + gl.getProgramInfoLog(program));
        }
        var result = { program: program };
        var count = gl.getProgramParameter(program, gl.ACTIVE_UNIFORMS);
        for (var i = 0; i < count; i++) {
            var name = gl.getActiveUniform(program, i).name;
            result[name] = gl.getUniformLocation(program, name);
        }
        return result;
    };

    FrontPanel.prototype.createTexture = function (minFilter, magFilter) {
        var gl = this.gl;
        var texture = gl.createTexture();
        gl.bindTexture(gl.TEXTURE_2D, texture);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, minFilter);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, magFilter);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
        return texture;
    };

    FrontPanel.prototype.initGl = function () {
        var gl = this.gl;
        this.sceneProgram = this.createProgram(SCENE_VERTEX, SCENE_FRAGMENT);
        this.shadowProgram = this.createProgram(SHADOW_VERTEX, SHADOW_FRAGMENT);
        this.decalProgram = this.createProgram(DECAL_VERTEX, DECAL_FRAGMENT);
        this.fullProgram = this.createProgram(FULL_VERTEX, FULL_FRAGMENT);
        this.emptyVertexArray = gl.createVertexArray();

        // the shadow of the only lamp: from the left, above and the front
        var size = (this.shadowSize = Math.min(gl.getParameter(gl.MAX_TEXTURE_SIZE), 4096));
        this.shadowMap = this.createTexture(gl.LINEAR, gl.LINEAR);
        gl.texStorage2D(gl.TEXTURE_2D, 1, gl.DEPTH_COMPONENT24, size, size);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_COMPARE_MODE, gl.COMPARE_REF_TO_TEXTURE);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_COMPARE_FUNC, gl.LEQUAL);
        this.shadowFramebuffer = gl.createFramebuffer();
        gl.bindFramebuffer(gl.FRAMEBUFFER, this.shadowFramebuffer);
        gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, this.shadowMap, 0);
        gl.drawBuffers([gl.NONE]);
        gl.bindFramebuffer(gl.FRAMEBUFFER, null);

        this.light = normalize([-0.42, -0.72, 0.62]);
        var right = normalize(cross([0, 0, 1], this.light));
        var up = cross(this.light, right);
        var center = [119, 115, 48];
        var radius = 190;
        var view = viewMatrix(right, up, this.light, center);
        var scale = new Float32Array([1 / radius, 0, 0, 0, 0, 1 / radius, 0, 0, 0, 0, -1 / radius, 0, 0, 0, 0, 1]);
        this.lightMatrix = multiply(scale, view);

        // black until the first picture
        this.displayTexture = this.createTexture(gl.LINEAR_MIPMAP_LINEAR, gl.LINEAR);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array([0, 0, 0, 255]));
        gl.generateMipmap(gl.TEXTURE_2D);
        var anisotropy = gl.getExtension("EXT_texture_filter_anisotropic");
        if (anisotropy) {
            gl.texParameteri(gl.TEXTURE_2D, anisotropy.TEXTURE_MAX_ANISOTROPY_EXT, Math.min(4, gl.getParameter(anisotropy.MAX_TEXTURE_MAX_ANISOTROPY_EXT)));
        }

        this.width = this.height = 0;
        this.sceneFramebuffer = null;
    };

    FrontPanel.prototype.uploadPieces = function (pieces) {
        var gl = this.gl;
        pieces.forEach(function (piece) {
            piece.vertexArray = gl.createVertexArray();
            gl.bindVertexArray(piece.vertexArray);
            gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
            gl.bufferData(gl.ARRAY_BUFFER, piece.positions, gl.STATIC_DRAW);
            gl.enableVertexAttribArray(0);
            gl.vertexAttribPointer(0, 3, gl.UNSIGNED_SHORT, true, 0, 0);
            gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
            gl.bufferData(gl.ARRAY_BUFFER, piece.normals, gl.STATIC_DRAW);
            gl.enableVertexAttribArray(1);
            gl.vertexAttribPointer(1, 2, gl.SHORT, true, 0, 0);
            gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer());
            gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, piece.indices, gl.STATIC_DRAW);
            gl.bindVertexArray(null);
        });
    };

    // -> the pieces of a mesh file
    function loadMesh(url) {
        return fetch(url)
            .then(function (response) {
                if (!response.ok) {
                    throw new Error(url + ": " + response.status + " " + response.statusText);
                }
                return new Response(response.body.pipeThrough(new DecompressionStream("deflate"))).arrayBuffer();
            })
            .then(function (buffer) {
                var headerLength = new DataView(buffer).getUint32(0, true);
                var header = JSON.parse(new TextDecoder().decode(new Uint8Array(buffer, 4, headerLength)));
                var data = 4 + headerLength;
                return header.pieces.map(function (piece) {
                    return {
                        kind: piece.kind,
                        color: linearColor(parseInt(piece.colour.slice(1), 16)),
                        lo: piece.lo,
                        size: piece.size,
                        count: piece.ni,
                        positions: new Uint16Array(buffer, data + piece.po, piece.nv * 3),
                        normals: new Int16Array(buffer, data + piece.no, piece.nv * 2),
                        indices: new Uint16Array(buffer, data + piece.io, piece.ni)
                    };
                });
            });
    }

    ////////////////////////////////////////////////////////////////////////////
    // What is shown

    // the front, or the rest of it: they are added together
    FrontPanel.prototype.loadEnclosure = function (url) {
        var self = this;
        return loadMesh(url).then(function (pieces) {
            self.uploadPieces(pieces);
            self.enclosure = (self.enclosure || []).concat(pieces);
            self.sceneChanged = self.shadowChanged = true;
        });
    };

    // library: ModuleType.library
    FrontPanel.prototype.loadModule = function (library, url) {
        var self = this;
        return loadMesh(url).then(function (pieces) {
            self.uploadPieces(pieces);
            self.moduleMeshes[library] = pieces;
            self.sceneChanged = self.shadowChanged = true;
        });
    };

    // types: [{ type, library, name, width, leds: [{ name, x, y, size, colors }] }],
    // the LEDs in mm from the left top corner of the mask. mask of a type without a
    // mesh: { width, height, pixels }, its picture.
    FrontPanel.prototype.setModuleTypes = function (types) {
        var self = this;
        types.forEach(function (type) {
            self.moduleTypes[type.type] = type;
        });
        this.sceneChanged = true;
    };

    FrontPanel.prototype.getModuleType = function (type) {
        if (!type) {
            return null;
        }
        if (!this.moduleTypes[type]) {
            this.moduleTypes[type] = { type: type, library: "", name: "No firmware", width: 1, leds: [] };
        }
        return this.moduleTypes[type];
    };

    // type 0: the slot is empty; animate: the modules are slid out and in
    FrontPanel.prototype.setSlot = function (slotIndex, type, animate) {
        var slot = this.slots[slotIndex];
        if (slot.type == type) {
            return;
        }
        slot.type = type;
        if (!animate) {
            slot.shown = type;
            slot.slideStart = 0;
            slot.offset = 0;
        } else if (!slot.slidingOut) {
            slot.slidingOut = slot.shown != 0;
            slot.slideStart = performance.now();
            if (!slot.slidingOut) {
                slot.shown = type;
            }
        }
        this.sceneChanged = this.shadowChanged = true;
    };

    // 4 bits for each LED: 0 is off, n is on in its color n - 1
    FrontPanel.prototype.setLeds = function (slotIndex, leds) {
        if (this.slots[slotIndex].leds != leds) {
            this.slots[slotIndex].leds = leds;
            this.sceneChanged = true;
        }
    };

    // the angle in detents
    FrontPanel.prototype.setKnobPosition = function (position) {
        if (this.knobPosition != position) {
            this.knobPosition = position;
            this.sceneChanged = true;
        }
    };

    // pixels: R, G, B, A
    FrontPanel.prototype.setDisplayPicture = function (pixels, width, height) {
        var gl = this.gl;
        this.displayWidth = width;
        this.displayHeight = height;
        gl.bindTexture(gl.TEXTURE_2D, this.displayTexture);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, width, height, 0, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
        gl.generateMipmap(gl.TEXTURE_2D);
        this.displayChanged = true;
    };

    // The user can use it (BB3+ runs).
    FrontPanel.prototype.setEnabled = function (enabled) {
        this.enabled = enabled;
        if (!enabled) {
            this.releaseAll();
        }
    };

    // Enabled: a drag beside the controls turns BB3+, with Shift or the right button
    // it moves it, and the wheel zooms. Disabled: the view goes back to the front.
    FrontPanel.prototype.setRotation = function (enabled) {
        this.rotationEnabled = enabled;
        if (enabled) {
            this.viewReturn = null;
        } else {
            if (this.grabbed && this.grabbed.what == "view") {
                this.grabbed = null;
            }
            // the shorter way around
            this.view.azimuth -= 360 * Math.round(this.view.azimuth / 360);
            this.viewReturn = { from: Object.assign({}, this.view), start: performance.now() };
        }
        this.canvas.style.cursor = "";
    };

    // true while the view goes back to the front
    FrontPanel.prototype.updateView = function () {
        if (!this.viewReturn) {
            return false;
        }
        var t = Math.min((performance.now() - this.viewReturn.start) / VIEW_RETURN_TIME_MS, 1);
        var rest = (1 - t) * (1 - t);
        for (var name in FRONT_VIEW) {
            this.view[name] = FRONT_VIEW[name] + (this.viewReturn.from[name] - FRONT_VIEW[name]) * rest;
        }
        if (t == 1) {
            this.viewReturn = null;
        }
        return true;
    };

    ////////////////////////////////////////////////////////////////////////////
    // The camera

    FrontPanel.prototype.updateCamera = function () {
        var view = this.view;
        var azimuth = (view.azimuth * Math.PI) / 180;
        var elevation = (view.elevation * Math.PI) / 180;
        // from the target to the camera, 0 and 0 is straight in front
        var back = [Math.sin(azimuth) * Math.cos(elevation), -Math.cos(azimuth) * Math.cos(elevation), Math.sin(elevation)];
        var right = [Math.cos(azimuth), Math.sin(azimuth), 0];
        var up = cross(back, right);

        // the distance at which the front fits
        var tanY = Math.tan(FIELD_OF_VIEW / 2);
        var tanX = (tanY * this.width) / this.height;
        var center = [(VIEW_BOX.x1 + VIEW_BOX.x2) / 2, 0, (VIEW_BOX.z1 + VIEW_BOX.z2) / 2];
        var distance = 1.02 * Math.max((VIEW_BOX.x2 - VIEW_BOX.x1) / 2 / tanX, (VIEW_BOX.z2 - VIEW_BOX.z1) / 2 / tanY) - VIEW_BOX.y1;
        distance /= view.zoom;

        // turned, the middle of the enclosure and not of its front is in the middle
        // of the picture, and farther away
        var turned = Math.min((1 + back[1]) * 2, 1);
        distance += 60 * turned;

        var target = [center[0] + view.x, 115 * turned + view.y, center[2] + view.z];
        var eye = [0, 1, 2].map(function (k) {
            return target[k] + back[k] * distance;
        });

        var near = Math.max(distance - 420, 10);
        var far = distance + 420;
        var projection = new Float32Array([
            1 / tanX, 0, 0, 0,
            0, 1 / tanY, 0, 0,
            0, 0, -(far + near) / (far - near), -1,
            0, 0, (-2 * far * near) / (far - near), 0
        ]);

        this.camera = {
            eye: eye,
            right: right,
            up: up,
            back: back,
            tanX: tanX,
            tanY: tanY,
            distance: distance,
            viewProjection: multiply(projection, viewMatrix(right, up, back, eye))
        };
    };

    // the direction from the camera through the point of the page
    FrontPanel.prototype.getRay = function (event) {
        var rect = this.canvas.getBoundingClientRect();
        var x = (((event.clientX - rect.left) / rect.width) * 2 - 1) * this.camera.tanX;
        var y = (1 - ((event.clientY - rect.top) / rect.height) * 2) * this.camera.tanY;
        var camera = this.camera;
        return [0, 1, 2].map(function (k) {
            return camera.right[k] * x + camera.up[k] * y - camera.back[k];
        });
    };

    // where the ray goes through the plane at y, null if it doesn't from the front
    FrontPanel.prototype.intersect = function (ray, y) {
        var eye = this.camera.eye;
        if (ray[1] <= 1e-6 || eye[1] >= y) {
            return null;
        }
        var t = (y - eye[1]) / ray[1];
        return { x: eye[0] + ray[0] * t, z: eye[2] + ray[2] * t };
    };

    ////////////////////////////////////////////////////////////////////////////
    // Drawing

    FrontPanel.prototype.resize = function () {
        var gl = this.gl;
        var ratio = Math.min(window.devicePixelRatio || 1, 2);
        var size = this.pictureSize || { width: this.canvas.clientWidth * ratio, height: this.canvas.clientHeight * ratio };
        var width = Math.max(Math.round(size.width), 1);
        var height = Math.max(Math.round(size.height), 1);
        if (this.sceneFramebuffer && width == this.width && height == this.height) {
            return;
        }
        this.width = this.canvas.width = width;
        this.height = this.canvas.height = height;

        if (this.sceneFramebuffer) {
            gl.deleteFramebuffer(this.sceneFramebuffer);
            gl.deleteFramebuffer(this.resolvedFramebuffer);
            gl.deleteRenderbuffer(this.sceneColor);
            gl.deleteRenderbuffer(this.sceneDepth);
            gl.deleteTexture(this.sceneTexture);
        }
        var samples = Math.min(4, gl.getParameter(gl.MAX_SAMPLES));
        this.sceneFramebuffer = gl.createFramebuffer();
        gl.bindFramebuffer(gl.FRAMEBUFFER, this.sceneFramebuffer);
        this.sceneColor = gl.createRenderbuffer();
        gl.bindRenderbuffer(gl.RENDERBUFFER, this.sceneColor);
        gl.renderbufferStorageMultisample(gl.RENDERBUFFER, samples, gl.RGBA8, width, height);
        gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.RENDERBUFFER, this.sceneColor);
        this.sceneDepth = gl.createRenderbuffer();
        gl.bindRenderbuffer(gl.RENDERBUFFER, this.sceneDepth);
        gl.renderbufferStorageMultisample(gl.RENDERBUFFER, samples, gl.DEPTH_COMPONENT24, width, height);
        gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, this.sceneDepth);

        this.sceneTexture = this.createTexture(gl.NEAREST, gl.NEAREST);
        gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA8, width, height);
        this.resolvedFramebuffer = gl.createFramebuffer();
        gl.bindFramebuffer(gl.FRAMEBUFFER, this.resolvedFramebuffer);
        gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, this.sceneTexture, 0);
        gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    };

    // The modules slide, true while one does.
    FrontPanel.prototype.updateSlides = function () {
        var now = performance.now();
        var sliding = false;
        this.slots.forEach(function (slot) {
            if (!slot.slideStart) {
                return;
            }
            sliding = true;
            var t = (now - slot.slideStart) / SLIDE_TIME_MS;
            if (slot.slidingOut) {
                if (t < 1) {
                    slot.offset = -SLIDE_DISTANCE * t * t;
                    return;
                }
                slot.slidingOut = false;
                slot.shown = slot.type;
                slot.slideStart = now;
                t = 0;
            }
            if (t < 1 && slot.shown) {
                slot.offset = -SLIDE_DISTANCE * (1 - t) * (1 - t);
            } else {
                slot.offset = 0;
                slot.slideStart = 0;
            }
        });
        return sliding;
    };

    // The pressed buttons go in and the released ones out, true while one moves.
    FrontPanel.prototype.updateButtons = function () {
        var now = performance.now();
        // the first step after a while without drawing is a step of one frame
        var elapsed = Math.min(now - this.lastDrawTime, 17);
        this.lastDrawTime = now;
        var moving = false;
        this.switchButtons.concat(this.knobButton).forEach(function (button) {
            var target = button.pressed ? 1 : 0;
            if (button.depth != target) {
                moving = true;
                button.depth = button.pressed ? Math.min(button.depth + elapsed / PRESS_TIME_MS, 1) : Math.max(button.depth - elapsed / RELEASE_TIME_MS, 0);
            }
        });
        return moving;
    };

    // A short click is seen too: a button goes all the way in before it goes out.
    FrontPanel.prototype.pressButton = function (button, pressed) {
        clearTimeout(button.timer);
        if (pressed) {
            button.pressed = true;
            button.pressedAt = performance.now();
        } else {
            button.timer = setTimeout(function () {
                button.pressed = false;
            }, Math.max(button.pressedAt + 2 * PRESS_TIME_MS - performance.now(), 0));
        }
    };

    function getTypeWidth(type) {
        return type && type.width == 2 ? 2 : 1;
    }

    // The LEDs of the module in the place 0: the pieces of its mesh that are LEDs
    // get the LED they are.
    FrontPanel.prototype.matchLeds = function (type) {
        if (type.matched) {
            return;
        }
        var mesh = this.moduleMeshes[type.library];
        if (!mesh) {
            return;
        }
        type.matched = true;
        type.leds.forEach(function (led, index) {
            var position = getLedPosition(led);
            mesh.forEach(function (piece) {
                if (piece.kind == "led" && Math.hypot(piece.lo[0] + piece.size[0] / 2 - position.x, piece.lo[2] + piece.size[2] / 2 - position.z) < 2) {
                    piece.led = index;
                    led.hasPiece = true;
                }
            });
        });
    };

    function getLedPosition(led) {
        return { x: MASK_X + led.x, z: MASK_TOP - led.y, radius: led.size / 2 };
    }

    // [{ piece, offset, turn, center, emission, color }], what the enclosure and
    // the modules are now
    FrontPanel.prototype.getItems = function () {
        var self = this;
        var items = [];
        var NO_OFFSET = [0, 0, 0];

        if (this.enclosure) {
            var angle = (this.knobPosition * KNOB_DEGREES_PER_DETENT * Math.PI) / 180;
            this.enclosure.forEach(function (piece) {
                var item = { piece: piece, offset: NO_OFFSET };
                if (piece.kind == "knob") {
                    item.turn = [Math.cos(angle), Math.sin(angle)];
                    item.center = [KNOB.x, 0, KNOB.z];
                    item.offset = [0, self.knobButton.depth * KNOB_TRAVEL, 0];
                } else if (piece.kind.startsWith("switch")) {
                    var depth = self.switchButtons[parseInt(piece.kind[6]) - 1].depth;
                    item.offset = [0, depth * SWITCH_TRAVEL, 0];
                    // less light gets in the hole
                    item.color = piece.color.map(function (c) {
                        return c * (1 - 0.4 * depth);
                    });
                } else if (piece.kind.startsWith("blank")) {
                    return;
                }
                items.push(item);
            });
        }

        var used = new Array(NUM_PLACES).fill(false);
        function addBlank(kind, offset) {
            (self.enclosure || []).forEach(function (piece) {
                if (piece.kind == kind) {
                    items.push({ piece: piece, offset: offset });
                }
            });
        }

        this.slots.forEach(function (slot, slotIndex) {
            var place = SLOT_PLACES[slotIndex];
            var offset = [place * PLACE_PITCH, slot.offset, 0];
            if (slot.slideStart) {
                used[place] = true;
            }
            var type = self.getModuleType(slot.shown);
            if (!type) {
                return;
            }
            var width = getTypeWidth(type);
            used[place] = true;
            if (width == 2 && place + 1 < NUM_PLACES) {
                used[place + 1] = true;
            }
            var mesh = self.moduleMeshes[type.library];
            if (!mesh) {
                addBlank(width == 2 ? "blank-full" : "blank-half", offset);
                return;
            }
            self.matchLeds(type);
            mesh.forEach(function (piece) {
                var item = { piece: piece, offset: offset };
                if (piece.led !== undefined) {
                    var state = (slot.leds >> (4 * piece.led)) & 0xf;
                    var color = type.leds[piece.led].colors[state - 1];
                    if (color !== undefined) {
                        item.emission = linearColor(color).map(function (c) {
                            return c * 1.2 + 0.12;
                        });
                    } else {
                        item.color = piece.color.map(function (c) {
                            return c * 0.18;
                        });
                    }
                }
                items.push(item);
            });
        });

        for (var place = 0; place < NUM_PLACES; place += 2) {
            if (!used[place] && !used[place + 1]) {
                addBlank("blank-full", [place * PLACE_PITCH, 0, 0]);
            } else {
                for (var i = place; i < place + 2; i++) {
                    if (!used[i]) {
                        addBlank("blank-half", [i * PLACE_PITCH, 0, 0]);
                    }
                }
            }
        }
        return items;
    };

    FrontPanel.prototype.drawItems = function (program, items, scene) {
        var gl = this.gl;
        items.forEach(function (item) {
            var piece = item.piece;
            if (!piece.vertexArray) {
                return;
            }
            var turn = item.turn || [1, 0];
            var center = item.center || [0, 0, 0];
            gl.uniform3fv(program.u_lo, piece.lo);
            gl.uniform3fv(program.u_size, piece.size);
            gl.uniform3fv(program.u_offset, item.offset);
            gl.uniform2fv(program.u_turn, turn);
            gl.uniform3fv(program.u_center, center);
            if (scene) {
                gl.uniform3fv(program.u_albedo, item.color || piece.color);
                gl.uniform3fv(program.u_emission, item.emission || [0, 0, 0]);
                gl.uniform1f(program.u_roughness, ROUGHNESS[piece.kind] || 0.5);
            }
            gl.bindVertexArray(piece.vertexArray);
            gl.drawElements(gl.TRIANGLES, piece.count, gl.UNSIGNED_SHORT, 0);
        });
    };

    FrontPanel.prototype.drawShadowMap = function (items) {
        var gl = this.gl;
        gl.bindFramebuffer(gl.FRAMEBUFFER, this.shadowFramebuffer);
        gl.viewport(0, 0, this.shadowSize, this.shadowSize);
        gl.enable(gl.DEPTH_TEST);
        gl.depthMask(true);
        gl.clear(gl.DEPTH_BUFFER_BIT);
        gl.useProgram(this.shadowProgram.program);
        gl.uniformMatrix4fv(this.shadowProgram.u_viewProjection, false, this.lightMatrix);
        this.drawItems(this.shadowProgram, items, false);
    };

    // The name on the mask of a module without a mesh, or the picture of the mask
    FrontPanel.prototype.getDecal = function (type) {
        if (type.decal) {
            return type.decal;
        }
        var gl = this.gl;
        var picture = document.createElement("canvas");
        var context = picture.getContext("2d");
        if (type.mask) {
            picture.width = type.mask.width;
            picture.height = type.mask.height;
            context.putImageData(new ImageData(new Uint8ClampedArray(type.mask.pixels.buffer, type.mask.pixels.byteOffset, type.mask.width * type.mask.height * 4), type.mask.width, type.mask.height), 0, 0);
        } else {
            // twice the pixels of a picture of the mask
            picture.width = Math.round(2 * MASK_PIXELS_PER_MM * PLACE_PITCH * getTypeWidth(type));
            picture.height = Math.round(2 * MASK_PIXELS_PER_MM * MASK_HEIGHT);
            context.fillStyle = "#3b3b3b";
            context.textAlign = "center";
            var fontSize = 48;
            do {
                context.font = "600 " + fontSize + "px 'Roboto Condensed', 'Arial Narrow', Arial, sans-serif";
                fontSize -= 2;
            } while (context.measureText(type.name).width > picture.width - 40 && fontSize > 10);
            context.fillText(type.name, picture.width / 2, 280);
        }
        var texture = this.createTexture(gl.LINEAR_MIPMAP_LINEAR, gl.LINEAR);
        gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, true);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, picture);
        gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
        gl.generateMipmap(gl.TEXTURE_2D);
        type.decal = {
            texture: texture,
            width: PLACE_PITCH * getTypeWidth(type),
            height: MASK_HEIGHT
        };
        return type.decal;
    };

    // the names, the LEDs that are not in a mesh, the light around the LEDs, the
    // pointer of the knob
    FrontPanel.prototype.drawDecals = function () {
        var self = this;
        var gl = this.gl;
        var program = this.decalProgram;
        gl.useProgram(program.program);
        gl.bindVertexArray(this.emptyVertexArray);
        gl.uniformMatrix4fv(program.u_viewProjection, false, this.camera.viewProjection);
        gl.uniform1i(program.u_picture, 0);
        gl.activeTexture(gl.TEXTURE0);
        gl.enable(gl.BLEND);
        // the colors are multiplied by the alpha
        gl.blendFuncSeparate(gl.ONE, gl.ONE_MINUS_SRC_ALPHA, gl.ZERO, gl.ONE);
        gl.depthMask(false);

        function draw(kind, x, z, width, height, offset, color) {
            gl.uniform1i(program.u_kind, kind);
            gl.uniform4f(program.u_rect, x, z, width, height);
            gl.uniform3fv(program.u_offset, offset);
            gl.uniform4fv(program.u_color, color || [0, 0, 0, 0]);
            gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
        }

        function rgba(rgb, brightness, alpha) {
            return [(((rgb >> 16) & 0xff) / 255) * brightness, (((rgb >> 8) & 0xff) / 255) * brightness, ((rgb & 0xff) / 255) * brightness, alpha];
        }

        this.slots.forEach(function (slot, slotIndex) {
            var type = self.getModuleType(slot.shown);
            if (!type) {
                return;
            }
            var x = SLOT_PLACES[slotIndex] * PLACE_PITCH;
            if (!self.moduleMeshes[type.library]) {
                var decal = self.getDecal(type);
                gl.bindTexture(gl.TEXTURE_2D, decal.texture);
                draw(0, MASK_X, MASK_TOP, decal.width, decal.height, [x, slot.offset + MASK_FRONT - 0.1, 0]);
            }
            type.leds.forEach(function (led, index) {
                var position = getLedPosition(led);
                var color = led.colors[((slot.leds >> (4 * index)) & 0xf) - 1];
                var y = slot.offset + MASK_FRONT - 0.15;
                var r = position.radius;
                if (self.moduleMeshes[type.library]) {
                    if (!led.hasPiece && color !== undefined) {
                        // the lens of the mesh lights
                        draw(1, position.x - r, position.z + r, 2 * r, 2 * r, [x, y - 0.15, 0], rgba(color, 1, 1));
                    }
                } else {
                    draw(1, position.x - r - 0.3, position.z + r + 0.3, 2 * r + 0.6, 2 * r + 0.6, [x, y, 0], [0.12, 0.12, 0.13, 1]);
                    draw(1, position.x - r, position.z + r, 2 * r, 2 * r, [x, y - 0.03, 0], color !== undefined ? rgba(color, 1, 1) : rgba(led.colors.length == 1 ? led.colors[0] : 0xc0c0c0, 0.32, 1));
                }
                if (color !== undefined) {
                    var glow = 3.2 * r;
                    draw(2, position.x - glow, position.z + glow, 2 * glow, 2 * glow, [x, y - 1.2, 0], rgba(color, 1, 0.85));
                    // the bright middle
                    draw(2, position.x - r, position.z + r, 2 * r, 2 * r, [x, y - 1.25, 0], [1, 1, 1, 0.6]);
                }
            });
        });

        if (this.enclosure) {
            // dots along the radius: the program has no turned rectangle
            var angle = (this.knobPosition * KNOB_DEGREES_PER_DETENT * Math.PI) / 180;
            var y = KNOB.front - 0.05 + this.knobButton.depth * KNOB_TRAVEL;
            for (var distance = 5.4; distance <= 9; distance += 0.3) {
                draw(1, KNOB.x + Math.sin(angle) * distance - 0.6, KNOB.z + Math.cos(angle) * distance + 0.6, 1.2, 1.2, [0, y, 0], [1, 1, 1, 1]);
            }
        }

        gl.disable(gl.BLEND);
        gl.depthMask(true);
    };

    FrontPanel.prototype.drawScene = function (items) {
        var gl = this.gl;
        gl.bindFramebuffer(gl.FRAMEBUFFER, this.sceneFramebuffer);
        gl.viewport(0, 0, this.width, this.height);
        if (this.pictureSize) {
            gl.clearColor(0, 0, 0, 0);
        } else {
            gl.clearColor(BACKGROUND[0] / 255, BACKGROUND[1] / 255, BACKGROUND[2] / 255, 1);
        }
        gl.enable(gl.DEPTH_TEST);
        gl.depthMask(true);
        gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);

        var program = this.sceneProgram;
        gl.useProgram(program.program);
        gl.uniformMatrix4fv(program.u_viewProjection, false, this.camera.viewProjection);
        gl.uniformMatrix4fv(program.u_lightMatrix, false, this.lightMatrix);
        gl.uniform3fv(program.u_eye, this.camera.eye);
        gl.uniform3fv(program.u_light, this.light);
        gl.uniform1f(program.u_alpha, 1);
        // not the unit 0: the pictures are there, and a sampler2D can't have a
        // texture that is compared
        gl.uniform1i(program.u_shadowMap, 2);
        gl.activeTexture(gl.TEXTURE2);
        gl.bindTexture(gl.TEXTURE_2D, this.shadowMap);
        gl.activeTexture(gl.TEXTURE0);
        this.drawItems(program, items, true);

        if (this.enclosure) {
            // the place of the display: alpha 0
            program = this.decalProgram;
            gl.useProgram(program.program);
            gl.bindVertexArray(this.emptyVertexArray);
            gl.uniformMatrix4fv(program.u_viewProjection, false, this.camera.viewProjection);
            gl.uniform1i(program.u_kind, 3);
            gl.uniform4f(program.u_rect, DISPLAY.x, DISPLAY.z, DISPLAY.width, DISPLAY.height);
            gl.uniform3f(program.u_offset, 0, DISPLAY.y, 0);
            gl.uniform4f(program.u_color, 0, 0, 0, 0);
            gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
        }

        this.drawDecals();

        gl.bindFramebuffer(gl.READ_FRAMEBUFFER, this.sceneFramebuffer);
        gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, this.resolvedFramebuffer);
        gl.blitFramebuffer(0, 0, this.width, this.height, 0, 0, this.width, this.height, gl.COLOR_BUFFER_BIT, gl.NEAREST);
    };

    // Draws what changed since the last call.
    FrontPanel.prototype.draw = function () {
        var gl = this.gl;
        if (this.contextLost || this.canvas.clientWidth == 0) {
            return;
        }

        if (this.updateView()) {
            this.sceneChanged = true;
        }
        var buttonsMove = this.updateButtons();
        if (this.updateSlides() || buttonsMove) {
            this.sceneChanged = this.shadowChanged = true;
        }
        if (!this.sceneChanged && !this.displayChanged) {
            return;
        }

        if (this.sceneChanged) {
            this.sceneChanged = false;
            this.resize();
            this.updateCamera();
            var items = this.getItems();
            if (this.shadowChanged) {
                this.shadowChanged = false;
                this.drawShadowMap(items);
            }
            this.drawScene(items);
        }
        this.displayChanged = false;

        // u, v of the display -> x, y, w of the picture
        var m = this.camera.viewProjection;
        var columns = [
            [DISPLAY.width, 0, 0, 0],
            [0, 0, -DISPLAY.height, 0],
            [DISPLAY.x, DISPLAY.y, DISPLAY.z, 1]
        ];
        var ndcFromDisplay = new Float32Array(9);
        columns.forEach(function (column, i) {
            [0, 1, 3].forEach(function (row, j) {
                ndcFromDisplay[i * 3 + j] = m[row] * column[0] + m[4 + row] * column[1] + m[8 + row] * column[2] + m[12 + row] * column[3];
            });
        });

        gl.bindFramebuffer(gl.FRAMEBUFFER, null);
        gl.viewport(0, 0, this.width, this.height);
        gl.disable(gl.DEPTH_TEST);
        gl.useProgram(this.fullProgram.program);
        gl.uniformMatrix3fv(this.fullProgram.u_displayFromNdc, false, invert3(ndcFromDisplay));
        gl.uniform1i(this.fullProgram.u_transparent, this.pictureSize ? 1 : 0);
        gl.uniform1i(this.fullProgram.u_scene, 0);
        gl.uniform1i(this.fullProgram.u_display, 1);
        gl.activeTexture(gl.TEXTURE1);
        gl.bindTexture(gl.TEXTURE_2D, this.displayTexture);
        gl.activeTexture(gl.TEXTURE0);
        gl.bindTexture(gl.TEXTURE_2D, this.sceneTexture);
        gl.bindVertexArray(this.emptyVertexArray);
        gl.drawArrays(gl.TRIANGLES, 0, 3);
    };

    // Only what is around BB3+ stays transparent: the openings one can look through
    // (USB-C, beside the buttons) get the color of the background, as on the page.
    function fillOpenings(image) {
        var width = image.width;
        var height = image.height;
        var data = image.data;
        // 1: around BB3+, reached from the edges of the picture
        var around = new Uint8Array(width * height);
        var stack = [];
        function visit(x, y) {
            var i = y * width + x;
            if (x >= 0 && x < width && y >= 0 && y < height && !around[i] && data[4 * i + 3] == 0) {
                around[i] = 1;
                stack.push(i);
            }
        }
        for (var x = 0; x < width; x++) {
            visit(x, 0);
            visit(x, height - 1);
        }
        for (var y = 0; y < height; y++) {
            visit(0, y);
            visit(width - 1, y);
        }
        while (stack.length > 0) {
            var i = stack.pop();
            x = i % width;
            y = (i - x) / width;
            visit(x - 1, y);
            visit(x + 1, y);
            visit(x, y - 1);
            visit(x, y + 1);
        }

        // the smoothed edge of BB3+
        function isEdge(x, y) {
            for (var y1 = Math.max(y - 1, 0); y1 <= Math.min(y + 1, height - 1); y1++) {
                for (var x1 = Math.max(x - 1, 0); x1 <= Math.min(x + 1, width - 1); x1++) {
                    if (around[y1 * width + x1]) {
                        return true;
                    }
                }
            }
            return false;
        }
        for (i = 0; i < around.length; i++) {
            var alpha = data[4 * i + 3] / 255;
            if (alpha < 1 && !around[i] && !isEdge(i % width, Math.floor(i / width))) {
                for (var k = 0; k < 3; k++) {
                    data[4 * i + k] = Math.round(data[4 * i + k] * alpha + BACKGROUND[k] * (1 - alpha));
                }
                data[4 * i + 3] = 255;
            }
        }
    }

    // A canvas with BB3+ as it is seen now, transparent around it. Its size doesn't
    // depend on the size on the page.
    FrontPanel.prototype.getPicture = function () {
        if (this.contextLost || this.canvas.clientWidth == 0) {
            throw new Error("BB3+ is not drawn");
        }
        var aspect = this.rotationEnabled ?
            this.canvas.clientWidth / this.canvas.clientHeight :
            (VIEW_BOX.x2 - VIEW_BOX.x1) / (VIEW_BOX.z2 - VIEW_BOX.z1);
        this.pictureSize = { width: PICTURE_SIZE * Math.min(aspect, 1), height: PICTURE_SIZE / Math.max(aspect, 1) };

        var picture = document.createElement("canvas");
        try {
            this.sceneChanged = true;
            this.draw();
            picture.width = this.width;
            picture.height = this.height;
            // at once: what is drawn is lost after this task
            var context = picture.getContext("2d");
            context.drawImage(this.canvas, 0, 0);
            var image = context.getImageData(0, 0, picture.width, picture.height);
            fillOpenings(image);
            context.putImageData(image, 0, 0);
        } finally {
            // the page shows only this one
            this.pictureSize = null;
            this.sceneChanged = true;
            this.draw();
        }
        return picture;
    };

    ////////////////////////////////////////////////////////////////////////////
    // The mouse and the touch

    // What is at the point of the page: { what: "knob" | "switch" | "display" |
    // "led" | null, ... }
    FrontPanel.prototype.pick = function (event) {
        if (!this.camera || !this.enclosure) {
            return { what: null };
        }
        var ray = this.getRay(event);

        for (var y = KNOB.front; y <= KNOB.back; y += 1.4) {
            var p = this.intersect(ray, y);
            if (p && Math.hypot(p.x - KNOB.x, p.z - KNOB.z) <= KNOB.radius) {
                return { what: "knob" };
            }
        }

        p = this.intersect(ray, SWITCH.front);
        if (p && p.x >= SWITCH.x1 && p.x <= SWITCH.x2) {
            for (var i = 0; i < SWITCH_COUNT; i++) {
                var z = SWITCH.z1 - i * SWITCH.pitch;
                if (p.z >= z && p.z <= z + SWITCH.height) {
                    return { what: "switch", index: i };
                }
            }
        }

        p = this.intersect(ray, DISPLAY.y);
        if (p && p.x >= DISPLAY.x && p.x <= DISPLAY.x + DISPLAY.width && p.z <= DISPLAY.z && p.z >= DISPLAY.z - DISPLAY.height) {
            return { what: "display" };
        }

        p = this.intersect(ray, MASK_FRONT);
        for (i = 0; p && i < this.slots.length; i++) {
            var type = this.getModuleType(this.slots[i].shown);
            var leds = type ? type.leds : [];
            for (var j = 0; j < leds.length; j++) {
                var position = getLedPosition(leds[j]);
                if (Math.hypot(p.x - SLOT_PLACES[i] * PLACE_PITCH - position.x, p.z - position.z) <= position.radius + 1) {
                    return { what: "led", name: leds[j].name };
                }
            }
        }
        return { what: null };
    };

    FrontPanel.prototype.sendDisplayPointer = function (event, pressed) {
        var p = this.camera && this.intersect(this.getRay(event), DISPLAY.y);
        if (this.enabled && p && this.displayWidth) {
            this.callbacks.onDisplayPointer(
                Math.round(((p.x - DISPLAY.x) / DISPLAY.width) * this.displayWidth),
                Math.round(((DISPLAY.z - p.z) / DISPLAY.height) * this.displayHeight),
                pressed,
                !!this.grabbed && this.grabbed.isPinch
            );
        }
    };

    // clockwise from the top, null close to the center
    FrontPanel.prototype.getKnobAngle = function (event) {
        var p = this.intersect(this.getRay(event), KNOB.front);
        if (!p || Math.hypot(p.x - KNOB.x, p.z - KNOB.z) < KNOB_DEAD_RADIUS) {
            return null;
        }
        return (Math.atan2(p.x - KNOB.x, p.z - KNOB.z) * 180) / Math.PI;
    };

    // The knob goes in only by a click, when the mouse button is released: before
    // that it isn't known if the user will turn it.
    FrontPanel.prototype.startKnob = function (event) {
        this.grabbed = { what: "knob", x: event.clientX, y: event.clientY, dragged: false, angle: this.getKnobAngle(event), turned: 0 };
    };

    FrontPanel.prototype.moveKnob = function (event) {
        var knob = this.grabbed;
        if (Math.hypot(event.clientX - knob.x, event.clientY - knob.y) >= KNOB_DRAG_DISTANCE) {
            knob.dragged = true;
        }
        var angle = this.getKnobAngle(event);
        if (angle !== null && knob.angle !== null) {
            var change = angle - knob.angle;
            knob.turned += change > 180 ? change - 360 : change < -180 ? change + 360 : change;
        }
        knob.angle = angle;
        var detents = Math.trunc(knob.turned / KNOB_DEGREES_PER_DETENT);
        if (detents != 0) {
            // close to the center a short move is enough for a detent
            knob.dragged = true;
            knob.turned -= detents * KNOB_DEGREES_PER_DETENT;
            this.callbacks.onKnobTurn(detents);
        }
    };

    FrontPanel.prototype.endKnob = function (cancelled) {
        if (!this.grabbed.dragged && !cancelled) {
            this.pressButton(this.knobButton, true);
            this.pressButton(this.knobButton, false);
            this.callbacks.onKnobClick();
        }
    };

    // ends what the user holds
    FrontPanel.prototype.release = function (event) {
        var grabbed = this.grabbed;
        if (!grabbed) {
            return;
        }
        if (grabbed.what == "knob") {
            this.endKnob(!event || event.type == "pointercancel");
        } else if (grabbed.what == "switch") {
            this.pressButton(this.switchButtons[grabbed.index], false);
            this.callbacks.onUserSwitch(grabbed.index, false);
        } else if (grabbed.what == "display" && event) {
            this.sendDisplayPointer(event, false);
        }
        this.grabbed = null;
    };

    FrontPanel.prototype.releaseAll = function () {
        this.release(null);
    };

    FrontPanel.prototype.moveView = function (event) {
        var view = this.view;
        var grabbed = this.grabbed;
        var dx = event.clientX - grabbed.x;
        var dy = event.clientY - grabbed.y;
        grabbed.x = event.clientX;
        grabbed.y = event.clientY;
        if (grabbed.pan) {
            var camera = this.camera;
            var mmPerPixel = (2 * camera.tanY * camera.distance) / this.canvas.clientHeight;
            ["x", "y", "z"].forEach(function (name, k) {
                view[name] += (camera.up[k] * dy - camera.right[k] * dx) * mmPerPixel;
            });
        } else {
            view.azimuth -= dx * 0.35;
            view.elevation = Math.max(-89, Math.min(89, view.elevation + dy * 0.35));
        }
        this.sceneChanged = true;
    };

    var TITLES = {
        knob: "Encoder: drag it around or use the wheel to turn it, click to press it",
        display: ""
    };

    FrontPanel.prototype.updateHover = function (event) {
        var picked = this.pick(event);
        this.canvas.style.cursor = picked.what == "knob" || picked.what == "switch" ? "pointer" : picked.what == "led" ? "help" : picked.what === null && this.rotationEnabled ? "grab" : "default";
        var title = picked.what == "switch" ? "User switch " + (picked.index + 1) : picked.what == "led" ? picked.name : TITLES[picked.what] || "";
        if (this.canvas.title != title) {
            this.canvas.title = title;
        }
        if (picked.what == "display") {
            this.sendDisplayPointer(event, false);
        }
    };

    FrontPanel.prototype.initInput = function () {
        var self = this;
        var canvas = this.canvas;

        canvas.addEventListener("pointerdown", function (event) {
            canvas.focus();
            event.preventDefault();
            if (self.grabbed || !self.camera) {
                return;
            }
            var picked = self.pick(event);
            if (event.button == 1) {
                if (self.enabled && picked.what == "display") {
                    self.callbacks.onDisplayClick();
                }
                return;
            }
            if (event.button == 0 && self.enabled) {
                if (picked.what == "display") {
                    self.grabbed = { what: "display", isPinch: event.shiftKey };
                    self.sendDisplayPointer(event, true);
                } else if (picked.what == "switch") {
                    self.grabbed = { what: "switch", index: picked.index };
                    self.pressButton(self.switchButtons[picked.index], true);
                    self.callbacks.onUserSwitch(picked.index, true);
                } else if (picked.what == "knob") {
                    self.startKnob(event);
                }
            }
            if (!self.grabbed && self.rotationEnabled) {
                self.grabbed = { what: "view", x: event.clientX, y: event.clientY, pan: event.button == 2 || event.shiftKey };
                canvas.style.cursor = "grabbing";
            }
            if (self.grabbed) {
                self.grabbed.pointerId = event.pointerId;
                canvas.setPointerCapture(event.pointerId);
            }
        });

        canvas.addEventListener("pointermove", function (event) {
            if (!self.grabbed) {
                self.updateHover(event);
            } else if (self.grabbed.pointerId == event.pointerId) {
                if (self.grabbed.what == "display") {
                    self.sendDisplayPointer(event, true);
                } else if (self.grabbed.what == "knob") {
                    self.moveKnob(event);
                } else if (self.grabbed.what == "view") {
                    self.moveView(event);
                }
            }
        });

        function onPointerUp(event) {
            if (self.grabbed && self.grabbed.pointerId == event.pointerId) {
                self.release(event);
                self.updateHover(event);
            }
        }
        canvas.addEventListener("pointerup", onPointerUp);
        canvas.addEventListener("pointercancel", onPointerUp);

        canvas.addEventListener("contextmenu", function (event) {
            event.preventDefault();
        });

        // a notch of the wheel is 100 pixels, or 3 lines
        var wheelRemainder = 0;
        canvas.addEventListener(
            "wheel",
            function (event) {
                var notches = event.deltaMode == WheelEvent.DOM_DELTA_PIXEL ? event.deltaY / 100 : event.deltaMode == WheelEvent.DOM_DELTA_LINE ? event.deltaY / 3 : event.deltaY;
                var what = self.pick(event).what;
                if (what != "knob" && what != "display") {
                    // else the page scrolls
                    if (self.rotationEnabled) {
                        event.preventDefault();
                        self.view.zoom = Math.max(0.4, Math.min(6, self.view.zoom * Math.pow(1.12, -notches)));
                        self.sceneChanged = true;
                    }
                    return;
                }
                event.preventDefault();
                if (!self.enabled) {
                    return;
                }
                wheelRemainder -= notches;
                var steps = Math.trunc(wheelRemainder);
                if (steps != 0) {
                    wheelRemainder -= steps;
                    steps = Math.max(-99, Math.min(99, steps));
                    if (what == "knob") {
                        self.callbacks.onKnobTurn(steps);
                    } else {
                        self.callbacks.onDisplayWheel(steps);
                    }
                }
            },
            { passive: false }
        );
    };

    return FrontPanel;
})();
