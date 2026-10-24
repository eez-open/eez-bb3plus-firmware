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

// Tracking (OUTPut:TRACk, src/bb3/tracking/tracking.h): the power channels of
// the group take the same settings. CH1 and CH2 are DCP405+, CH3 the demo PSU
// (another module type, with shorter command patterns).

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const slots = { 1: "dcp405plus", 2: "dcp405plus", 3: "demo-psu" };
const options = { slots };

async function channelValue(bb3, channel, query) {
    await bb3.write(`INST:SEL CH${channel}`);
    return bb3.queryFloat(query);
}

// a module page sets the field: it reaches the module in the next frames
async function setFieldAsPage(bb3, slot, field, value) {
    await bb3.write(`DEBU:MOD:FIEL ${slot},"${field}",${value}`);
    await sleep(100);
}

test("tracking: off at the start", options, async bb3 => {
    assert.equal(await bb3.query("OUTP:TRAC? (@101,201,301)"), "0,0,0");
});

test("tracking: entering merges the settings", options, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:LIM 30");
    await bb3.write("VOLT 10");
    await bb3.write("CURR 1");
    await bb3.write("OUTP ON");
    await bb3.write("INST:SEL CH2");
    await bb3.write("VOLT 5");
    await bb3.write("CURR 2");
    await bb3.write("VOLT:PROT:STAT ON");

    await bb3.write("OUTP:TRAC (@101,201)");
    assert.equal(await bb3.query("OUTP:TRAC? (@101,201,301)"), "1,1,0");

    for (const channel of [1, 2]) {
        assertNear(await channelValue(bb3, channel, "VOLT?"), 5, { abs: 1e-3 });
        assertNear(await channelValue(bb3, channel, "CURR?"), 1, { abs: 1e-3 });
        assertNear(await channelValue(bb3, channel, "VOLT:LIM?"), 30, { abs: 1e-3 });
        assert.equal(await bb3.query("VOLT:PROT:STAT?"), "1");
        assert.equal(await bb3.query(`OUTP? (@${channel}01)`), "0");
    }
});

test("tracking: a command goes to the group", options, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,201)");

    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 7");
    assertNear(await channelValue(bb3, 2, "VOLT?"), 7, { abs: 1e-3 });

    // header suffix addressing
    await bb3.write("SOUR2:CURR 0.5");
    assertNear(await channelValue(bb3, 1, "CURR?"), 0.5, { abs: 1e-3 });

    // channel list addressing, applied at one sync pulse
    await bb3.write("OUTP ON,(@101)");
    assert.equal(await bb3.query("OUTP? (@101,201)"), "1,1");
    await bb3.write("OUTP OFF,(@201)");
    assert.equal(await bb3.query("OUTP? (@101,201)"), "0,0");

    // a channel outside the group is not changed
    await bb3.write("INST:SEL CH3");
    await bb3.write("VOLT 3");
    assertNear(await channelValue(bb3, 1, "VOLT?"), 7, { abs: 1e-3 });
});

test("tracking: commands that make the channels different are refused", options, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,201)");
    await bb3.write("INST:SEL CH2");
    await bb3.expectError("SENS:CURR:RANG 0.05", 313);
    await bb3.expectError("VOLT:PROG EXT", 313);
    await bb3.write("OUTP:TRAC OFF");
    await bb3.write("SENS:CURR:RANG 0.05");
});

test("tracking: off leaves the settings, the channels are independent again", options, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,201)");
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 8");
    await bb3.write("OUTP:TRAC OFF");
    assert.equal(await bb3.query("OUTP:TRAC? (@101,201)"), "0,0");
    assertNear(await channelValue(bb3, 2, "VOLT?"), 8, { abs: 1e-3 });
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 9");
    assertNear(await channelValue(bb3, 2, "VOLT?"), 8, { abs: 1e-3 });
});

test("tracking: invalid groups", options, async bb3 => {
    await bb3.expectError("OUTP:TRAC (@101)", -224);
    await bb3.expectError("OUTP:TRAC ON", -224);
    assert.equal(await bb3.query("OUTP:TRAC? (@101,201)"), "0,0");
});

test("tracking: ALL", options, async bb3 => {
    await bb3.write("OUTP:TRAC ALL");
    assert.equal(await bb3.query("OUTP:TRAC? (@101,201,301)"), "1,1,1");
});

test("tracking: a field set by a module page goes to the group", options, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,201)");
    await setFieldAsPage(bb3, 1, "ch_u_set", 6);
    assertNear(await channelValue(bb3, 2, "VOLT?"), 6, { abs: 1e-3 });

    // refused: remote programming
    await bb3.write("INST:SEL CH2");
    const before = await bb3.query("VOLT:PROG?");
    await setFieldAsPage(bb3, 2, "ch_rprog", 1);
    assert.equal(await bb3.query("VOLT:PROG?"), before);
    await bb3.write("OUTP:TRAC OFF");
    await setFieldAsPage(bb3, 2, "ch_rprog", 1);
    assert.notEqual(await bb3.query("VOLT:PROG?"), before);
});

test("tracking: *RST clears the group", options, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,201)");
    await bb3.write("*RST");
    assert.equal(await bb3.query("OUTP:TRAC? (@101,201)"), "0,0");
});

test("tracking: saved in the profile", options, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,201)");
    await bb3.write("*SAV 1");
    await bb3.write("OUTP:TRAC OFF");
    await bb3.write("*RCL 1");
    assert.equal(await bb3.query("OUTP:TRAC? (@101,201,301)"), "1,1,0");
});

test("tracking: modules of different types", options, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,301)");

    // the demo PSU has [SOURce#]:VOLTage[:LEVel], the DCP405+ a longer pattern
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT 12");
    assertNear(await channelValue(bb3, 3, "VOLT?"), 12, { abs: 1e-3 });

    // checked against the range of both before anything is sent: OVP up to
    // 40 V on the DCP405+, 42 V on the demo PSU
    await bb3.write("INST:SEL CH3");
    const before = await bb3.queryFloat("VOLT:PROT?");
    await bb3.expectError("VOLT:PROT 41", -222);
    assertNear(await channelValue(bb3, 3, "VOLT:PROT?"), before, { abs: 1e-3 });

    // MAX is the lowest MAX of the group
    await bb3.write("VOLT:PROT MAX");
    assertNear(await channelValue(bb3, 1, "VOLT:PROT?"), 40, { abs: 1e-3 });
    assertNear(await channelValue(bb3, 3, "VOLT:PROT?"), 40, { abs: 1e-3 });
});

test("tracking: a list goes to the group", options, async bb3 => {
    await bb3.write("INST:SEL CH2");
    await bb3.write("LIST:COUN 3");
    await bb3.write("OUTP:TRAC (@101,201)");
    // entering the group resets the lists
    assert.equal(await bb3.query("LIST:COUN?"), "1");

    await bb3.write("INST:SEL CH1");
    await bb3.write("LIST:VOLT 1,2,3");
    await bb3.write("LIST:COUN 5");
    await bb3.write("INST:SEL CH2");
    assert.equal(await bb3.query("LIST:VOLT?"), "1,2,3");
    assert.equal(await bb3.query("LIST:COUN?"), "5");
});

test("tracking: entering merges the exit condition, the output trigger and OTP", options, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("TRIG:EXIT:COND LAST");
    await bb3.write("OUTP:TRIG OFF");
    await bb3.write("SYST:TEMP:PROT 70");
    await bb3.write("SYST:TEMP:PROT:DEL 20");
    await bb3.write("SYST:TEMP:PROT:STAT OFF");
    await bb3.write("INST:SEL CH2");
    await bb3.write("TRIG:EXIT:COND FIRS");
    await bb3.write("OUTP:TRIG OFF");
    await bb3.write("SYST:TEMP:PROT 60");
    await bb3.write("SYST:TEMP:PROT:DEL 30");
    await bb3.write("SYST:TEMP:PROT:STAT ON");

    await bb3.write("OUTP:TRAC (@101,201)");

    for (const channel of [1, 2]) {
        await bb3.write(`INST:SEL CH${channel}`);
        // the lists stop with the output off and the output is on at the
        // trigger, as BB3; OTP as the other protections
        assert.equal(await bb3.query("TRIG:EXIT:COND?"), "OFF", `CH${channel}`);
        assert.equal(await bb3.query("OUTP:TRIG?"), "1", `CH${channel}`);
        assert.equal(await bb3.query("SYST:TEMP:PROT:STAT?"), "1", `CH${channel}`);
        assertNear(await bb3.queryFloat("SYST:TEMP:PROT?"), 60, { abs: 1e-3 });
        assertNear(await bb3.queryFloat("SYST:TEMP:PROT:DEL?"), 20, { abs: 1e-3 });
    }
});

test("tracking: entering takes the function generator of the first channel", options, async bb3 => {
    await bb3.write("INST:SEL CH1");
    await bb3.write("VOLT:FUNC:SHAP SQU");
    await bb3.write("VOLT:FUNC:FREQ 50");
    await bb3.write("VOLT:FUNC:PHAS 90");
    const shape = await bb3.query("VOLT:FUNC:SHAP?");
    // the demo PSU, another module type
    await bb3.write("INST:SEL CH3");
    await bb3.write("VOLT:FUNC:SHAP SIN");
    await bb3.write("VOLT:FUNC:FREQ 20");
    await bb3.write("VOLT:FUNC:PHAS 0");
    assert.notEqual(await bb3.query("VOLT:FUNC:SHAP?"), shape);

    await bb3.write("OUTP:TRAC (@101,301)");

    await bb3.write("INST:SEL CH3");
    assert.equal(await bb3.query("VOLT:FUNC:SHAP?"), shape);
    assertNear(await bb3.queryFloat("VOLT:FUNC:FREQ?"), 50, { abs: 1e-3 });
    assertNear(await bb3.queryFloat("VOLT:FUNC:PHAS?"), 90, { abs: 1e-3 });
});

test("tracking: a page sets the exit condition of the group", options, async bb3 => {
    await bb3.write("OUTP:TRAC (@101,201)");
    await setFieldAsPage(bb3, 1, "ch_trigger_on_list_stop", 2);
    await bb3.write("INST:SEL CH2");
    assert.equal(await bb3.query("TRIG:EXIT:COND?"), "LAST");
});
