"""
PlatformIO pre-build script to validate switch routing configuration.

This script runs automatically before building master firmware to ensure
SwitchRouting.h is valid against the DBC file.
"""

import os
import subprocess
import sys
from pathlib import Path

# Get project root directory
# SCons runs from project root, so current directory is project root
project_dir = Path(os.getcwd())
validation_script = project_dir / "scripts" / "validate_switch_routing.py"

# Print header
print("=" * 70)
print("PRE-BUILD: Validating Switch Routing Configuration")
print("=" * 70)

# Run validation script
try:
    result = subprocess.run(
        [sys.executable, str(validation_script)],
        cwd=str(project_dir),
        capture_output=True,
        text=True,
        check=False
    )

    # Print output
    print(result.stdout)

    if result.returncode != 0:
        # Validation failed - print error and stop build
        print(result.stderr)
        print("=" * 70)
        print("BUILD ABORTED: Switch routing validation failed!")
        print("Fix errors in include/SwitchRouting.h and try again.")
        print("=" * 70)
        sys.exit(1)
    else:
        print("=" * 70)
        print("Switch routing validation passed - proceeding with build")
        print("=" * 70)

except Exception as e:
    print(f"ERROR: Failed to run validation script: {e}")
    print("=" * 70)
    print("BUILD ABORTED: Could not validate switch routing")
    print("=" * 70)
    sys.exit(1)
