#!/usr/bin/env python3
"""
Parse ARM linker map file and show largest RAM allocations with symbol names.
Usage: python analyze_map.py [map_file]
"""

import re
import sys
from pathlib import Path

def parse_map_file(map_path):
    """Extract symbols and their sizes from linker map file."""

    if not Path(map_path).exists():
        print(f"Error: Map file not found: {map_path}")
        return None

    symbols = []

    with open(map_path, 'r', errors='ignore') as f:
        content = f.read()

    # Find the .bss section size info
    bss_match = re.search(r'\.bss\s+0x(24[0-9a-f]+)\s+0x([0-9a-f]+)', content)
    if bss_match:
        bss_addr = bss_match.group(1)
        bss_size_hex = bss_match.group(2)
        try:
            bss_size = int(bss_size_hex, 16)
            bss_used_percent = (bss_size * 100) // 0x71C00

            print(f"{'='*110}")
            print(f"RAM Section Analysis (.bss)")
            print(f"{'='*110}")
            print(f"Address:      0x{bss_addr}")
            print(f"Size:         0x{bss_size_hex} ({bss_size:,} bytes = {bss_size/1024:.1f} KB)")
            print(f"RAM Total:    465,920 bytes (455 KB)")
            print(f"Usage:        {bss_used_percent}%")

            if bss_size > 0x71C00:
                overflow = bss_size - 0x71C00
                print(f"⚠️  OVERFLOW:  {overflow:,} bytes ({overflow/1024:.1f} KB)\n")
            else:
                available = 0x71C00 - bss_size
                print(f"✓  Available:  {available:,} bytes ({available/1024:.1f} KB)\n")
        except ValueError:
            pass

    # Find all .bss allocations - handles both:
    # Case 1: .bss.symbol 0x24xxx 0xyyyy source
    # Case 2: .bss.symbol\n 0x24xxx 0xyyyy source
    # Also handles *(.bss) sections

    pattern = r'\.bss\.(\w+)\s+(?:0x(24[0-9a-f]+)\s+0x([0-9a-f]+)|(?:\n\s+0x(24[0-9a-f]+)\s+0x([0-9a-f]+)))'

    for match in re.finditer(pattern, content):
        symbol_name = match.group(1)

        # Handle both cases (address/size on same line or next line)
        if match.group(2):  # Same line case
            addr = match.group(2)
            size_hex = match.group(3)
        else:  # Next line case
            addr = match.group(4)
            size_hex = match.group(5)

        if not addr or not size_hex:
            continue

        try:
            size = int(size_hex, 16)

            # Find source file - look ahead in content
            match_end = match.end()
            source_text = content[match_end:match_end+200]

            source_file = "unknown"
            file_match = re.search(r'([a-zA-Z_]\w+\.(cpp|c|h|o))(?:\.obj)?', source_text)
            if file_match:
                source_file = file_match.group(1)

            if size > 256:
                symbols.append({
                    'size': size,
                    'addr': addr,
                    'symbol': symbol_name,
                    'source': source_file
                })
        except (ValueError, AttributeError):
            pass

    return sorted(symbols, key=lambda x: x['size'], reverse=True)

def main():
    # Find map file
    if len(sys.argv) > 1:
        map_file = sys.argv[1]
    else:
        # Try common locations
        possible_paths = [
            r'Appli\build\eez-bb3plus-cm5-firmware_Appli.map',
            r'.\Appli\build\eez-bb3plus-cm5-firmware_Appli.map',
            r'build\eez-bb3plus-cm5-firmware_Appli.map',
        ]

        map_file = None
        for path in possible_paths:
            if Path(path).exists():
                map_file = path
                break

        if not map_file:
            print("Usage: python analyze_map.py <path_to_map_file>")
            print("\nSearched locations:")
            for path in possible_paths:
                print(f"  - {path}")
            return 1

    print(f"Analyzing: {map_file}\n")

    symbols = parse_map_file(map_file)

    if not symbols:
        print("Could not parse map file - no .bss symbols found")
        return 1

    print(f"{'='*110}")
    print(f"Top 50 Largest .bss Allocations (> 256 bytes)")
    print(f"{'='*110}")
    print(f"{'Size':>12} {'KB':>8} {'Symbol':<40} {'Source File':<40}")
    print(f"{'-'*110}")

    total_size = 0
    count = 0
    for sym in symbols:
        if count >= 50:
            break

        size = sym['size']
        symbol = sym['symbol'][:39]
        source = sym['source'][:39]

        print(f"{size:12,} {size/1024:8.1f} {symbol:<40} {source:<40}")
        total_size += size
        count += 1

    print(f"{'-'*110}")
    print(f"{'Total (top ' + str(count) + ')':>22} {total_size:,} bytes ({total_size/1024:.1f} KB)")
    print(f"{'All symbols':>22} {sum(s['size'] for s in symbols):,} bytes ({sum(s['size'] for s in symbols)/1024:.1f} KB)")
    print(f"{'='*110}\n")

    return 0

if __name__ == '__main__':
    sys.exit(main())
