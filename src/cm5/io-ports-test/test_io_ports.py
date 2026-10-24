#!/usr/bin/env python3
"""Drive a BB3+ DOUT port high or low, or read the level of a DIN port."""

import argparse
import sys

import gpiod
from gpiod.line import Direction, Value

CHIP = "/dev/gpiochip0"
R1_B2_PORTS = {"DOUT1": 3, "DOUT2": 16, "DOUT3": 34, "DIN1": 2, "DIN2": 1, "DIN3": 35}
R1_B3_PORTS = {"DOUT1": 3, "DOUT2": 16, "DOUT3": 34, "DIN1": 2, "DIN2": 0, "DIN3": 35}

PORTS = R1_B3_PORTS

def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Drive a BB3+ DOUT port high or low, or read a DIN port"
    )
    parser.add_argument("port", type=str.upper, choices=PORTS, help="port to drive or read")
    parser.add_argument(
        "level",
        nargs="?",
        type=str.lower,
        choices=["high", "low"],
        help="level to drive (DOUT ports only)",
    )
    args = parser.parse_args()
    if args.port.startswith("DOUT") != (args.level is not None):
        parser.error("DOUT ports need a level (high or low); DIN ports do not take one")
    return args


def main() -> int:
    args = parse_args()
    pin = PORTS[args.port]

    if args.level is None:
        settings = gpiod.LineSettings(direction=Direction.INPUT)
    else:
        value = Value.ACTIVE if args.level == "high" else Value.INACTIVE
        settings = gpiod.LineSettings(direction=Direction.OUTPUT, output_value=value)

    try:
        # RP1 keeps a released output driven (pinctrl_rp1 persist_gpio_outputs),
        # so a DOUT level stays set after this request is closed
        with gpiod.request_lines(CHIP, consumer="test_io_ports", config={pin: settings}) as request:
            level = "high" if request.get_value(pin) == Value.ACTIVE else "low"
    except OSError as error:
        print(f"ERROR: cannot control {args.port} (GPIO{pin}) on {CHIP}: {error}", file=sys.stderr)
        return 2

    print(f"{args.port} (GPIO{pin}) is {level}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
