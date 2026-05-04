#!/usr/bin/env python3
"""
Check .extram_data section usage after rebuild.
Shows layout of all global variables marked with EXTRAM_DATA.
Run this after building to see what's allocated in external RAM.
"""
import re
import subprocess
import sys

def parse_map_file(map_file):
    """Parse map file and extract symbols/files in .extram_data section"""
    files = []
    symbols = {}
    in_extram_section = False
    last_file = None

    try:
        with open(map_file, 'r', errors='ignore') as f:
            for line in f:
                # Detect start of .extram_data section
                if ' .extram_data' in line and '0x9' in line:
                    # Parse file allocation: .extram_data   0x90001878      0x88c file.obj
                    match = re.match(r'\s*\.extram_data\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+(.+)', line, re.IGNORECASE)
                    if match:
                        addr = int(match.group(1), 16)
                        size = int(match.group(2), 16)
                        name = match.group(3).strip()

                        # Extract just the filename from the path
                        if '/' in name:
                            filename = name.split('/')[-1].replace('.obj', '')
                        else:
                            filename = name.replace('.obj', '')

                        file_entry = {
                            'addr': addr,
                            'size': size,
                            'name': name,
                            'filename': filename,
                            'symbols': []
                        }
                        files.append(file_entry)
                        last_file = file_entry
                        symbols[addr] = file_entry
                        in_extram_section = True

                # Detect individual symbols (indented lines with addresses and symbol names)
                elif in_extram_section and last_file and line.startswith(' ' * 16) and '0x9' in line:
                    # Format:                 0x90001878                g_variable_name
                    match = re.match(r'\s+(0x[0-9a-f]+)\s+(.+)', line, re.IGNORECASE)
                    if match:
                        addr = int(match.group(1), 16)
                        sym_name = match.group(2).strip()

                        if sym_name and sym_name != '*(.extram_data)' and not sym_name.startswith('LOAD'):
                            last_file['symbols'].append({
                                'addr': addr,
                                'name': sym_name
                            })

                # Detect end of section
                if in_extram_section and '*(.extram_data*)' in line:
                    in_extram_section = False

    except FileNotFoundError:
        print(f"Map file not found: {map_file}")
        print("Build the project first with: cmake --build .")
        return None, None

    return files if files else None, symbols if symbols else None

def get_extram_size_from_map(map_file):
    """Extract __EXTRAM_DATA_SIZE from map file"""
    try:
        with open(map_file, 'r', errors='ignore') as f:
            for line in f:
                if '__EXTRAM_DATA_SIZE' in line:
                    match = re.search(r'0x([0-9a-f]+)', line, re.IGNORECASE)
                    if match:
                        return int(match.group(1), 16)
    except:
        pass
    return None

def analyze_extram(map_file):
    """Main analysis function"""
    files, symbols = parse_map_file(map_file)
    total_size = get_extram_size_from_map(map_file)

    EXTRAM_TOTAL = 0x02000000  # 32 MB from linker script
    EXTRAM_BEGIN = 0x90000000

    if total_size is None:
        print("Could not find __EXTRAM_DATA_SIZE in map file")
        return False

    # Print summary
    print(f"\n{'='*80}")
    print(f"EXTERNAL RAM (.extram_data) LAYOUT")
    print(f"{'='*80}")
    print(f"Total EXTRAM size:     0x{EXTRAM_TOTAL:x} ({EXTRAM_TOTAL:,} bytes, {EXTRAM_TOTAL//1024//1024} MB)")
    print(f".extram_data usage:    0x{total_size:x} ({total_size:,} bytes, {total_size//1024} KB)")

    if total_size > 0:
        used_percent = (total_size * 100) // EXTRAM_TOTAL
        available = EXTRAM_TOTAL - total_size
        print(f"Available:             0x{available:x} ({available:,} bytes, {available//1024} KB)")
        print(f"Usage:                 {used_percent}%")

        if total_size > EXTRAM_TOTAL:
            overflow = total_size - EXTRAM_TOTAL
            print(f"\n❌ OVERFLOW: {overflow:,} bytes ({overflow//1024} KB)")
            return False
        else:
            print(f"\n✅ OK")
    else:
        print("No EXTRAM_DATA variables found")
        return True

    # Print file allocation summary
    if files:
        print(f"\n{'='*80}")
        print(f"FILES CONTRIBUTING TO .extram_data (sorted by size)")
        print(f"{'='*80}")
        print(f"{'Address':<12} {'Size (bytes)':<15} {'Size (KB)':<12} {'File':<50}")
        print(f"{'-'*89}")

        # Sort by size descending
        files.sort(key=lambda x: x['size'], reverse=True)

        cumulative = 0
        for file in files:
            size_kb = file['size'] / 1024
            cumulative += file['size']
            # Truncate long names
            name = file['filename']
            if len(name) > 49:
                name = name[:46] + "..."
            print(f"0x{file['addr']:08x}     {file['size']:>10,}       {size_kb:>10.2f}   {name}")

        print(f"{'-'*89}")
        print(f"{'TOTAL':<12} {cumulative:>10,}       {cumulative/1024:>10.2f}")

    # Print individual symbols if available
    if files and any(f['symbols'] for f in files):
        print(f"\n{'='*80}")
        print(f"INDIVIDUAL SYMBOLS IN .extram_data")
        print(f"{'='*80}")

        for file in files:
            if file['symbols']:
                print(f"\n{file['filename']}:")
                for sym in file['symbols']:
                    print(f"  0x{sym['addr']:08x}  {sym['name']}")

    print(f"{'='*80}\n")
    return True

if __name__ == '__main__':
    map_file = r'Appli\build\eez-bb3plus-cm5-firmware_Appli.map'
    success = analyze_extram(map_file)
    sys.exit(0 if success else 1)
