#!/usr/bin/env python3
"""Convert any file into .c/.h files with a uint8_t array."""

from __future__ import annotations

import argparse
import os
import re
from pathlib import Path


def sanitize_identifier(name: str) -> str:
	"""Convert a string into a valid C identifier."""
	ident = re.sub(r"[^0-9a-zA-Z_]", "_", name)
	if not ident:
		ident = "data"
	if ident[0].isdigit():
		ident = f"_{ident}"
	return ident


def header_guard_from_path(path: Path) -> str:
	stem = sanitize_identifier(path.stem).upper()
	return f"{stem}_H"


def format_bytes_as_c_array(data: bytes, bytes_per_line: int = 12) -> str:
	if not data:
		return ""

	chunks = []
	for i in range(0, len(data), bytes_per_line):
		line = data[i : i + bytes_per_line]
		chunks.append("    " + ", ".join(f"0x{b:02X}" for b in line))
	return ",\n".join(chunks)


def generate_h_content(var_name: str, guard: str) -> str:
	return (
		f"#ifndef {guard}\n"
		f"#define {guard}\n\n"
		"#include <stdint.h>\n\n"
		"#ifdef __cplusplus\n"
		"extern \"C\" {\n"
		"#endif\n\n"
		f"extern uint8_t {var_name}[];\n"
		f"extern const unsigned int {var_name}_len;\n\n"
		"#ifdef __cplusplus\n"
		"}\n"
		"#endif\n\n"
		f"#endif /* {guard} */\n"
	)


def generate_c_content(header_name: str, var_name: str, data: bytes) -> str:
	array_body = format_bytes_as_c_array(data)
	if array_body:
		array_block = f"{array_body}\n"
	else:
		array_block = ""

	return (
		f"#include \"{header_name}\"\n\n"
		f"uint8_t {var_name}[] = {{\n"
		f"{array_block}"
		"};\n\n"
		f"const unsigned int {var_name}_len = sizeof({var_name});\n"
	)


def resolve_output_paths(
	input_path: Path,
	output_dir: Path | None,
	output_base: str | None,
) -> tuple[Path, Path]:
	if output_base:
		base_name = output_base
	else:
		base_name = input_path.stem

	if output_dir is None:
		out_dir = Path.cwd()
	else:
		out_dir = output_dir

	out_dir.mkdir(parents=True, exist_ok=True)
	return out_dir / f"{base_name}.c", out_dir / f"{base_name}.h"


def parse_args() -> argparse.Namespace:
	parser = argparse.ArgumentParser(
		description="Convert an input file into C/H files with uint8_t array data"
	)
	parser.add_argument("input", help="Input file path")
	parser.add_argument(
		"-n",
		"--name",
		help="Variable name for generated uint8_t array (default: input file stem)",
	)
	parser.add_argument(
		"-d",
		"--output-dir",
		help="Output directory for generated files (default: current working directory)",
	)
	parser.add_argument(
		"-b",
		"--base-name",
		help="Base filename for generated files (default: input file stem)",
	)
	return parser.parse_args()


def main() -> int:
	args = parse_args()
	input_path = Path(args.input)

	if not input_path.is_file():
		print(f"Error: input file not found: {input_path}")
		return 1

	output_dir = Path(args.output_dir) if args.output_dir else None
	c_path, h_path = resolve_output_paths(input_path, output_dir, args.base_name)

	var_source_name = args.name if args.name else input_path.stem
	var_name = sanitize_identifier(var_source_name)
	guard = header_guard_from_path(h_path)

	data = input_path.read_bytes()

	h_content = generate_h_content(var_name, guard)
	c_content = generate_c_content(h_path.name, var_name, data)

	h_path.write_text(h_content, encoding="utf-8", newline="\n")
	c_path.write_text(c_content, encoding="utf-8", newline="\n")

	print(f"Generated: {h_path}")
	print(f"Generated: {c_path}")
	print(f"Variable: {var_name} ({len(data)} bytes)")
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
