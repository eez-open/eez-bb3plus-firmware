#!/usr/bin/env python3
"""Test a BB3+ RS485 port with a remote RS485 echo peer, bit-banged in userspace.

The RS485 pins (GPIO34 TX, GPIO35 RX) are not reachable by any kernel UART
driver: the RP1 PIO block only covers GPIO0-27 (RP1_PIO_GPIO_COUNT = 28), and
hardware UART1 cannot be routed to these pins. This test therefore bit-bangs
8N1 directly through the GPIO lines, using GPIO16 as RS485_TX_EN (DE).
"""

import argparse
import sys
import time

import gpiod
from gpiod.line import Direction, Value

TX_PIN = 34
RX_PIN = 35
DE_PIN = 16


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Test a BB3+ RS485 port with a remote echo peer (userspace bit-bang)"
    )
    parser.add_argument("--baud", type=int, default=115200, help="baud rate (default: 115200)")
    parser.add_argument(
        "--timeout",
        type=float,
        default=2.0,
        help="overall receive timeout in seconds (default: 2.0)",
    )
    parser.add_argument(
        "--payload",
        default="BB3 RS485 remote test\r\n",
        help="ASCII payload to transmit (default: %(default)r)",
    )
    parser.add_argument(
        "--chip",
        default="/dev/gpiochip0",
        help="GPIO chip holding the RS485 lines (default: %(default)s)",
    )
    parser.add_argument(
        "--de-active-low",
        action="store_true",
        help="drive the transceiver with an active-low TX enable (default: active-high)",
    )
    return parser.parse_args()


class BitBangRs485:
    def __init__(self, chip: str, baud: int, de_active_low: bool):
        self.bit_time = 1.0 / baud
        self.de_active = Value.INACTIVE if de_active_low else Value.ACTIVE
        self.de_inactive = Value.ACTIVE if de_active_low else Value.INACTIVE
        self.req = gpiod.request_lines(
            chip,
            consumer="test_rs485",
            config={
                TX_PIN: gpiod.LineSettings(direction=Direction.OUTPUT, output_value=Value.ACTIVE),  # idle high
                RX_PIN: gpiod.LineSettings(direction=Direction.INPUT),
                DE_PIN: gpiod.LineSettings(direction=Direction.OUTPUT, output_value=self.de_inactive),
            },
        )
        # measure set_value overhead once so we can subtract it from bit delays
        t0 = time.perf_counter()
        for _ in range(1000):
            self.req.set_value(TX_PIN, Value.INACTIVE)
            self.req.set_value(TX_PIN, Value.ACTIVE)
        self.write_overhead = (time.perf_counter() - t0) / 2000

    def close(self):
        self.req.release()

    def _set_tx(self, high: bool):
        self.req.set_value(TX_PIN, Value.ACTIVE if high else Value.INACTIVE)

    def _sleep_bit(self, duration: float):
        # busy-wait for better timing than time.sleep() at these intervals
        deadline = time.perf_counter() + duration
        while time.perf_counter() < deadline:
            pass

    def send(self, payload: bytes):
        # Build the full waveform as (value, duration) pairs, then replay it
        # against a single absolute timeline to avoid per-bit drift.
        events = []
        for byte in payload:
            events.append((Value.INACTIVE, self.bit_time))  # start
            for i in range(8):
                events.append((Value.ACTIVE if (byte >> i) & 1 else Value.INACTIVE, self.bit_time))
            events.append((Value.ACTIVE, self.bit_time))  # stop

        self.req.set_value(DE_PIN, self.de_active)
        try:
            t0 = time.perf_counter()
            for value, duration in events:
                self.req.set_value(TX_PIN, value)
                target = t0 + duration
                while time.perf_counter() < target:
                    pass
                t0 = target
            # hold DE through the stop bit, then release
            target = t0 + self.bit_time * 0.5
            while time.perf_counter() < target:
                pass
        finally:
            self.req.set_value(DE_PIN, self.de_inactive)

    def recv(self, length: int, timeout: float) -> bytes:
        received = bytearray()
        deadline = time.monotonic() + timeout

        while len(received) < length and time.monotonic() < deadline:
            # wait for start bit (falling edge)
            while self.req.get_value(RX_PIN) == Value.ACTIVE:
                if time.monotonic() >= deadline:
                    return bytes(received)

            edge_time = time.perf_counter()  # anchor immediately after detecting the edge

            # sample mid-start-bit to confirm, then mid-bit for each data bit,
            # all measured from the single anchor to avoid accumulated drift
            sample_time = edge_time + self.bit_time * 1.5  # mid start bit + half -> mid bit0... see below
            byte = 0
            for i in range(8):
                target = edge_time + self.bit_time * (1.5 + i)
                while time.perf_counter() < target:
                    pass
                if self.req.get_value(RX_PIN) == Value.ACTIVE:
                    byte |= 1 << i
            received.append(byte)

            # wait out the stop bit before looking for the next start bit
            stop_target = edge_time + self.bit_time * 9.5
            while time.perf_counter() < stop_target:
                pass
        return bytes(received)


def main() -> int:
    args = parse_args()
    payload = args.payload.encode("ascii")

    try:
        link = BitBangRs485(args.chip, args.baud, args.de_active_low)
    except OSError as error:
        print(f"ERROR: cannot control GPIOs on {args.chip}: {error}", file=sys.stderr)
        return 2

    try:
        link.send(payload)
        received = link.recv(len(payload), args.timeout)
    finally:
        link.close()

    if received != payload:
        print("FAIL: RS485 loopback mismatch")
        print(f"  transmitted: {payload!r}")
        print(f"  received:    {received!r}")
        return 1

    print(f"PASS: RS485 returned {len(payload)} bytes correctly")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
