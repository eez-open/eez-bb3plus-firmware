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

// SCPI commands of the BIO2210 (module-bio2210 scpi.c). In the slot 2: DIN (@201),
// DOUT (@202), AIN1 .. AIN8 (@203:210), AOUT1, AOUT2 (@211:212), PWM1 .. PWM4 (@213:216),
// SW1 .. SW7 (@217:223). The simulator connects DOUT1 .. DOUT7 to DIN1 .. DIN7, AOUT1 and
// AOUT2 to AIN3 and AIN4, +VIO to AIN5, and AIN2 to SW1 (src/simulator/hw_sim.c of the
// module).

import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";

import { assertNear, test } from "../lib/bb3test.mjs";

const slots = { 2: "bio2210" };

// waits until the value of the query is close to the expected one
async function waitNear(bb3, query, expected, abs) {
    let value;
    for (let i = 0; i < 30; i++) {
        value = await bb3.queryFloat(query);
        if (Math.abs(value - expected) <= abs) {
            return;
        }
        await sleep(50);
    }
    assertNear(value, expected, { abs });
}

const unquote = text => text.split(",").map(item => item.replace(/^"|"$/g, ""));

test("bio2210 channels", { slots }, async bb3 => {
    assert.equal(await bb3.queryStr("SYST:SLOT:MOD? 2"), "BIO2210");
    assert.deepEqual(unquote(await bb3.query("SYST:CHAN:FUNC:CAT? (@202)")), [1, 2, 3, 4, 5, 6, 7].flatMap(pin => ["DIG", `DOUT${pin}`]));
    assert.deepEqual(unquote(await bb3.query("SYST:CHAN:FUNC:CAT? (@212)")), ["U", "AOUT2"]);
    assert.deepEqual(unquote(await bb3.query("SYST:CHAN:FUNC:CAT? (@217)")), ["DIG", "SW1"]);
    assert.deepEqual(unquote(await bb3.query("SYST:CHAN:FUNC:CAT? (@223)")), ["DIG", "SW7"]);
});

test("bio2210 digital inputs and outputs", { slots }, async bb3 => {
    await bb3.write("INST:SEL (@202)");
    for (const state of [0x55, 0x2a, 0x7f, 0]) {
        await bb3.write(`SOUR:DIG:DATA ${state}`);
        assert.equal(await bb3.queryInt("SOUR:DIG:DATA?"), state);
        assert.equal(await bb3.queryInt("MEAS:DIG? (@201)"), state);
    }
    await bb3.expectError("SOUR:DIG:DATA 128", -224);
    await bb3.expectError("MEAS:DIG? (@202)", -241);

    assert.equal(await bb3.queryFloat("SOUR:DIG:VIO?"), 1.8);
    await waitNear(bb3, "MEAS:VOLT? (@207)", 1.8, 0.01);
    await bb3.write("SOUR:DIG:VIO 3.3");
    assert.equal(await bb3.queryFloat("SOUR:DIG:VIO?"), 3.3);
    await waitNear(bb3, "MEAS:VOLT? (@207)", 3.3, 0.01);
    await bb3.expectError("SOUR:DIG:VIO 5", -224);
});

test("bio2210 low-side switches", { slots }, async bb3 => {
    assert.equal(await bb3.query("ROUT:CLOS? (@217:223)"), "0,0,0,0,0,0,0");
    await waitNear(bb3, "MEAS:VOLT? (@204)", 12, 0.05);
    await bb3.write("ROUT:CLOS (@217,219)");
    assert.equal(await bb3.query("ROUT:CLOS? (@217:223)"), "1,0,1,0,0,0,0");
    await waitNear(bb3, "MEAS:VOLT? (@204)", 0.9, 0.05);
    await bb3.write("ROUT:OPEN (@217)");
    assert.equal(await bb3.query("ROUT:CLOS? (@217:219)"), "0,0,1");
    await bb3.write("ROUT:CLOS (@223)");
    await bb3.write("INST:SEL (@223)");
    await bb3.write("ROUT:OPEN:ALL");
    assert.equal(await bb3.query("ROUT:CLOS? (@217:223)"), "0,0,0,0,0,0,0");
    await bb3.expectError("ROUT:CLOS (@216)", -241);
});

test("bio2210 analog inputs and outputs", { slots }, async bb3 => {
    await waitNear(bb3, "MEAS:VOLT? (@203)", 24, 0.05);
    assertNear(await bb3.queryFloat("SENS:VOLT:RANG:UPP? (@203)"), 104.7, { abs: 0.01 });
    assertNear(await bb3.queryFloat("SENS:VOLT:RANG:UPP? (@205)"), 10.391, { abs: 0.001 });
    for (const [aout, ain] of [[211, 205], [212, 206]]) {
        await bb3.write(`INST:SEL (@${aout})`);
        for (const voltage of [10, 2.5, 0]) {
            await bb3.write(`VOLT ${voltage}`);
            assert.equal(await bb3.queryFloat("VOLT?"), voltage);
            await waitNear(bb3, `MEAS:VOLT? (@${ain})`, voltage, 0.006);
        }
        assert.equal(await bb3.queryFloat("VOLT? MAX"), 10);
        await bb3.expectError("VOLT 10.1", -222);
    }

    await bb3.write("SENS:NPLC 25,(@203:210)");
    assert.equal(await bb3.query("SENS:NPLC? (@203,210)"), "25,25");
    assert.equal(await bb3.queryFloat("SENS:APER? (@203)"), 0.5);
    await bb3.expectError("SENS:NPLC 26,(@203)", -224);
});

test("bio2210 function generator", { slots }, async bb3 => {
    await bb3.write("INST:SEL (@211)");
    await bb3.write("VOLT:FUNC:SHAP SQU");
    assert.equal(await bb3.queryFloat("VOLT:FUNC:FREQ? MAX"), 100000);
    await bb3.write("VOLT:FUNC:FREQ 100000");
    await bb3.expectError("VOLT:FUNC:FREQ 100001", -222);
    await bb3.write("VOLT:FUNC:FREQ 0.5");
    await bb3.write("VOLT:FUNC:AMPL 4");
    await bb3.write("VOLT:FUNC:OFFS 5");
    await bb3.expectError("VOLT:FUNC:OFFS 9", -222);
    await bb3.write("VOLT:MODE FUNC");
    await bb3.write("INST:SEL (@202)");
    await bb3.write("SOUR:DIG:MODE 3,FUNC");
    await bb3.write("SOUR:DIG:FUNC:FREQ 3,0.5");
    await bb3.write("SOUR:DIG:DATA 1");

    await bb3.write("INIT");
    // the first half of the period: high
    await waitNear(bb3, "MEAS:VOLT? (@205)", 7, 0.02);
    assert.equal(await bb3.queryInt("MEAS:DIG? (@201)"), 5);
    // the second one: low
    await sleep(1000);
    await waitNear(bb3, "MEAS:VOLT? (@205)", 3, 0.02);
    assert.equal(await bb3.queryInt("MEAS:DIG? (@201)"), 1);
    await bb3.write("ABOR");
    await waitNear(bb3, "MEAS:VOLT? (@205)", 0, 0.01);
    assert.equal(await bb3.queryInt("MEAS:DIG? (@201)"), 1);
});

test("bio2210 function generator, high frequencies", { slots }, async bb3 => {
    await bb3.write("INST:SEL (@202)");
    assert.equal(await bb3.queryFloat("SOUR:DIG:FUNC:FREQ? 1,MAX"), 1000000);
    await bb3.expectError("SOUR:DIG:FUNC:FREQ 1,1000001", -222);
    for (let pin = 1; pin <= 7; pin++) {
        await bb3.write(`SOUR:DIG:MODE ${pin},FUNC`);
        await bb3.write(`SOUR:DIG:FUNC:FREQ ${pin},${pin === 1 ? 1000000 : 1000 * pin}`);
    }

    // the average of 200 readings, with frequencies that spread them over the period
    await bb3.write("SENS:NPLC 25,(@205:206)");
    const voltages = [];
    for (const [channel, frequency, shape, duty, average] of [[211, 99307, "SIN", 50, 5], [212, 20307, "PULS", 25, 4]]) {
        await bb3.write(`INST:SEL (@${channel})`);
        await bb3.write(`VOLT:FUNC:SHAP ${shape}`);
        await bb3.write(`VOLT:FUNC:FREQ ${frequency}`);
        await bb3.write("VOLT:FUNC:AMPL 4");
        await bb3.write("VOLT:FUNC:OFFS 5");
        await bb3.write(`VOLT:FUNC:DUTY ${duty}`);
        await bb3.write("VOLT:MODE FUNC");
        voltages.push([channel - 6, average]);
    }

    await bb3.write("INIT");
    for (const [channel, average] of voltages) {
        await waitNear(bb3, `MEAS:VOLT? (@${channel})`, average, 0.05);
    }
    // DOUT4 at 4 kHz is high in some readings and low in others
    const levels = new Set();
    for (let i = 0; i < 100 && levels.size < 2; i++) {
        levels.add(await bb3.queryInt("MEAS:DIG? (@201)") & 8);
    }
    assert.equal(levels.size, 2);

    // a pin of the function generator can't be a PWM output
    await bb3.expectError("SOUR:PWM:STAT 1,(@213)", -221);

    await bb3.write("ABOR");
    for (const [channel] of voltages) {
        await waitNear(bb3, `MEAS:VOLT? (@${channel})`, 0, 0.01);
    }
    assert.equal(await bb3.queryInt("MEAS:DIG? (@201)"), 0);
});

test("bio2210 function generator on the switches", { slots }, async bb3 => {
    await bb3.write("INST:SEL (@217)");
    assert.equal(await bb3.queryFloat("SOUR:DIG:FUNC:FREQ? 1,MAX"), 100);
    await bb3.expectError("SOUR:DIG:FUNC:FREQ 1,101", -222);
    await bb3.expectError("SOUR:DIG:MODE 2,FUNC", -224);
    await bb3.write("SOUR:DIG:FUNC:FREQ 1,0.5");
    await bb3.write("SOUR:DIG:MODE 1,FUNC");
    assert.equal(await bb3.queryStr("SOUR:DIG:MODE? 1"), "FUNC");
    // SW2 stays as it is
    await bb3.write("ROUT:CLOS (@218)");

    await bb3.write("INIT");
    // the first half of the period: on
    await waitNear(bb3, "MEAS:VOLT? (@204)", 0.9, 0.05);
    // the second one: off
    await sleep(1000);
    await waitNear(bb3, "MEAS:VOLT? (@204)", 12, 0.05);
    await sleep(1000);
    await waitNear(bb3, "MEAS:VOLT? (@204)", 0.9, 0.05);
    await bb3.write("ABOR");
    await waitNear(bb3, "MEAS:VOLT? (@204)", 12, 0.05);
    assert.equal(await bb3.query("ROUT:CLOS? (@217:218)"), "0,1");
});

test("bio2210 PWM, the clock output and the pins in use", { slots }, async bb3 => {
    await bb3.write("SOUR:PWM:FREQ 100,(@213)");
    await bb3.write("SOUR:PWM:FREQ 2500,(@214)");
    await bb3.write("SOUR:PWM:FREQ 1000000,(@216)");
    assert.equal(await bb3.query("SOUR:PWM:FREQ? (@213:216)"), "100,2500,1000,1000000");
    await bb3.expectError("SOUR:PWM:FREQ 1000001,(@213)", -224);
    await bb3.write("SOUR:PWM:DUTY 100,(@213,214)");
    await bb3.write("SOUR:PWM:STAT 1,(@213,214)");
    assert.equal(await bb3.query("SOUR:PWM:STAT? (@213:216)"), "1,1,0,0");
    assert.equal(await bb3.queryInt("MEAS:DIG? (@201)"), 0x18);

    // the clock output and PWM3 are on DOUT6
    await bb3.write("INST:SEL (@202)");
    await bb3.write("SOUR:DIG:CLOC:FREQ 2000000");
    assert.equal(await bb3.queryFloat("SOUR:DIG:CLOC:FREQ?"), 2000000);
    await bb3.write("SOUR:DIG:CLOC ON");
    await bb3.expectError("SOUR:PWM:STAT 1,(@215)", -221);
    // none of the channels is turned on
    await bb3.expectError("SOUR:PWM:STAT 1,(@216,215)", -221);
    assert.equal(await bb3.queryInt("SOUR:PWM:STAT? (@216)"), 0);
    await bb3.expectError("SOUR:DIG:MODE 6,FUNC", -221);
    await bb3.expectError("SOUR:DIG:MODE 4,FUNC", -221);
    await bb3.write("SOUR:DIG:CLOC OFF");
    await bb3.write("SOUR:PWM:STAT 1,(@215)");

    await bb3.write("*RST");
    assert.equal(await bb3.query("SOUR:PWM:STAT? (@213:216)"), "0,0,0,0");
    assert.equal(await bb3.query("SOUR:PWM:FREQ? (@213:216)"), "1000,1000,1000,1000");
});

test("bio2210 UART", { slots }, async bb3 => {
    await bb3.write("INST:SEL (@201)");
    await bb3.expectError('COMM:UART:TRAN "abc"', -221);
    await bb3.write("COMM:UART:BAUD 9600");
    await bb3.write("COMM:UART:PAR EVEN");
    await bb3.write("COMM:UART:SBIT 2");
    assert.equal(await bb3.queryInt("COMM:UART:BAUD?"), 9600);
    assert.equal(await bb3.queryStr("COMM:UART:PAR?"), "EVEN");
    assert.equal(await bb3.queryInt("COMM:UART:SBIT?"), 2);
    await bb3.expectError("COMM:UART:BAUD 299", -222);
    await bb3.write("COMM:UART ON");
    // DOUT1 is in use
    await bb3.write("INST:SEL (@202)");
    await bb3.expectError("SOUR:DIG:MODE 1,FUNC", -221);

    // DOUT1 is connected to DIN1
    await bb3.write('COMM:UART:TRAN "a\\r\\n\\x00\\\\b"');
    assert.equal(await bb3.queryInt("COMM:UART:REC:COUN?"), 6);
    assert.equal(await bb3.queryStr("COMM:UART:REC?"), "a\\r\\n\\x00\\\\b");
    await bb3.write('COMM:UART:TRAN:DATA "01 a2 FF"');
    assert.equal(await bb3.queryStr("COMM:UART:REC:DATA? 2"), "01A2");
    assert.equal(await bb3.queryStr("COMM:UART:REC:DATA?"), "FF");
    assert.equal(await bb3.queryStr("COMM:UART:REC:DATA?"), "");
    await bb3.expectError('COMM:UART:TRAN "\\q"', -224);
    await bb3.expectError('COMM:UART:TRAN:DATA "0"', -224);
    assert.equal(await bb3.query("COMM:UART:REC:ERR?"), "0,0,0");

    // the longest transfer
    const data = Array.from({ length: 400 }, (_, i) => (i & 0xff).toString(16).toUpperCase().padStart(2, "0")).join("");
    await bb3.write(`COMM:UART:TRAN:DATA "${data}"`);
    assert.equal(await bb3.queryStr("COMM:UART:REC:DATA?"), data);
});

test("bio2210 SPI", { slots }, async bb3 => {
    await bb3.write("INST:SEL (@202)");
    assert.equal(await bb3.queryFloat("COMM:SPI:FREQ?"), 488281.25);
    await bb3.write("COMM:SPI:FREQ 1000000");
    assert.equal(await bb3.queryFloat("COMM:SPI:FREQ?"), 976562.5);
    await bb3.write("COMM:SPI:MODE 3");
    await bb3.write("COMM:SPI:CSEL 4");
    await bb3.expectError("COMM:SPI:CSEL 2", -222);
    await bb3.expectError('COMM:SPI:TRAN? "9F"', -221);
    await bb3.write("COMM:SPI ON");
    await bb3.expectError("SOUR:PWM:STAT 1,(@213)", -221);
    // not selected: high
    assert.equal(await bb3.queryInt("MEAS:DIG? (@201)"), 8);
    // DOUT3 is connected to DIN2
    assert.equal(await bb3.queryStr('COMM:SPI:TRAN? "9F 00 01"'), "9F0001");
    await bb3.write("COMM:SPI:CSEL 0");
    await bb3.write("SOUR:PWM:STAT 1,(@213)");
    await bb3.expectError("COMM:SPI:CSEL 4", -221);
    await bb3.write("COMM:SPI OFF");
});

test("bio2210 I2C", { slots }, async bb3 => {
    await bb3.write("INST:SEL (@201)");
    await bb3.write("COMM:I2C:FREQ 400000");
    assert.equal(await bb3.queryInt("COMM:I2C:FREQ?"), 400000);
    await bb3.expectError("COMM:I2C:FREQ 200000", -224);
    // the simulator has a device with 256 registers at 0x48
    assert.equal(await bb3.queryStr("COMM:I2C:SCAN?"), "48");
    await bb3.write('COMM:I2C:WRIT #H48,"10 AA 55"');
    assert.equal(await bb3.queryStr('COMM:I2C:TRAN? #H48,"10",2'), "AA55");
    await bb3.write('COMM:I2C:WRIT #H48,"11"');
    assert.equal(await bb3.queryStr("COMM:I2C:READ? #H48,1"), "55");
    await bb3.expectError("COMM:I2C:READ? #H49,1", -241);
    // the I/O expander and the EEPROM of the module
    await bb3.expectError('COMM:I2C:WRIT #H43,"0300"', -221);
    await bb3.expectError("COMM:I2C:READ? #H50,1", -221);
    await bb3.expectError("COMM:I2C:READ? 120,1", -222);
});

test("bio2210 calibration", { slots }, async bb3 => {
    // AOUT1: the output is 2 % higher than set
    await bb3.write("INST:SEL (@211)");
    await bb3.write('CAL ON,"eezbb3"');
    // the default points are replaced
    await bb3.write("CAL:POIN:LEV 0.1");
    await bb3.write("CAL:POIN:DEL");
    await bb3.write("CAL:POIN:LEV 9.9");
    await bb3.write("CAL:POIN:DEL");
    await bb3.write("CAL:POIN:LEV 1");
    await bb3.write("CAL:POIN:DATA 1.02");
    await bb3.write("CAL:POIN:LEV 9");
    await bb3.write("CAL:POIN:DATA 9.18");
    await bb3.write('CAL:REM "test"');
    await bb3.write("CAL:SAVE");
    await bb3.write('CAL OFF,"eezbb3"');
    assert.equal(await bb3.queryInt("CAL:STAT?"), 1);
    await bb3.write("VOLT 5.1");
    // the voltage written is 5.1 / 1.02
    await waitNear(bb3, "MEAS:VOLT? (@205)", 5, 0.006);
    await bb3.write("CAL:STAT OFF");
    await waitNear(bb3, "MEAS:VOLT? (@205)", 5.1, 0.006);
    await bb3.write('CAL:CLE "eezbb3"');
    assert.equal(await bb3.queryInt("CAL:STAT?"), 0);
});
