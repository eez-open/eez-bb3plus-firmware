#!/usr/bin/env python3
"""Test a BB3+ UART with a remote UART echo peer."""

import argparse
import sys
import time

import serial


def read_exact(port: serial.Serial, length: int, timeout: float) -> bytes:
    """Read up to length bytes, using one overall timeout."""
    received = bytearray()
    deadline = time.monotonic() + timeout

    while len(received) < length:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            break
        port.timeout = remaining
        received.extend(port.read(length - len(received)))

    return bytes(received)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Test a BB3+ UART with a remote echo peer")
    parser.add_argument(
        "device",
        help="serial device, for example /dev/ttyPIO0",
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
        default="BB3 UART remote test\r\n",
        help="ASCII payload to transmit (default: %(default)r)",
    )
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument(
        "--receive-only",
        action="store_true",
        help="wait for and display bytes sent by the remote computer",
    )
    mode.add_argument(
        "--transmit-only",
        action="store_true",
        help="send the payload without waiting for an echo",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    payload = args.payload.encode("ascii")

    try:
        with serial.Serial(
            port=args.device,
            baudrate=args.baud,
            bytesize=serial.EIGHTBITS,
            parity=serial.PARITY_NONE,
            stopbits=serial.STOPBITS_ONE,
            timeout=args.timeout,
            write_timeout=args.timeout,
        ) as port:
            port.reset_input_buffer()
            port.reset_output_buffer()
            if args.receive_only:
                received = read_exact(port, len(payload), args.timeout)
            else:
                port.write(payload)
                port.flush()
                if args.transmit_only:
                    print(f"PASS: {args.device} transmitted {len(payload)} bytes")
                    return 0
                received = read_exact(port, len(payload), args.timeout)
    except (OSError, serial.SerialException) as error:
        print(f"ERROR: cannot test {args.device}: {error}", file=sys.stderr)
        return 2

    if args.receive_only:
        if not received:
            print(f"FAIL: no bytes received from {args.device}")
            return 1
        print(f"PASS: {args.device} received {len(received)} bytes: {received!r}")
        return 0

    if received != payload:
        print("FAIL: UART remote echo mismatch")
        print(f"  transmitted: {payload!r}")
        print(f"  received:    {received!r}")
        return 1

    print(f"PASS: {args.device} returned {len(payload)} bytes correctly")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())