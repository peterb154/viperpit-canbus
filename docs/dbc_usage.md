# CAN Database (DBC) File Usage

## Overview

The `viper-pit-canbus.dbc` file is the **single source of truth** for the CAN bus protocol definition. It defines all messages, signals, units, ranges, and communication relationships between nodes.

## File Format

DBC (CAN Database) is an industry-standard format created by Vector Informatik for documenting CAN networks. It's widely supported by:
- **Analysis tools**: CANalyzer, Kayak, SavvyCAN, Wireshark (with CAN plugin)
- **Python libraries**: cantools, python-can
- **Code generators**: cantools (C), dbcppp (C++)

## Current Message Definitions

### Master → Panels (Data Distribution)

| CAN ID | Name | DLC | Cycle Time | Description |
|--------|------|-----|------------|-------------|
| 0x100 (256) | `CAN_INDICATOR_CAUTION_PANEL` | 4 | 100ms | 32 caution lights + TEST mode |
| 0x415 (1045) | `CAN_GAUGE_FUEL_QTY` | 6 | 100ms | Fuel totalizer (fwd/aft/total) |
| 0x413 (1043) | `CAN_GAUGE_EPU_FUEL` | 2 | 1000ms | EPU fuel percentage |
| 0x500 (1280) | `CAN_GAUGE_FUEL_FLOW` | 2 | 500ms | Fuel flow rate (lbs/hr) |
| 0x700 (1792) | `CAN_SYSTEM_BACKLIGHT` | 1 | 1000ms | Backlight brightness control |

### Panels → Master (Switch Data)

| CAN ID | Name | DLC | Cycle Time | Description |
|--------|------|-----|------------|-------------|
| 0x010 (16) | `CAN_SWITCH_CNSL_RT_SNSR_HUD` | 16 | 50ms | Sensor + HUD panel switches |
| 0x012 (18) | `CAN_SWITCH_CNSL_RT_LIGHTING` | 16 | 50ms | Lighting panel switches |
| 0x014 (20) | `CAN_SWITCH_CNSL_RT_ICE_AVIONICS` | 16 | 50ms | ANTI-ICE + Avionics switches |

## Node Definitions

- **PythonCollector**: BMS data collection script (PC)
- **MasterESP32**: Main data master (ESP32-S3, COM12)
- **CautionPanel**: LED controller (ESP32-S3, COM25)
- **FuelTotalizer**: Gauge controller (ESP32-S3, COM26)
- **ConsolePanels**: Console panel controllers (multiple ESP32 boards)
- **PicoJoystick**: USB HID interface (Raspberry Pi Pico, up to 4 boards)

## Message Details

### CAN_INDICATOR_CAUTION_PANEL (0x100)
**32-bit bitmap representing physical panel layout:**
```
Row 1: FLCS FAULT, ENGINE FAULT, AVIONICS FAULT, SEAT NOT ARMED
Row 2: ELEC SYS, SEC, EQUIP HOT, NWS FAIL
Row 3: PROBE HEAT, FUEL OIL HOT, RADAR ALT, ANTI SKID
Row 4: CADC, INLET ICING, IFF, HOOK
Row 5: STORES CONFIG, OVERHEAT, NUCLEAR*, OXY LOW*
Row 6: ATF NOT ENGAGED, SEC, [blank], CABIN PRESS
Row 7: FWD FUEL LOW, BUC, [blank], [blank]
Row 8: AFT FUEL LOW, [blank], [blank], [blank]

* Not modeled in BMS - only lights during TEST MODE
```

**Special Signals:**
- `TEST_MODE` (bit 31): Illuminates all 32 positions including blanks/unmapped
- Brightness controlled by `MAL_IND_LTS_BRT`/`MAL_IND_LTS_DIM` switches

### CAN_GAUGE_FUEL_QTY (0x415)
**6-byte message with three 16-bit values (little-endian):**

| Bytes | Signal | Type | Range | Unit | Description |
|-------|--------|------|-------|------|-------------|
| 0-1 | `FuelFwd` | uint16 | 0-4100 | lbs | Forward tank gauge position |
| 2-3 | `FuelAft` | uint16 | 0-4100 | lbs | Aft tank gauge position |
| 4-5 | `FuelTotal` | uint16 | 0-15000 | lbs | Total fuel (OLED display) |

**Hardware Mapping:**
- `FuelFwd` → Stepper motor 1 (GPIO35-38)
- `FuelAft` → Stepper motor 2 (GPIO39-42)
- `FuelTotal` → SSD1306 OLED display (GPIO4-5 I2C)

### Switch Messages (0x010, 0x012, 0x014)
**16-byte messages (128 bits per panel):**
- Each switch/encoder position = 1 bit
- Encoders use 3 bits (CW rotation, CCW rotation, push button)
- 3-position switches use 3 bits (2 GPIO + 1 computed middle)
- See panel header files (`include/cnsl_rt_*_map.h`) for bit mappings

## Python Usage with cantools

### Installation
```bash
uv add cantools python-can
```

### Encoding Messages
```python
import cantools
import struct

# Load DBC file
db = cantools.database.load_file('viper-pit-canbus.dbc')

# Get message definition
fuel_msg = db.get_message_by_name('CAN_GAUGE_FUEL_QTY')

# Encode data
data = fuel_msg.encode({
    'FuelFwd': 2100,    # Forward tank: 2100 lbs
    'FuelAft': 1850,    # Aft tank: 1850 lbs
    'FuelTotal': 3950   # Total: 3950 lbs
})

# Send via CAN (or serial JSON for this project)
can_id = fuel_msg.frame_id  # 0x415
print(f"CAN ID: 0x{can_id:03X}, Data: {data.hex()}")
```

### Decoding Messages
```python
# Receive raw CAN data
can_id = 0x415
raw_data = bytes([0x34, 0x08, 0x3A, 0x07, 0x6E, 0x0F])  # Example data

# Decode
msg = db.get_message_by_frame_id(can_id)
decoded = msg.decode(raw_data)

print(f"Forward: {decoded['FuelFwd']} lbs")
print(f"Aft: {decoded['FuelAft']} lbs")
print(f"Total: {decoded['FuelTotal']} lbs")
```

### Signal Value Validation
```python
# cantools automatically validates ranges
fuel_msg = db.get_message_by_name('CAN_GAUGE_FUEL_QTY')

try:
    # This will raise an error - FuelFwd max is 4100
    data = fuel_msg.encode({'FuelFwd': 5000, 'FuelAft': 0, 'FuelTotal': 0})
except cantools.database.EncodeError as e:
    print(f"Validation error: {e}")
```

## C++ Code Generation

### Using cantools (generates C code)
```bash
cantools generate_c_source viper-pit-canbus.dbc -o generated/
```

**Output files:**
- `viper-pit-canbus.h` - Message structs and encode/decode functions
- `viper-pit-canbus.c` - Implementation

### Integration with PlatformIO
```cpp
#include "generated/viper-pit-canbus.h"

// Encode fuel data
struct can_gauge_fuel_qty_t fuel_data = {
    .fuel_fwd = 2100,
    .fuel_aft = 1850,
    .fuel_total = 3950
};

uint8_t buffer[8];
int result = can_gauge_fuel_qty_encode(buffer, &fuel_data, sizeof(buffer));

// Send via TWAI
BMSConfig::sendTWAI(CAN_GA_CNSL_RT_FUEL_QTY, buffer, 6);

// Decode received message
struct can_gauge_fuel_qty_t decoded;
can_gauge_fuel_qty_decode(&decoded, buffer, sizeof(buffer));
```

## Viewing/Editing the DBC File

### SavvyCAN (Free, Open Source)
1. Download from: https://github.com/collin80/SavvyCAN
2. Open DBC file: `File → Load DBC`
3. View message definitions, signals, and bit layouts
4. Export to various formats

### Kayak (Free, Java-based)
1. Download from: https://github.com/dschanoeh/Kayak
2. Create new project, import DBC file
3. Real-time CAN bus monitoring with decoded values

### Vector CANdb++ Editor (Commercial)
Industry-standard tool with advanced features (signal multiplexing, etc.)

## Migration Strategy

### Phase 1: Parallel Operation (Current)
- Keep `lib/CANAddresses.h` as primary reference
- Use DBC file for documentation and analysis
- Manually ensure DBC stays in sync with code

### Phase 2: Python Integration
- Migrate `collector/flight_data.py` to use cantools encoding
- Validate bit-identical output with existing implementation
- Keep C++ code unchanged

### Phase 3: C++ Code Generation
- Generate C++ headers from DBC file
- Create wrapper layer to maintain API compatibility
- Gradually migrate ESP32 firmware to use generated code

### Phase 4: Full Migration
- Remove `lib/CANAddresses.h`
- All message definitions come from DBC
- Use build script to regenerate code on DBC changes

## Adding New Messages

1. **Edit DBC file** with text editor or CANdb++ tool
2. **Define message**: Add `BO_` entry with ID, name, DLC, sender
3. **Add signals**: Define bit positions, ranges, units, receivers
4. **Add comments**: Use `CM_` entries for documentation
5. **Set cycle time**: Add `BA_ "GenMsgCycleTime"` entry
6. **Validate**: Open in SavvyCAN/Kayak to verify layout
7. **Regenerate code**: Run cantools generator for C++/Python
8. **Update firmware**: Integrate generated code into ESP32/collector

## Best Practices

1. **Version control**: Commit DBC file changes with descriptive messages
2. **Signal naming**: Use clear, descriptive names (e.g., `FuelFwd` not `Sig0`)
3. **Units**: Always specify units for analog values (lbs, %, degrees, etc.)
4. **Ranges**: Define realistic min/max for validation
5. **Cycle times**: Document expected transmission rates
6. **Comments**: Add `CM_` entries for complex signals/messages
7. **Enumerations**: Use `VAL_` tables for discrete states (e.g., BacklightMode)

## Tools and Libraries

### Python
- **cantools**: `pip install cantools` - DBC parsing, encoding/decoding
- **python-can**: `pip install python-can` - CAN interface abstraction

### C++
- **cantools**: Built-in C code generator
- **dbcppp**: Modern C++ generator with templates/classes

### Analysis Tools
- **SavvyCAN**: Real-time bus monitoring with DBC support
- **Kayak**: Java-based CAN analysis tool
- **Wireshark**: Packet capture with socketcan/DBC plugins
- **CANalyzer**: Professional-grade analysis (commercial)

## References

- DBC file format: https://github.com/stefanhoelzl/CANpy/blob/master/docs/DBC_Specification.md
- cantools documentation: https://cantools.readthedocs.io/
- SavvyCAN user guide: https://github.com/collin80/SavvyCAN/wiki
