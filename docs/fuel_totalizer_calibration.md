# Fuel Totalizer Calibration Guide

This guide describes how to calibrate the F-16 fuel totalizer gauge with a BKA30D-R5C (VID28-05) dual-shaft stepper motor.

## Overview

The fuel totalizer uses a **hardware stop** as the absolute reference point. The gauge face has physical markings for 0 lbs and 4100 lbs, but the hardware stop is positioned below the zero mark. Calibration involves measuring the exact step counts from the hardware stop to these two positions.

## Hardware Components

- **ESP32-S3** controller
- **1x BKA30D-R5C (VID28-05) dual-shaft stepper** (1080 steps/360°, no internal stops)
- **0.91" SSD1306 OLED display** (128x32, I2C)
- **Hardware stop** (a pin melted into the gauge face below the zero mark)

## GPIO Pinout

### Stepper Motors
- **FWD Fuel (Stepper 1)**: GPIO 37, 38, 35, 36 (4-wire coil control)
- **AFT Fuel (Stepper 2)**: GPIO 39, 40, 41, 42 (4-wire coil control)

### OLED Display
- **SDA**: GPIO 4
- **SCL**: GPIO 5

## Calibration Procedure

### Prerequisites

1. Fuel totalizer gauge physically installed and connected
2. ESP32-S3 connected via USB (COM26)
3. Serial monitor open at 115200 baud
4. Needles can move freely without obstruction

### Step 1: Initial Setup

Flash the fuel totalizer firmware with **placeholder calibration values**:

```cpp
#define ZERO_OFFSET_STEPS 50         // Placeholder - will measure
#define FULL_SCALE_OFFSET_STEPS 767  // Placeholder - will measure
```

Build and upload:
```bash
uv run pio run -e fuel-totalizer -t upload
```

### Step 2: Power On and Observe

On startup, the system will:
1. Show splash screen: "Sockeye's ViperPit CANbus"
2. Roll both needles **backwards** to hit the hardware stop
3. Set hardware stop as **position 0**
4. Attempt to move forward to the placeholder zero position (will be wrong initially)

### Step 3: Manual Needle Positioning

Use serial commands to manually position the needles:

**Commands:**
- `w` - FWD needle forward (+1 step)
- `s` - FWD needle backward (-1 step)
- `a` - AFT needle forward (+1 step)
- `d` - AFT needle backward (-1 step)
- `p` - Print current positions (steps, degrees, fuel lbs)
- `?` - Show help

**Serial Output Example:**
```
FWD: 92 steps (30.67°, 526 lbs)
```

### Step 4: Measure Zero Position

1. Use `w` key to move FWD needle forward from hardware stop
2. Stop when needle aligns with **0 lbs** mark on gauge face
3. Press `p` to print position
4. **Record the step count** (e.g., 92 steps)
5. Repeat with AFT needle using `a` key to verify consistency

**Example Output:**
```
--- Current Positions ---
FWD: 92 steps = 30.67° = 526 lbs
AFT: 92 steps = 30.67° = 526 lbs
TOTAL: 1052 lbs
------------------------
```

The step count you need is: **92 steps**

### Step 5: Measure Full Scale Position

1. Continue pressing `w` to move FWD needle forward
2. Stop when needle aligns with **4100 lbs** mark on gauge face
3. Press `p` to print position
4. **Record the step count** (e.g., 800 steps)
5. Verify with AFT needle

**Example Output:**
```
--- Current Positions ---
FWD: 800 steps = 266.67° = 4572 lbs
AFT: 800 steps = 266.67° = 4572 lbs
TOTAL: 9144 lbs
------------------------
```

The step count you need is: **800 steps**

### Step 6: Update Firmware Constants

Edit `src/fuel_totalizer.cpp` and update these values:

```cpp
// Hardware stop calibration (MEASURED VALUES)
#define BACKSTOP_STEPS 1000          // Roll back this many steps to ensure hitting stop
#define ZERO_OFFSET_STEPS 92         // Steps from stop to zero mark (YOUR MEASURED VALUE)
#define FULL_SCALE_OFFSET_STEPS 800  // Steps from stop to 4100 lbs mark (YOUR MEASURED VALUE)
```

### Step 7: Rebuild and Test

1. Rebuild firmware:
   ```bash
   uv run pio run -e fuel-totalizer -t upload
   ```

2. Power cycle the ESP32

3. Observe startup sequence:
   - Needles roll back to hardware stop
   - Needles roll forward to zero mark (0 lbs)
   - Display shows "0"

4. Test manual positioning:
   - Press `w` until FWD needle reaches 4100 lbs
   - Verify display shows approximately 4100 lbs
   - Verify needle aligns with gauge marking

### Step 8: Verify Calibration

Power cycle several times and verify:
- ✅ Needles always return to 0 lbs on startup
- ✅ Display shows "0" at zero mark
- ✅ Needles reach 4100 lbs at correct gauge position
- ✅ Display shows "4100" at full scale
- ✅ Intermediate positions are linear (e.g., 2050 lbs at halfway point)

## Calibration Constants Explained

### Key Values

```cpp
#define ZERO_OFFSET_STEPS 92         // Steps from hardware stop to 0 lbs
#define FULL_SCALE_OFFSET_STEPS 800  // Steps from hardware stop to 4100 lbs
#define STEPS_FULL_SCALE 708         // Calculated: 800 - 92 = 708 steps for full range
#define MAX_ROTATION_DEGREES 236.0°   // Calculated: 708 steps * 1/3° per step
```

### How It Works

1. **Hardware stop** = absolute reference (position 0)
2. **Zero mark** = ZERO_OFFSET_STEPS from stop (92 steps)
3. **4100 lbs mark** = FULL_SCALE_OFFSET_STEPS from stop (800 steps)
4. **Usable range** = FULL_SCALE_OFFSET_STEPS - ZERO_OFFSET_STEPS (708 steps)

### Fuel Mapping Formula

```cpp
int stepsFromZero = currentSteps - ZERO_OFFSET_STEPS;
float fuelLbs = (stepsFromZero / (float)STEPS_FULL_SCALE) * MAX_FUEL_LBS;
```

**Example:**
- At position 92: (92-92)/708 * 4100 = **0 lbs**
- At position 446: (446-92)/708 * 4100 = **2050 lbs**
- At position 800: (800-92)/708 * 4100 = **4100 lbs**

## Troubleshooting

### Needles Don't Move During Homing
- Check GPIO connections (GPIO 35-42)
- Verify stepper motor power supply
- Check for mechanical binding
- Serial monitor should show "Rolling backwards to hit physical stop..."

### Needles Overshoot Zero/4100 Marks
- Re-measure ZERO_OFFSET_STEPS and FULL_SCALE_OFFSET_STEPS
- Ensure needles aren't slipping on motor shafts
- Check for mechanical resistance

### Display Shows Incorrect Fuel Values
- Verify `stepsToFuel()` mapping function
- Check that `fwdPos` and `aftPos` are set correctly in `initializeToStop()`
- Print debug info with `p` command

### Needles Don't Return to Zero on Startup
- Increase `BACKSTOP_STEPS` if not reaching hardware stop
- Check mechanical stop is functioning
- Verify `initializeToStop()` completes both steps

### One Needle Moves Wrong Direction
- Swap pin pairs in stepper definitions (e.g., swap PIN1/PIN2 with PIN3/PIN4)
- Check `cnsl_rt_fwd_map.h` for correct pin assignments

## CAN Bus Integration

After calibration, the fuel totalizer will:
1. Initialize to zero on startup
2. Listen for CAN messages with fuel data
3. Update needles based on incoming values

**CAN Addresses (planned):**
- `0x4A0`: Forward fuel tank (0-4100 lbs) - 2 bytes
- `0x4A1`: Aft fuel tank (0-4100 lbs) - 2 bytes

**Message Format:**
```
[FUEL_LOW_BYTE, FUEL_HIGH_BYTE]
```

## Maintenance

### Re-Calibration Required When:
- Stepper motors are replaced
- Needles are removed and reinstalled
- Mechanical binding occurs
- Gauge face is replaced
- Needles drift over time (mechanical wear)

### Backup Calibration Values
Save your measured values somewhere safe:

```
ZERO_OFFSET_STEPS = 92
FULL_SCALE_OFFSET_STEPS = 800
Date calibrated: [DATE]
Gauge serial number: [SN]
```

## Reference Files

- **Firmware**: `src/fuel_totalizer.cpp`
- **Constants**: Lines 74-83 in fuel_totalizer.cpp
- **PlatformIO Config**: `platformio.ini` (env:fuel-totalizer)
- **Project Docs**: `CLAUDE.md`, `README.md`

## Questions?

If calibration issues persist:
1. Check serial monitor for error messages
2. Verify all GPIO connections
3. Test steppers individually with manual commands
4. Measure actual rotation degrees with protractor
5. Compare measured degrees to calculated `MAX_ROTATION_DEGREES`

---

**Last Updated**: 2025-11-02
**Firmware Version**: 1.0
**Hardware**: ESP32-S3 + BKA30D-R5C stepper + SSD1306 OLED
