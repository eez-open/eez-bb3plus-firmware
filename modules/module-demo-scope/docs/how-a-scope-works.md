# How a scope works

This document explains how a digital oscilloscope works, from the probe tip to the
picture on the screen. It uses the Demo Scope as the example, and the numbers are
those of its default build: 2 channels, 50 MSa/s, a 12-bit ADC and 16 MB of sample
memory. You don't need to know anything about scopes to read it.

The [README](../README.md) tells how to build the Demo Scope and what to try.

## Contents

1. [What a scope shows](#1-what-a-scope-shows)
2. [The way of a signal](#2-the-way-of-a-signal)
3. [The probe](#3-the-probe)
4. [The front end](#4-the-front-end)
5. [The ADC](#5-the-adc)
6. [The sample memory and the sample rate](#6-the-sample-memory-and-the-sample-rate)
7. [Aliasing](#7-aliasing)
8. [The acquisition modes](#8-the-acquisition-modes)
9. [The trigger](#9-the-trigger)
10. [Run, Stop, Single and the sweep](#10-run-stop-single-and-the-sweep)
11. [Roll mode](#11-roll-mode)
12. [From the record to the screen](#12-from-the-record-to-the-screen)
13. [The measurements](#13-the-measurements)
14. [Autoscale](#14-autoscale)
15. [Who does what in the hardware](#15-who-does-what-in-the-hardware)
16. [Words](#16-words)

## 1. What a scope shows

A scope draws a voltage over time. Time runs from left to right and the voltage goes
up. The line it draws is a **trace**, one for each channel.

The screen has a grid. Each square of the grid is a **division**. The Demo Scope has
10 divisions across and 8 divisions up. Two settings give the grid its meaning:

- **Volts per division** (V/div) is the voltage of one division up. Each channel has
  its own. At 1 V/div the 8 divisions show 8 V.
- **Time per division** (s/div), the **timebase**, is the time of one division across.
  It is the same for all channels. At 500 µs/div the 10 divisions show 5 ms.

A smaller number makes the picture larger. 100 mV/div shows a small signal ten times
larger than 1 V/div, and 50 µs/div shows ten times less time than 500 µs/div.

Two more settings move the picture:

- **The offset** of a channel moves its trace up and down. The mark on the left
  edge, with the number of the channel, shows where 0 V of that channel is.
- **The horizontal position** moves the picture in time. Section 9 explains it,
  because it is about the trigger.

The scope sets volts and time per division in steps of 1, 2 and 5: 1 ms, 2 ms, 5 ms,
10 ms, and so on. The encoder moves one step at a time.

![The screen of a scope: a grid of 10 by 8 divisions with a sine on channel 1 and a square on channel 2, the 0 V marks of the channels on the left, the trigger level on the right and the trigger point at the top](images/scope-screen.svg)

## 2. The way of a signal

A signal goes through these parts before it is on the screen:

![The way of a signal: probe, coupling, attenuator and amplifier, filter and ADC, then FPGA, sample memory, MCU and screen](images/signal-path.svg)

- **The probe** connects the circuit to the scope.
- **The front end** (sections 3 and 4) is analog. It fits the signal to the range of
  the ADC.
- **The ADC** (section 5) turns the voltage into numbers, 50 million times a second.
- **The FPGA** (section 15) is a chip that keeps up with the ADC. It decides which
  samples to keep, writes them to the memory and watches for the trigger.
- **The MCU**, the processor of the scope, reads the record from the memory. It makes
  the traces, the measurements and everything else.

## 3. The probe

A probe is more than a wire. Most scopes come with **10x probes**. Such a probe
divides the voltage by 10 before it goes into the cable. That has two good effects:

- The probe takes less from the circuit. A 10x probe is 10 MΩ for the circuit,
  where a 1x probe is 1 MΩ, with less capacitance too.
- It has more bandwidth than a 1x probe. A 1x probe often has only a few MHz.

The scope has to know the ratio, so that it can multiply it back. This is the
**probe** setting of a channel: 1x, 10x or 100x. If the setting doesn't match the
probe, every voltage is wrong by the difference. The simulated inputs of the Demo
Scope have 10x probes, and the channels are set to 10x. Set a channel to 1x and the
3 Vpp sine shows as 0.3 Vpp.

A 10x probe has a small capacitor to adjust, the **compensation**. Every scope has a
**probe compensation output**, a square wave of 1 kHz. You touch it with the probe
and turn the capacitor until the corners of the square are sharp. Input 4 of the
Demo Scope has that signal.

## 4. The front end

### Coupling

The coupling of a channel decides what of the signal goes in:

- **DC** lets everything through.
- **AC** puts a capacitor in the way, so the constant part (the average) of the
  signal is gone. That shows a small ripple on a large DC voltage. The capacitor is
  a high pass filter, about 10 Hz in the Demo Scope, so AC coupling also changes
  very slow signals.
- **GND** disconnects the input and shows 0 V. It shows where 0 V is.

![A ripple of 1 Vpp on 3 V DC in the three couplings: DC shows all of it, AC only the ripple, GND a flat line at 0 V](images/coupling.svg)

### Attenuator and amplifier

The ADC has one input range. The front end makes every signal fit it. An attenuator
divides big signals down, and an amplifier makes small signals larger. The volts per
division choose how much. The offset is added here too, before the ADC. That is why
a large offset lets you look closely at the top of a large signal: the ADC sees
only the part around the screen.

The ADC range is a bit larger than the screen. In the Demo Scope it is 10 divisions,
from 5 divisions below the middle to 5 divisions above it. A signal beyond that
**clips**: the ADC gives its largest number, and the trace is flat at the top. The
measurements of a clipped signal are wrong. That is a reason to keep the signal on
the screen.

![A sine larger than the ADC range of 10 divisions: its tops are flat, and the parts beyond the range are lost](images/clipping.svg)

### Bandwidth

No amplifier is fast without limit. The **bandwidth** is the frequency at which a
sine comes out at 70.7 % of its size (-3 dB). A higher frequency comes out
smaller still. The Demo Scope has a bandwidth of a fifth of its sample rate, 10 MHz.
A sine of 10 MHz and 3 Vpp shows as about 2.1 Vpp.

The bandwidth also limits how fast an edge can look. The **rise time** of a scope is
about 0.35 / bandwidth, 35 ns for 10 MHz. A faster edge still looks like 35 ns.
For a fair measurement, the bandwidth of a scope should be three to five times the
highest frequency in the signal.

The **bandwidth limit** of a channel adds a filter with a lower bandwidth, 2 MHz in
the Demo Scope. It removes the noise above that, so a slow signal looks cleaner.

![Left: the size of a sine against its frequency, 70.7 % at the bandwidth of 10 MHz and lower with the 2 MHz limit. Right: a fast edge that takes 35 ns from 10 % to 90 %](images/bandwidth.svg)

### Noise

Every front end adds a little noise. It shows as a trace that is a bit thick. The
noise is a few tenths of a millivolt plus a small part of the volts per division,
so the trace looks about as thick at every V/div.

## 5. The ADC

The **ADC** (analog to digital converter) measures the voltage at regular times and
gives a number for each measurement. One measurement is a **sample**.

### Sample rate

The **sample rate** is the number of samples in a second: 50 MSa/s (mega samples per
second) is 50 million samples, one every 20 ns. That is the fastest the ADC can work.
Section 6 shows why the scope often keeps fewer samples than that.

### Resolution

The **resolution** is the number of bits of a sample. A 12-bit ADC gives 4096
different numbers, its **codes**, over its range of 10 divisions. That is about 410
codes for each division. At 1 V/div one code is 2.4 mV, and a smaller change doesn't
show.

| ADC | Codes | Codes per division | One code at 1 V/div |
|---|---|---|---|
| 8 bits | 256 | 25.6 | 39 mV |
| 10 bits | 1024 | 102 | 9.8 mV |
| 12 bits | 4096 | 410 | 2.4 mV |
| 16 bits | 65536 | 6554 | 0.15 mV |

Most low-end scopes have 8 bits. With 8 bits a trace shows steps when you look
closely, and a small signal on a large one is lost in the steps. More bits need a
more expensive ADC, so 12 and 16 bits are rarer.

![The same sine with 8 bits, in visible steps, and with 12 bits, smooth](images/resolution.svg)

The resolution is a part of the screen, not a voltage. A smaller V/div makes each
code a smaller voltage. That is why you set the V/div so that the signal fills the
screen.

## 6. The sample memory and the sample rate

The scope writes the samples to its **sample memory**. One capture of all the
samples on the screen is a **record**, and its number of samples is the **record
length** (memory depth).

The record has to hold the time of the screen:

```
record length = sample rate × time of the screen
time of the screen = 10 divisions × time per division
```

At 500 µs/div the screen is 5 ms, and 5 ms at 50 MSa/s is 250 000 samples. The Demo
Scope records 8 samples more on each side, for the interpolation of section 12.
That gives a record of 250 016 samples.

The memory has a size, so a slow timebase doesn't fit at the full rate. Then the
scope lowers the sample rate. It keeps one sample of every 2, 3 or more samples of
the ADC, as few as it can, so that the record fits. This is **decimation**.

![The samples of the ADC every 20 ns, and decimation by 3: one sample of every 3 is kept, every 60 ns](images/decimation.svg)

The default Demo Scope has 16 MB. A 12-bit sample takes 2 bytes, so that is 8 M
samples, 4 M for each of the two channels:

| Time per division | Screen | Sample rate | Record |
|---|---|---|---|
| 500 µs | 5 ms | 50 MSa/s | 250 k |
| 5 ms | 50 ms | 50 MSa/s | 2.5 M |
| 10 ms | 100 ms | 25 MSa/s | 2.5 M |
| 50 ms | 500 ms | 8.33 MSa/s | 4.17 M |

The memory is shared by the channels that are on. A channel that is off gives its
part to the others, so one channel alone gets twice the memory. That is why it
helps to turn off a channel you don't need.

![The sample rate against the time per division: 50 MSa/s while the record fits, then lower, and one channel alone keeps the full rate twice as long](images/sample-rate.svg)

The **memory depth** setting chooses the record length:

- **Auto** records the screen, at the highest sample rate that fits.
- **A fixed length**, such as 1 kpts or 1 Mpts, records that many samples. A short
  record gives a low sample rate. A long one at a fast timebase is longer than the
  screen, so it holds time before and after the screen as well.
- **Max** uses all the memory.

A deep memory keeps a high sample rate at slow timebases. A short record is faster
to process, so the scope makes more captures each second.

## 7. Aliasing

A sampled signal is right only if there are enough samples in each period. The rule
is the **Nyquist rule**: the sample rate must be more than twice the highest
frequency of the signal. In practice it should be four times or more.

When there are too few samples, the scope shows a signal that isn't there. This is
**aliasing**. Take a sine of 199 kHz sampled at 200 kSa/s. There is one sample in
each period, and each sample is a little later in its period than the one before.
The samples trace out a sine of 1 kHz, and the scope shows a clean, wrong 1 kHz
sine. It even triggers on it.

![A fast sine with one sample in each period: the samples trace out a slow sine that isn't there](images/aliasing.svg)

Aliasing happens when the sample rate drops at a slow timebase. If a trace changes
in a strange way when you change the timebase, aliasing is likely. Two things show
it:

- Set a faster timebase. The true signal shows.
- Use **Peak detect** (section 8). An aliased signal turns into a band.

The Demo Scope's measurements don't give a time (the frequency, the period, the
widths) when a period has fewer than 4 values of the record.

## 8. The acquisition modes

When the sample rate is lower than the ADC rate, each sample of the record stands
for an interval of several ADC samples. The **acquisition mode** decides what the
sample is.

**Normal.** The sample is the first ADC sample of the interval, and the others are
dropped. It is simple, but it misses what happens between the kept samples. A pulse
of 10 µs is lost between samples 100 µs apart. It shows only in the captures where a
sample hits it.

**Peak detect.** The sample is the minimum and the maximum of the interval, two
numbers. Nothing is lost: a narrow pulse, a glitch, always shows. The trace is a
band from the min to the max, as wide as the signal moves in each interval. The
record holds half as many samples, because each one takes two numbers.

**High resolution.** The sample is the average of the interval. Averaging removes
noise. N samples averaged have √N times less noise, and the result has more
resolution than one code. Four samples averaged add one bit. It works only when the
sample rate is lower than the ADC rate, because there is nothing to average at the
full rate. It also acts like a low pass filter, so it removes fast parts of the
signal.

![64 ADC samples with a glitch, in 8 intervals: Normal keeps the first sample of each and loses the glitch, Peak detect keeps the min and the max and shows it, High resolution keeps the average](images/acquisition-modes.svg)

**Average.** The scope averages each point of the trace over many captures, from 2
to 1024. Noise that is different in each capture goes away, and the signal stays.
It needs a signal that repeats and a stable trigger. Each capture has to be the
same signal at the same place. The average of 16 captures has 4 times less noise.

## 9. The trigger

A signal that repeats looks still on the screen only if each capture starts at the
same place in the signal. The **trigger** gives that place. It watches one channel,
the **source**, and fires when the signal crosses a voltage, the **level**, in one
direction, the **slope**. This is an **edge trigger**, the trigger every scope has.

The settings of the edge trigger are:

- **Source**: a channel, or `EXT`. In the Demo Scope `EXT` is the trigger of BB3+, so
  a capture can start together with something else that BB3+ does.
- **Level**: the voltage. The `T` mark on the right edge shows it.
- **Slope**: rising, falling or either.

The trigger point is at the middle of the screen. The `T` mark at the top shows it.
The **horizontal position** moves the screen from the trigger point:

- At a position of 0, the trigger point is in the middle. Half of the screen is
  before the trigger, half after.
- A positive position shows a later time, so the trigger point moves left. You can
  look at what happens long after the trigger.
- A negative position shows an earlier time. You can look at what came before the
  trigger, for example what led to a fault.

The time before the trigger, the **pre-trigger**, works because the scope records
all the time. It keeps the samples in its memory in a ring until the trigger fires.
After the trigger it records the rest of the record and stops.

![A sine crosses the trigger level, rising, in the middle of the screen: the left half was recorded before the trigger, the right half after it](images/trigger.svg)

### Hysteresis and noise reject

Noise makes a signal cross the level many times near one edge. To trigger only once
for each edge, the signal has to go back past the level by some amount before the
trigger can fire again. This is the **hysteresis**. It is 0.1 division in the Demo
Scope. **Noise reject** makes it 0.5 division, for noisy signals.

![A noisy rising edge crosses the level 5 times. With the hysteresis band below the level, the trigger fires only once](images/hysteresis.svg)

### Trigger coupling

The trigger can see a filtered copy of the source:

- **DC**: the source as it is.
- **AC**: without its average.
- **LF reject**: without the slow parts, below about 75 kHz. Use it when a slow
  wander or a hum makes the trigger unstable.
- **HF reject**: without the fast parts, above about 75 kHz. Use it when fast noise
  makes the trigger fire at wrong places.

The filter is only for the trigger. The trace stays as it is.

### Holdoff

After the trigger fires, the **holdoff** is a time in which it doesn't fire again. A
signal that repeats a pattern, such as a burst of pulses, has many edges that look
alike. A holdoff a bit longer than the burst makes the trigger fire only on its
first pulse, so the picture stands still.

![Bursts of 3 pulses: with a holdoff the trigger fires on the first pulse of each burst, without it on every pulse](images/holdoff.svg)

### The trigger point between samples

The trigger fires between two samples. If the scope put the trigger point on one of
them, each capture would be up to a sample off. A fast signal would shake left and
right on the screen. That is **jitter**. The scope computes where between the two
samples the signal crossed the level, and puts the trigger point there, to a
fraction of a sample.

![The signal crosses the level between two samples. The trigger point is computed between them, where the first sample above the level would be up to a sample late](images/trigger-interpolation.svg)

## 10. Run, Stop, Single and the sweep

The scope captures again and again while it runs. **Run/Stop** starts and stops it.
A stopped scope keeps its last record. You can still change the timebase, the
position and the V/div, and the scope shows the same record again with the new
settings. **Single** makes one capture and then stops. It is for a signal that
happens once, such as the start of a power supply.

The **sweep** decides what happens when the trigger doesn't fire:

- **Auto**: after a while without a trigger, the scope captures anyway. You always
  see the signal, even with a wrong level, but it doesn't stand still. The Demo
  Scope waits 100 ms plus the time of the screen.
- **Normal**: the scope waits for the trigger as long as it takes, and keeps the
  last capture on the screen meanwhile. Use it for signals that come only now and
  then.

The status on the Run/Stop button tells what the acquisition does:

| Status | Meaning |
|---|---|
| `ARM` | The scope fills the pre-trigger part of the record. The trigger can't fire yet. |
| `READY` | The trigger can fire, and the scope waits for it. |
| `TRIG'D` | The trigger fired. |
| `AUTO` | The scope captured without a trigger (Auto sweep). |
| `ROLL` | Roll mode (section 11). |
| `STOP` | Stopped. |

The status goes through the states of a capture:

```mermaid
stateDiagram-v2
    state "TRIG'D" as TRIGD
    ARM --> READY : the pre-trigger part is recorded
    READY --> TRIGD : the trigger fires
    READY --> AUTO : Auto sweep, Run, no trigger in time
    TRIGD --> ARM : Run, after the traces
    AUTO --> ARM : after the traces
    TRIGD --> STOP : Single, after the traces
    STOP --> ARM : Run or Single
```

A single capture waits for its trigger also with the Auto sweep. `TRIG'D` and
`AUTO` stay on the button for 300 ms after a capture, so they can be read.

### Waveforms per second

After a capture, the scope reads the record and makes the traces. Meanwhile it
doesn't capture. It is blind to the signal during this **dead time**. The number of
captures each second, the **waveforms per second** (wfm/s), shows how much of the
signal the scope sees. A glitch that happens once a second can take a long time to
show up at 20 wfm/s. A low-end scope makes tens to thousands of captures each second.
A long record takes longer to read, so the waveforms per second drop as the memory
depth grows.

![Captures with dead time between them: a glitch that comes in the dead time isn't seen](images/dead-time.svg)

## 11. Roll mode

At a slow timebase a capture takes long. At 1 s/div the screen is 10 seconds. A
scope that waited for the whole record, and then for a trigger, would show nothing
for a long time. So at 100 ms/div and slower, the Demo Scope **rolls**. It shows the
samples as they come, like a chart recorder. The newest samples come in on the
right edge, and the trace moves left. There is no trigger in roll mode, and Stop
freezes the picture.

In roll mode the scope keeps the minimum and the maximum of each point, as in peak
detect, so a short spike between the points isn't lost.

## 12. From the record to the screen

The record has more samples than the screen has columns, or sometimes fewer. The
Demo Scope sends 601 points to BB3+ for each trace, 60 for each division. The way
from the record to the points depends on how many samples there are.

**Many samples for each point.** A point stands for many samples, and the scope
takes their minimum and maximum. The point is drawn as a vertical line from the
min to the max. This way no sample is lost on the screen, even when 4000 samples
make one column. A fast signal shows as a filled band, as it would on an analog
scope.

**Few samples.** At a fast timebase there are fewer samples than points. At
50 ns/div the screen is 500 ns, and that is 25 samples at 50 MSa/s for 601 points.
The scope has to compute the points between the samples. Straight lines between the
samples make a sine look like a polygon. The scope uses **sin(x)/x interpolation**
instead. It rebuilds the smooth signal that went through the samples, which is
correct for any signal within the bandwidth. A sine of 10 MHz has only 5 samples in
each period, and it still looks like a sine.

![Left: 40 samples for each point, each point a line from their min to their max. Right: 5 samples in a period, straight lines between them against the smooth sin(x)/x curve](images/record-to-points.svg)

The volts become **divisions** for the screen. The scope knows the V/div and the
offset, so it knows where each voltage goes. BB3+ only draws.

## 13. The measurements

The scope measures the trace it shows, from the samples on the screen. The Demo
Scope has 15 measurements. Four of them show at the bottom of the full screen, and
the settings page chooses which.

### Voltages

| Measurement | What it is |
|---|---|
| Vmax, Vmin | The highest and the lowest sample |
| Vpp | Vmax - Vmin, peak to peak |
| Vavg | The average of all the samples |
| Vrms | The root mean square: the DC voltage that would give the same power in a resistor |
| Vtop, Vbase | The two levels of a pulse: the most common voltages of the upper and of the lower half |
| Vamp | Vtop - Vbase |

Vtop and Vbase differ from Vmax and Vmin when a pulse has overshoot. A square wave
with a spike on each edge has a higher Vmax than Vtop. Vtop is the flat part,
where the signal stays. The scope finds it by counting how often each voltage
occurs, in a **histogram**. Vtop is the voltage that occurs most often in the upper
half.

### Times

| Measurement | What it is |
|---|---|
| Frequency, Period | How many periods in a second, and the time of one |
| +Width, -Width | The time the signal is above (below) the middle level in each period |
| +Duty | +Width as a part of the period, in % |
| Rise, Fall | The time an edge takes from 10 % to 90 % of Vamp, and back |

The times come from the crossings of the middle level, halfway between Vbase and
Vtop. Noise could make extra crossings near an edge, so a crossing counts only
when the signal goes past the level by a tenth of Vamp. This is the same hysteresis
as in the trigger.

![A pulse with overshoot and the measurements on it: Vmax, Vtop, the middle level, Vbase, Vmin, Vamp, Vpp, +Width, -Width, the period and the rise time](images/measurements.svg)

A measurement needs enough on the screen. The frequency needs at least two edges
of the same kind, so at least one full period. The rise time needs enough samples
on the edge. With too few samples the rise time shows the rise time of the scope,
not of the signal. When the scope can't make a measurement, it shows `----`. Over
SCPI it returns `9.9E37`.

The page shows 4 significant digits, as most scopes do. SCPI returns all of them.

## 14. Autoscale

**Autoscale** sets the scope up for the signals at the inputs. The Demo Scope does
what most scopes do, in a few captures:

1. It turns every channel on and takes captures in peak detect at 5 ms/div, so that
   a fast signal shows its whole band.
2. For each channel it sets the smallest V/div at which the signal fits in 7 of the
   8 divisions, and the offset that puts it in the middle. It does that again until
   they stay the same. A channel with less than 10 mV at the input has no signal and
   goes off.
3. It sets the trigger on the first channel with a signal, at the middle of the
   signal, on the rising edge.
4. It looks for the frequency, with captures from the fastest timebase up to
   20 ms/div. The first one with two periods on the screen gives it. Then it sets
   the timebase that shows about three periods.

Autoscale is a quick start, not a final setup. A signal with a rare event, a
burst, or two very different frequencies needs a setup by hand.

## 15. Who does what in the hardware

A scope has two kinds of chips, because the work has two speeds.

**The FPGA** does the work at the speed of the ADC. It takes every sample, all
50 million in a second for each channel, without a pause:

- the decimation and the acquisition modes (which samples to keep, the min and max,
  the average)
- the writes to the sample memory, in a ring
- the trigger: it compares each sample of the source with the level, with the
  hysteresis, the holdoff and the trigger coupling
- roll mode: the min and max of each point, as they come

**The MCU** does everything else, at its own speed:

- the settings: it computes the sample rate and the record length, and sets up the
  front end and the FPGA
- it arms the acquisition and reads the record from the memory when it is done
- it finds the trigger point between the samples, and makes the 601 points of each
  trace
- the average of captures, the measurements, autoscale, the SCPI commands and the
  pages

In the Demo Scope, `src/hw.h` is the line between them. The code above it is the
MCU and runs as it would on a board. `src/simulator/hw_sim.c` is the front end, the
ADC and the FPGA: it computes each sample from the signal of the input, the front
end and the noise, and it runs the trigger on those samples.

![The front end and the ADC, the FPGA at the speed of the ADC and the MCU at its own speed. In the Demo Scope src/hw.h separates the simulated hardware from the code of the MCU](images/hardware-split.svg)

## 16. Words

| Word | Meaning |
|---|---|
| ADC | Analog to digital converter: it measures the voltage and gives a number |
| Aliasing | A wrong, slower signal on the screen, from too few samples (section 7) |
| Bandwidth | The frequency at which a sine shows at 70.7 % of its size (section 4) |
| Code | One of the numbers an ADC gives |
| Coupling | What of the signal goes in: DC, AC or GND (section 4) |
| Decimation | Keeping fewer samples than the ADC makes (section 6) |
| Division | One square of the grid |
| Dead time | The time after a capture in which the scope doesn't capture (section 10) |
| FPGA | A chip that keeps up with the ADC (section 15) |
| Holdoff | A time after a trigger in which it doesn't fire again (section 9) |
| Jitter | A trace that shakes left and right from capture to capture |
| Memory depth | The record length |
| Pre-trigger | The part of the record before the trigger point |
| Probe ratio | How much the probe divides the voltage: 1x, 10x, 100x (section 3) |
| Record | The samples of one capture |
| Rise time | The time of an edge from 10 % to 90 % |
| Sample | One measurement of the ADC |
| Sample rate | Samples in a second (Sa/s) |
| Timebase | Time per division |
| Trace | The line of a channel on the screen |
| Trigger | What decides where each capture starts (section 9) |
| wfm/s | Captures (waveforms) in a second |
