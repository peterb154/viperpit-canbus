#!/usr/bin/env python3
"""
Generate CAN message encoding/decoding code from DBC file.

Usage:
    python scripts/generate_can_code.py
    uv run scripts/generate_can_code.py
"""

import subprocess
import sys
from pathlib import Path

# Configuration
DBC_FILE = "viper-pit-canbus.dbc"
DATABASE = "viper"
OUTPUT_DIR = Path("lib/CANMessages")


def generate_code():
    """Generate C code from DBC file using cantools."""
    result = subprocess.run(
        [
            # sys.executable, not bare "python" - inside `uv run` the venv
            # interpreter is not necessarily on PATH under that name, and the
            # script then fails with a bare CalledProcessError.
            sys.executable, "-m", "cantools",
            "generate_c_source",
            DBC_FILE,
            "-o", OUTPUT_DIR,
            "--database-name", DATABASE,
            "--no-floating-point-numbers"  # Embedded-friendly: use integers only
        ],
        check=True,
        capture_output=True,
        text=True,
    )

    print(result.stdout)



def main():
    generate_code()

if __name__ == "__main__":
    exit(main())
