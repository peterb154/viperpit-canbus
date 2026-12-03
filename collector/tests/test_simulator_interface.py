"""
Guards on the simulator-agnostic seam.

The whole point of SimulatorData is that a second simulator needs ONE adapter,
not a second branch in every encoder. These tests fail if that erodes - which
it will silently, because reaching for a BMS field inside an encoder works
perfectly until the day someone runs DCS.
"""

import inspect
import pathlib

import pytest

from collector.models import CANEncoderCollection
from collector.models.simulator_data import SimulatorData
from collector.simulator import SimulatedBmsData

ENCODER_DIR = pathlib.Path("collector/models")

# BMS struct field names. These are the C++ names from FlightData.h and must
# not appear in encoder code - only behind the interface.
BMS_FIELD_NAMES = [
    "lightBits", "lightBits2", "lightBits3", "instrLight", "epuFuel",
    "hydPressureA", "hydPressureB", "MainPower", "PFLLines",
    "nozzlePos", "oilPressure",
]


@pytest.mark.unit
def test_no_encoder_references_bms_types():
    """
    No encoder may import or isinstance-check a BMS type.

    Every encoder used to do `isinstance(sim_data, BmsFlightDataView)` and
    raise NotImplementedError otherwise. That is the pattern this seam exists
    to remove.
    """
    offenders = []
    for path in ENCODER_DIR.glob("*.py"):
        if path.name in ("simulator_data.py", "__init__.py"):
            continue
        for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            code = line.split("#")[0]
            if "BmsFlightDataView" in code or "bms_flight_data" in code:
                offenders.append(f"{path.name}:{lineno}: {line.strip()}")
    assert not offenders, "encoders must not reference BMS types:\n" + "\n".join(offenders)


@pytest.mark.unit
def test_no_encoder_reads_bms_struct_fields():
    """
    Encoders must read semantic properties, not raw BMS field names.

    `sim_data.epuFuel` works today and breaks the moment a non-BMS adapter is
    passed in. `sim_data.epu_fuel_pct` works for both.
    """
    offenders = []
    for path in ENCODER_DIR.glob("*.py"):
        if path.name in ("simulator_data.py", "__init__.py"):
            continue
        for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            code = line.split("#")[0]
            for field in BMS_FIELD_NAMES:
                if f"sim_data.{field}" in code:
                    offenders.append(f"{path.name}:{lineno}: sim_data.{field}")
    assert not offenders, (
        "encoders must use SimulatorData properties, not BMS fields:\n"
        + "\n".join(offenders)
    )


@pytest.mark.unit
def test_bms_view_implements_the_whole_interface():
    """
    A partial implementation would fail at runtime on whichever gauge happened
    to need the missing property - and only for some flight states.
    """
    required = {
        name for name, obj in inspect.getmembers(SimulatorData)
        if getattr(obj, "__isabstractmethod__", False)
    }
    assert required, "SimulatorData declares no abstract properties"

    sim = SimulatedBmsData()
    missing = [name for name in sorted(required) if not hasattr(sim, name)]
    assert not missing, f"BMS adapter is missing: {missing}"


@pytest.mark.unit
def test_every_interface_property_is_readable():
    """Reading each property must not raise on a default-constructed adapter."""
    required = sorted(
        name for name, obj in inspect.getmembers(SimulatorData)
        if getattr(obj, "__isabstractmethod__", False)
    )
    sim = SimulatedBmsData()
    failures = []
    for name in required:
        try:
            getattr(sim, name)
        except Exception as exc:                      # noqa: BLE001 - reporting
            failures.append(f"{name}: {type(exc).__name__}: {exc}")
    assert not failures, "properties that raised:\n" + "\n".join(failures)


@pytest.mark.unit
def test_caution_light_names_agree_across_the_seam():
    """
    The BMS map emits light NAMES; the encoder maps names to panel positions.
    A name in one and not the other means a lamp silently never lights - or,
    now, that extract_signals() raises. Either way it is a mapping bug.
    """
    from collector.bms_caution_map import BMS_CAUTION_MASKS
    from collector.models.caution_panel import CautionPanelEncoder

    bms_names = {m.name for m in BMS_CAUTION_MASKS}
    panel_names = set(CautionPanelEncoder.PANEL_BITS)

    unknown = bms_names - panel_names
    assert not unknown, f"BMS reports lamps the panel has no position for: {sorted(unknown)}"

    # The reverse is legitimate - NUCLEAR and EEC have no BMS source and light
    # only in TEST MODE - so assert exactly which, rather than that none exist.
    assert panel_names - bms_names == {"NUCLEAR", "EEC"}


@pytest.mark.unit
def test_encoders_run_against_the_interface_alone():
    """
    End-to-end proof of the seam: every encoder produces frames from an object
    used only through SimulatorData.
    """
    sim = SimulatedBmsData()
    sim.set(MainPower=2, instrLight=2, epuFuel=50.0,
            hydPressureA=3000.0, hydPressureB=3000.0,
            rpm=85.0, ftit=700.0, nozzlePos=40.0, oilPressure=70.0)
    sim.set_fuel(2000.0, 2000.0, 4000.0)
    sim.set_pfl(["TEST"])

    frames = CANEncoderCollection().encode_all(sim)
    expected = {0x415, 0x413, 0x414, 0x501, 0x100, 0x700} | set(range(0x620, 0x634))
    assert expected - set(frames) == set()
