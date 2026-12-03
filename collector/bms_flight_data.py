import ctypes
import time
from collections.abc import Generator
from contextlib import contextmanager
from multiprocessing import shared_memory

from collector.models.simulator_data import SimulatorData

# ============================================================================
# BMS Shared Memory Interface
# ============================================================================
#
# This module provides low-level access to Falcon BMS shared memory.
# It defines ctypes structures matching BMS FlightData.h and provides a
# context manager for safe shared memory access.
#
# Panel-specific data extraction is handled by individual panel models in
# the models/ directory. This module only provides the raw BMS data structures.
#
# Usage:
#   with open_bms_flightdata() as flight_data:
#       flight_data.refresh()
#       sim_data = extract_encoder_data_from_bms(flight_data)
#       messages = encoders.get_changed_messages(sim_data)


class BmsFlightData(ctypes.Structure):
    """
    Complete BMS FlightData structure matching FlightData.h.

    This ctypes structure must exactly match the memory layout in BMS shared memory.
    All fields from BMS FlightData.h are included to ensure correct alignment.

    Based on BMS 4.37 FlightData version 118.
    Packing: 4 bytes (matches BMS struct packing)
    """
    _pack_ = 4
    _fields_ = [
        # Position and velocity
        ("x", ctypes.c_float),              # North (ft)
        ("y", ctypes.c_float),              # East (ft)
        ("z", ctypes.c_float),              # Down (ft)
        ("xDot", ctypes.c_float),           # North velocity (ft/sec)
        ("yDot", ctypes.c_float),           # East velocity (ft/sec)
        ("zDot", ctypes.c_float),           # Down velocity (ft/sec)

        # Attitude
        ("alpha", ctypes.c_float),          # AOA (degrees)
        ("beta", ctypes.c_float),           # Beta (degrees)
        ("gamma", ctypes.c_float),          # Gamma (radians)
        ("pitch", ctypes.c_float),          # Pitch (radians)
        ("roll", ctypes.c_float),           # Roll (radians)
        ("yaw", ctypes.c_float),            # Yaw (radians)

        # Airspeed
        ("mach", ctypes.c_float),           # Mach number
        ("kias", ctypes.c_float),           # Indicated airspeed (knots)
        ("vt", ctypes.c_float),             # True airspeed (ft/sec)
        ("gs", ctypes.c_float),             # G-force
        ("windOffset", ctypes.c_float),     # Wind delta to FPM (radians)

        # Engine
        ("nozzlePos", ctypes.c_float),      # Nozzle position (0-100%)
        ("internalFuel", ctypes.c_float),   # Internal fuel (lbs)
        ("externalFuel", ctypes.c_float),   # External fuel (lbs)
        ("fuelFlow", ctypes.c_float),       # Fuel flow (lbs/hour)
        ("rpm", ctypes.c_float),            # Engine RPM (0-103%)
        ("ftit", ctypes.c_float),           # Turbine inlet temp (°C)

        # Gear and controls
        ("gearPos", ctypes.c_float),        # Gear position (0=up, 1=down)
        ("speedBrake", ctypes.c_float),     # Speed brake (0=closed, 1=60° open)
        ("epuFuel", ctypes.c_float),        # EPU fuel (0-100%)
        ("oilPressure", ctypes.c_float),    # Oil pressure (0-100%)

        # Lightbits
        ("lightBits", ctypes.c_uint32),     # Primary warning/caution lights

        # Head tracking (inputs - use carefully)
        ("headPitch", ctypes.c_float),      # Head pitch offset (radians)
        ("headRoll", ctypes.c_float),       # Head roll offset (radians)
        ("headYaw", ctypes.c_float),        # Head yaw offset (radians)

        # More lightbits
        ("lightBits2", ctypes.c_uint32),    # Additional status lights
        ("lightBits3", ctypes.c_uint32),    # System lights

        # Countermeasures
        ("ChaffCount", ctypes.c_float),     # Chaff remaining
        ("FlareCount", ctypes.c_float),     # Flares remaining

        # Landing gear positions
        ("NoseGearPos", ctypes.c_float),    # Nose gear position
        ("LeftGearPos", ctypes.c_float),    # Left gear position
        ("RightGearPos", ctypes.c_float),   # Right gear position

        # ADI (Attitude Director Indicator)
        ("AdiIlsHorPos", ctypes.c_float),   # Horizontal ILS bar
        ("AdiIlsVerPos", ctypes.c_float),   # Vertical ILS bar

        # HSI states
        ("courseState", ctypes.c_int32),    # HSI course state
        ("headingState", ctypes.c_int32),   # HSI heading state
        ("totalStates", ctypes.c_int32),    # HSI total states

        # HSI values
        ("courseDeviation", ctypes.c_float),
        ("desiredCourse", ctypes.c_float),
        ("distanceToBeacon", ctypes.c_float),
        ("bearingToBeacon", ctypes.c_float),
        ("currentHeading", ctypes.c_float),
        ("desiredHeading", ctypes.c_float),
        ("deviationLimit", ctypes.c_float),
        ("halfDeviationLimit", ctypes.c_float),
        ("localizerCourse", ctypes.c_float),
        ("airbaseX", ctypes.c_float),
        ("airbaseY", ctypes.c_float),
        ("totalValues", ctypes.c_float),

        # Trim
        ("TrimPitch", ctypes.c_float),      # Pitch trim (-0.5 to +0.5)
        ("TrimRoll", ctypes.c_float),       # Roll trim (-0.5 to +0.5)
        ("TrimYaw", ctypes.c_float),        # Yaw trim (-0.5 to +0.5)

        # HSI flags
        ("hsiBits", ctypes.c_uint32),       # HSI indicator flags

        # Text displays (DED/PFL)
        ("DEDLines", (ctypes.c_char * 26) * 5),     # DED display lines
        ("Invert", (ctypes.c_char * 26) * 5),       # DED invert flags
        ("PFLLines", (ctypes.c_char * 26) * 5),     # PFL display lines
        ("PFLInvert", (ctypes.c_char * 26) * 5),    # PFL invert flags

        # TACAN
        ("UFCTChan", ctypes.c_int32),       # UFC TACAN channel
        ("AUXTChan", ctypes.c_int32),       # AUX TACAN channel

        # RWR (Radar Warning Receiver)
        ("RwrObjectCount", ctypes.c_int32),
        ("RWRsymbol", ctypes.c_int32 * 40),
        ("bearing", ctypes.c_float * 40),
        ("missileActivity", ctypes.c_uint32 * 40),
        ("missileLaunch", ctypes.c_uint32 * 40),
        ("selected", ctypes.c_uint32 * 40),
        ("lethality", ctypes.c_float * 40),
        ("newDetection", ctypes.c_uint32 * 40),

        # Fuel breakdown
        ("fwd", ctypes.c_float),            # Forward tank (lbs)
        ("aft", ctypes.c_float),            # Aft tank (lbs)
        ("total", ctypes.c_float),          # Total fuel (lbs)

        # System info
        ("VersionNum", ctypes.c_int32),     # FlightData version
        ("headX", ctypes.c_float),          # Head X offset (feet)
        ("headY", ctypes.c_float),          # Head Y offset (feet)
        ("headZ", ctypes.c_float),          # Head Z offset (feet)
        ("MainPower", ctypes.c_int32),      # Main power switch (0=down, 1=middle, 2=up)
    ]


class BmsFlightData2(ctypes.Structure):
    """
    Extended BMS FlightData2 structure for additional fields.

    This structure provides access to extended BMS data not in FlightData.
    All fields are included to maintain correct memory alignment.

    Based on BMS 4.37 FlightData2 version 14+.
    Packing: 4 bytes (matches BMS struct packing)
    """
    _pack_ = 4
    _fields_ = [
        # Second engine parameters (two-engine aircraft)
        ("nozzlePos2", ctypes.c_float),     # Engine 2 nozzle (0-100%)
        ("rpm2", ctypes.c_float),           # Engine 2 RPM (0-103%)
        ("ftit2", ctypes.c_float),          # Engine 2 turbine temp (°C)
        ("oilPressure2", ctypes.c_float),   # Engine 2 oil pressure (0-100%)

        # Navigation
        ("navMode", ctypes.c_ubyte),        # Navigation mode
        ("AAUZ", ctypes.c_float),           # Barometric altitude (feet)
        ("tacanInfo", ctypes.c_char * 2),   # TACAN information

        # Extended instrumentation (VERSION 14+)
        ("AltCalReading", ctypes.c_int32),  # Altimeter calibration reading
        ("altBits", ctypes.c_uint32),       # Altimeter flags
        ("powerBits", ctypes.c_uint32),     # Power system flags
        ("blinkBits", ctypes.c_uint32),     # Lamp blinking flags
        ("cmdsMode", ctypes.c_int32),       # Countermeasures mode
        ("uhf_panel_preset", ctypes.c_int32),   # UHF preset channel
        ("uhf_panel_frequency", ctypes.c_int32), # UHF frequency
        ("cabinAlt", ctypes.c_float),       # Cabin altitude (feet)
        ("hydPressureA", ctypes.c_float),   # Hydraulic system A pressure
        ("hydPressureB", ctypes.c_float),   # Hydraulic system B pressure
        ("currentTime", ctypes.c_int32),    # Mission time (seconds)
        ("vehicleACD", ctypes.c_int16),     # Vehicle ACD code
        ("VersionNum", ctypes.c_int32),     # FlightData2 version
        ("fuelFlow2", ctypes.c_float),      # Engine 2 fuel flow (lbs/hour)

        # RWR and multiplayer
        ("RwrInfo", ctypes.c_char * 512),   # RWR information string
        ("lefPos", ctypes.c_float),         # Leading edge flap position
        ("tefPos", ctypes.c_float),         # Trailing edge flap position
        ("vtolPos", ctypes.c_float),        # VTOL position
        ("pilotsOnline", ctypes.c_char),    # Number of pilots online
        ("pilotsCallsign", (ctypes.c_char * 12) * 32),  # Pilot callsigns
        ("pilotsStatus", ctypes.c_char * 32),           # Pilot status

        # Miscellaneous
        ("bumpIntensity", ctypes.c_float),  # Ground bump intensity
        ("latitude", ctypes.c_float),       # Current latitude
        ("longitude", ctypes.c_float),      # Current longitude
        ("RTT_size", ctypes.c_uint16 * 2),  # RTT size
        ("RTT_area", (ctypes.c_uint16 * 4) * 7),  # RTT areas

        # IFF backup
        ("iffBackupMode1Digit1", ctypes.c_char),
        ("iffBackupMode1Digit2", ctypes.c_char),
        ("iffBackupMode3ADigit1", ctypes.c_char),
        ("iffBackupMode3ADigit2", ctypes.c_char),

        # Instrument lighting (VERSION 14)
        ("instrLight", ctypes.c_ubyte),     # Instrument lights (0=OFF, 1=DIM, 2=BRT)

        # VERSION 15
        ("bettyBits", ctypes.c_uint32),     # Betty voice warnings
        ("miscBits", ctypes.c_uint32),      # Miscellaneous status bits
        ("RALT", ctypes.c_float),           # Radar altitude (feet)
        ("bingoFuel", ctypes.c_float),      # Bingo fuel level (lbs)
        ("caraAlow", ctypes.c_float),       # CARA alow setting
        ("bullseyeX", ctypes.c_float),      # Bullseye X (North, feet)
        ("bullseyeY", ctypes.c_float),      # Bullseye Y (East, feet)
        ("BMSVersionMajor", ctypes.c_int32),    # BMS version major
        ("BMSVersionMinor", ctypes.c_int32),    # BMS version minor
        ("BMSVersionMicro", ctypes.c_int32),    # BMS version micro
        ("BMSBuildNumber", ctypes.c_int32),     # BMS build number
        ("StringAreaSize", ctypes.c_uint32),    # String area size
        ("StringAreaTime", ctypes.c_uint32),    # String area timestamp
        ("DrawingAreaSize", ctypes.c_uint32),   # Drawing area size

        # VERSION 16
        ("turnRate", ctypes.c_float),       # Turn rate (degrees/second)

        # VERSION 18
        ("floodConsole", ctypes.c_ubyte),   # Flood console lights (0-6)
    ]


class BmsFlightDataView(SimulatorData):
    """
    Provides safe access to BMS shared memory.
    Exposes BmsFlightData and BmsFlightData2 structures for panel models to extract data.

    Extends SimulatorData for type-safe dispatch in encoder extract_signals() methods.
    """
    def __init__(self, shm: shared_memory.SharedMemory, shm2: shared_memory.SharedMemory | None = None) -> None:
        self._shm: shared_memory.SharedMemory = shm
        self._shm2: shared_memory.SharedMemory | None = shm2
        self._struct: BmsFlightData = BmsFlightData()
        self._struct2: BmsFlightData2 | None = BmsFlightData2() if shm2 else None
        self._size: int = ctypes.sizeof(BmsFlightData)
        self._size2: int = ctypes.sizeof(BmsFlightData2) if shm2 else 0

    def refresh(self) -> None:
        """Copy latest data from shared memory into local struct."""
        src = (ctypes.c_char * self._size).from_buffer_copy(self._shm.buf[:self._size])
        ctypes.memmove(ctypes.addressof(self._struct), src, self._size)

        if self._shm2 and self._struct2:
            src2 = (ctypes.c_char * self._size2).from_buffer_copy(self._shm2.buf[:self._size2])
            ctypes.memmove(ctypes.addressof(self._struct2), src2, self._size2)

    def __getattr__(self, name: str) -> int | float | bytes:
        """
        Access FlightData and FlightData2 fields directly.

        Automatically checks both structures:
        - Primary fields: flight_data.fwd, flight_data.lightBits, etc.
        - Extended fields: flight_data.instrLight, flight_data.AAUZ, etc.

        Args:
            name: Field name to access

        Returns:
            Field value (int, float, or bytes depending on field type)

        Raises:
            AttributeError: If field doesn't exist in either structure
        """
        # Try primary FlightData structure first
        try:
            return getattr(self._struct, name)
        except AttributeError:
            # Fall back to FlightData2 if available
            if self._struct2:
                return getattr(self._struct2, name)
            # Re-raise original error if field not found in either structure
            raise AttributeError(f"BmsFlightDataView has no attribute '{name}'") from None

    # ------------------------------------------------------------------
    # SimulatorData interface
    #
    # Everything BMS-specific is confined here: the x10 fuel scaling, the
    # caution bitfields, the inferred test mode. Encoders see engineering
    # units and light names, so a DCS adapter can satisfy the same interface
    # without any of this leaking into them.
    # ------------------------------------------------------------------

    # BMS reports fwd/aft as needle positions scaled by 10, but total in
    # plain pounds. That asymmetry is real and is exactly the sort of quirk
    # this interface exists to hide.
    @property
    def fuel_fwd_lb(self) -> float:
        return float(self.fwd) / 10.0

    @property
    def fuel_aft_lb(self) -> float:
        return float(self.aft) / 10.0

    @property
    def fuel_total_lb(self) -> float:
        return float(self.total)

    @property
    def epu_fuel_pct(self) -> float:
        return float(self.epuFuel)

    @property
    def hyd_pressure_a_psi(self) -> float:
        return float(self.hydPressureA)

    @property
    def hyd_pressure_b_psi(self) -> float:
        return float(self.hydPressureB)

    @property
    def main_power(self) -> int:
        return int(self.MainPower)

    @property
    def engine_rpm_pct(self) -> float:
        return float(self.rpm)

    @property
    def engine_ftit_c(self) -> float:
        return float(self.ftit)

    @property
    def engine_nozzle_pct(self) -> float:
        return float(self.nozzlePos)

    @property
    def engine_oil_pressure_pct(self) -> float:
        return float(self.oilPressure)

    @property
    def instrument_light(self) -> int:
        return int(self.instrLight)

    @property
    def caution_lights(self) -> frozenset[str]:
        """Decode the three BMS lightbits fields into lit lamp names."""
        from collector.bms_caution_map import BMS_CAUTION_MASKS

        lit = set()
        for entry in BMS_CAUTION_MASKS:
            if int(getattr(self, entry.source)) & entry.mask:
                lit.add(entry.name)
        return frozenset(lit)

    @property
    def caution_test_mode(self) -> bool:
        """BMS has no test flag, so infer it from an implausible bit count."""
        from collector.bms_caution_map import BMS_TEST_MODE_BIT_THRESHOLD

        total = sum(
            int(getattr(self, field)).bit_count()
            for field in ("lightBits", "lightBits2", "lightBits3")
        )
        return total > BMS_TEST_MODE_BIT_THRESHOLD

    @property
    def pfl_lines(self) -> list[str]:
        """PFL text as 5 strings. BMS stores char[5][26], null-padded."""
        try:
            raw = self.PFLLines
        except AttributeError:
            return []
        out = []
        for row in raw:
            out.append(bytes(row).decode("ascii", errors="replace").rstrip("\x00"))
        return out

    def __enter__(self) -> 'BmsFlightDataView':
        return self

    def __exit__(self, *_: object) -> None:
        self._shm.close()


@contextmanager
def open_bms_flightdata(
    shm_name: str = "FalconSharedMemoryArea",
    shm2_name: str = "FalconSharedMemoryArea2",
    retry_delay: int = 5
) -> Generator[BmsFlightDataView, None, None]:
    """
    Context manager for accessing BMS shared memory.
    Opens both BmsFlightData and BmsFlightData2 shared memory areas.

    If BMS is not running, will loop and retry every retry_delay seconds until available.

    Args:
        shm_name: Primary shared memory area name
        shm2_name: Extended shared memory area name (optional)
        retry_delay: Seconds to wait between connection attempts

    Yields:
        BmsFlightDataView: View object providing access to BMS shared memory

    Example:
        with open_bms_flightdata() as bms_data:
            bms_data.refresh()
            airspeed = bms_data.kias
    """
    shm = None
    while shm is None:
        try:
            shm = shared_memory.SharedMemory(name=shm_name)
        except FileNotFoundError as e:
            print(f"Waiting for BMS... ({e}, retrying in {retry_delay}s)")
            time.sleep(retry_delay)

    # Try to open FlightData2 (optional, for extended fields like instrLight)
    shm2 = None
    try:
        shm2 = shared_memory.SharedMemory(name=shm2_name)
    except FileNotFoundError:
        print(f"Warning: {shm2_name} not found, extended fields (instrLight) will not be available")

    view = BmsFlightDataView(shm, shm2)
    try:
        yield view
    finally:
        view.__exit__(None, None, None)
        if shm2:
            shm2.close()

# ============================================================================
# Usage Example: Creating Panel Models
# ============================================================================
#
# Panel models use BmsFlightDataProtocol for type hints and extract data
# via the from_bms() method. All BMS fields are accessible directly.
#
# Example: Creating a new panel model in models/airspeed_indicator.py
# ```python
# from pydantic import Field
# from models.base import CANMessage
# from bms_flight_data import BmsFlightDataProtocol
#
# class AirspeedIndicatorMessage(CANMessage):
#     can_address: int = Field(default=0x400, frozen=True)
#     kias: int = Field(..., description="Indicated airspeed (knots)")
#
#     @classmethod
#     def from_bms(cls, bms_data: BmsFlightDataProtocol):
#         # Access any BMS field - autocomplete works!
#         # Fields from both FlightData and FlightData2 are accessible
#         return cls(kias=int(bms_data.kias))
#
#     @classmethod
#     def from_dcs(cls, dcs_data):
#         raise NotImplementedError("DCS support not yet implemented")
#
#     def value(self) -> int:
#         return self.kias
# ```
#
# All fields are accessed the same way regardless of which structure they
# come from. Examples:
#   - bms_data.fwd              # FlightData field
#   - bms_data.lightBits        # FlightData field
#   - bms_data.instrLight       # FlightData2 field
#   - bms_data.AAUZ             # FlightData2 field
#
# The implementation automatically checks both structures transparently.
