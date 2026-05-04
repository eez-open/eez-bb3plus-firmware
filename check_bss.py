#!/usr/bin/env python3
"""
Check .bss section size after rebuild.
Run this after building to see how much RAM is used.
"""
import re
import subprocess
import sys

def get_bss_size(map_file):
    try:
        with open(map_file, 'r', errors='ignore') as f:
            for line in f:
                # Look for: .bss            0x240247f0    0x59590 load address 0x...
                if '.bss' in line and '0x24' in line:
                    match = re.search(r'0x([0-9a-f]+)\s+0x([0-9a-f]+)', line)
                    if match:
                        addr = int(match.group(1), 16)
                        size = int(match.group(2), 16)
                        ram_size = 0x71C00  # From linker script
                        used_percent = (size * 100) // ram_size

                        print(f".bss section size: 0x{size:x} ({size:,} bytes, {size//1024} KB)")
                        print(f"RAM total:         0x{ram_size:x} ({ram_size:,} bytes, {ram_size//1024} KB)")
                        print(f"Usage:             {used_percent}%")

                        if size > ram_size:
                            overflow = size - ram_size
                            print(f"\n❌ OVERFLOW: {overflow:,} bytes ({overflow//1024} KB)")
                            return False
                        else:
                            available = ram_size - size
                            print(f"\n✅ OK: {available:,} bytes ({available//1024} KB) available")
                            return True
        print("Could not find .bss section in map file")
        return False
    except FileNotFoundError:
        print(f"Map file not found: {map_file}")
        print("Build the project first with: cmake --build .")
        return False

if __name__ == '__main__':
    map_file = r'Appli\build\eez-bb3plus-cm5-firmware_Appli.map'
    success = get_bss_size(map_file)
    sys.exit(0 if success else 1)
