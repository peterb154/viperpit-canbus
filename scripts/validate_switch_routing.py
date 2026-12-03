#!/usr/bin/env python3
"""
Validate SwitchRouting.h against DBC file.

This script ensures that the master firmware's switch routing configuration
is compatible with the DBC-driven panel firmware by validating:
- Bit counts match DBC signal counts
- CAN addresses exist in DBC
- No overlapping button assignments
- Button numbers within valid range (0-127)
- Pico numbers valid (1-4)
"""

import re
import sys
from pathlib import Path
from typing import List, Dict, Tuple

try:
    import cantools
except ImportError:
    print("Error: cantools library not found")
    print("Install with: uv add cantools")
    sys.exit(1)


class SwitchMapping:
    """Represents a switch routing entry from SwitchRouting.h"""

    def __init__(
        self,
        can_addr: int,
        start_bit: int,
        bit_count: int,
        pico_num: int,
        start_button: int,
        description: str,
    ):
        self.can_addr = can_addr
        self.start_bit = start_bit
        self.bit_count = bit_count
        self.pico_num = pico_num
        self.start_button = start_button
        self.description = description

    @property
    def end_button(self) -> int:
        """Last button number (inclusive)"""
        return self.start_button + self.bit_count - 1

    def __repr__(self):
        return (
            f"SwitchMapping(0x{self.can_addr:03X}, bits {self.start_bit}-"
            f"{self.start_bit + self.bit_count - 1} → "
            f"Pico {self.pico_num}, buttons {self.start_button}-{self.end_button})"
        )


def parse_dbc_file(dbc_path: Path) -> cantools.database.Database:
    """Load and parse the DBC file"""
    try:
        db = cantools.database.load_file(str(dbc_path))
        return db
    except Exception as e:
        print(f"Error loading DBC file: {e}")
        sys.exit(1)


def parse_switch_routing(routing_path: Path) -> List[SwitchMapping]:
    """Parse SwitchRouting.h and extract mapping entries"""
    content = routing_path.read_text()

    # Find the SWITCH_MAPPINGS array
    # Pattern: {CAN_SW_*, startBit, bitCount, picoNum, startButton, "description"}
    pattern = r"\{\s*(\w+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\"([^\"]+)\"\s*\}"

    mappings = []
    for match in re.finditer(pattern, content):
        # Check if this line is commented out
        line_start = content.rfind('\n', 0, match.start()) + 1
        line_prefix = content[line_start:match.start()].strip()
        if line_prefix.startswith('//'):
            continue  # Skip commented-out entries
        can_addr_name = match.group(1)
        start_bit = int(match.group(2))
        bit_count = int(match.group(3))
        pico_num = int(match.group(4))
        start_button = int(match.group(5))
        description = match.group(6)

        # Resolve CAN address constant (look for #define earlier in file)
        addr_pattern = rf"#define\s+{can_addr_name}\s+\(?0x([0-9A-Fa-f]+)u?\)?"
        addr_match = re.search(addr_pattern, content)
        if not addr_match:
            # Try looking in CANAddresses.h
            can_addr_path = routing_path.parent.parent / "lib" / "CANAddresses.h"
            if can_addr_path.exists():
                can_addr_content = can_addr_path.read_text()
                addr_match = re.search(addr_pattern, can_addr_content)

        if not addr_match:
            # Try looking in generated viper.h
            viper_h_path = routing_path.parent.parent / "lib" / "CANMessages" / "viper.h"
            if viper_h_path.exists():
                viper_h_content = viper_h_path.read_text()
                addr_match = re.search(addr_pattern, viper_h_content)

        if addr_match:
            can_addr = int(addr_match.group(1), 16)
        else:
            print(f"Warning: Could not resolve CAN address for {can_addr_name}")
            continue

        mappings.append(
            SwitchMapping(
                can_addr, start_bit, bit_count, pico_num, start_button, description
            )
        )

    return mappings


def get_switch_messages(db: cantools.database.Database) -> Dict[int, Tuple[str, int]]:
    """Extract switch panel messages from DBC (CAN_SW_* messages)"""
    switch_msgs = {}
    for msg in db.messages:
        # Switch messages are in range 0x001-0x0FF
        if 0x001 <= msg.frame_id <= 0x0FF:
            signal_count = len(msg.signals)
            switch_msgs[msg.frame_id] = (msg.name, signal_count)
    return switch_msgs


def validate_routing(
    mappings: List[SwitchMapping], switch_msgs: Dict[int, Tuple[str, int]]
) -> Tuple[List[str], List[str]]:
    """
    Validate routing configuration.
    Returns (errors, warnings) tuple.
    """
    errors = []
    warnings = []

    for mapping in mappings:
        # Check if CAN address exists in DBC
        if mapping.can_addr not in switch_msgs:
            errors.append(
                f"CAN address 0x{mapping.can_addr:03X} in routing table not found in DBC"
            )
            continue

        msg_name, signal_count = switch_msgs[mapping.can_addr]

        # Check if bit count matches DBC signal count
        if mapping.bit_count != signal_count:
            errors.append(
                f"{msg_name} (0x{mapping.can_addr:03X}): Bit count mismatch!\n"
                f"  - SwitchRouting.h says: {mapping.bit_count} bits\n"
                f"  - DBC file has: {signal_count} signals\n"
                f"  - Fix: Change bitCount from {mapping.bit_count} to {signal_count}"
            )

        # Check if start bit is 0 (we assume contiguous signals from bit 0)
        if mapping.start_bit != 0:
            warnings.append(
                f"{msg_name} (0x{mapping.can_addr:03X}): Non-zero start bit ({mapping.start_bit}). "
                "Ensure DBC signals start at bit 0."
            )

        # Check Pico number is valid (1-4)
        if not 1 <= mapping.pico_num <= 4:
            errors.append(
                f"{msg_name} (0x{mapping.can_addr:03X}): Invalid Pico number {mapping.pico_num}. "
                "Must be 1-4."
            )

        # Check button numbers are in range (0-127)
        if not 0 <= mapping.start_button <= 127:
            errors.append(
                f"{msg_name} (0x{mapping.can_addr:03X}): Start button {mapping.start_button} "
                "out of range (0-127)."
            )

        if mapping.end_button > 127:
            errors.append(
                f"{msg_name} (0x{mapping.can_addr:03X}): End button {mapping.end_button} "
                f"exceeds maximum (127). Buttons {mapping.start_button}-{mapping.end_button} "
                f"span {mapping.bit_count} buttons."
            )

    # Check for overlapping button assignments on same Pico
    pico_assignments: Dict[int, List[Tuple[int, int, str]]] = {
        1: [],
        2: [],
        3: [],
        4: [],
    }

    for mapping in mappings:
        if 1 <= mapping.pico_num <= 4:
            pico_assignments[mapping.pico_num].append(
                (mapping.start_button, mapping.end_button, mapping.description)
            )

    for pico_num, assignments in pico_assignments.items():
        if len(assignments) < 2:
            continue

        # Sort by start button
        assignments.sort()

        for i in range(len(assignments) - 1):
            start1, end1, desc1 = assignments[i]
            start2, end2, desc2 = assignments[i + 1]

            # Check for overlap
            if end1 >= start2:
                errors.append(
                    f"Pico {pico_num}: Overlapping button assignments!\n"
                    f"  - {desc1}: buttons {start1}-{end1}\n"
                    f"  - {desc2}: buttons {start2}-{end2}\n"
                    f"  - Overlap: buttons {start2}-{end1}"
                )

    return errors, warnings


def main():
    # Paths (script is in scripts/, project root is parent)
    project_root = Path(__file__).parent.parent
    dbc_path = project_root / "viper-pit-canbus.dbc"
    routing_path = project_root / "include" / "SwitchRouting.h"

    print("=" * 70)
    print("Switch Routing Validation")
    print("=" * 70)

    # Check files exist
    if not dbc_path.exists():
        print(f"Error: DBC file not found: {dbc_path}")
        sys.exit(1)

    if not routing_path.exists():
        print(f"Error: SwitchRouting.h not found: {routing_path}")
        sys.exit(1)

    # Load DBC
    print(f"\nLoading DBC file: {dbc_path.name}")
    db = parse_dbc_file(dbc_path)
    switch_msgs = get_switch_messages(db)
    print(f"Found {len(switch_msgs)} switch panel messages in DBC")

    # Parse routing table
    print(f"\nParsing routing table: {routing_path.name}")
    mappings = parse_switch_routing(routing_path)
    print(f"Found {len(mappings)} routing entries")

    # Display routing table
    print("\n" + "-" * 70)
    print("Current Routing Configuration:")
    print("-" * 70)
    for mapping in mappings:
        msg_name, signal_count = switch_msgs.get(
            mapping.can_addr, ("UNKNOWN", 0)
        )
        status = "✓" if mapping.bit_count == signal_count else "✗"
        print(
            f"{status} {msg_name:25} (0x{mapping.can_addr:03X}): "
            f"{mapping.bit_count:2} bits → "
            f"Pico {mapping.pico_num}, buttons {mapping.start_button:3}-{mapping.end_button:3}"
        )

    # Validate
    print("\n" + "-" * 70)
    print("Validation Results:")
    print("-" * 70)
    errors, warnings = validate_routing(mappings, switch_msgs)

    # Display warnings
    if warnings:
        print("\n⚠️  Warnings:")
        for warning in warnings:
            print(f"  {warning}")

    # Display errors
    if errors:
        print("\n❌ Errors:")
        for i, error in enumerate(errors, 1):
            print(f"\n{i}. {error}")

        print("\n" + "=" * 70)
        print(f"Validation FAILED: {len(errors)} error(s) found")
        print("=" * 70)
        sys.exit(1)
    else:
        print("\n✅ All validation checks passed!")
        print("\n" + "=" * 70)
        print("Validation SUCCESSFUL")
        print("=" * 70)
        sys.exit(0)


if __name__ == "__main__":
    main()
