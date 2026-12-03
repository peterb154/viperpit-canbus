"""
Pytest fixtures for BMS collector tests.

The mock flight data is SimulatedBmsData (see collector/simulator.py), a real
subclass of BmsFlightDataView backed by local ctypes structs.

This replaced a hand-rolled MockFlightData that declared each field it knew
about as a plain attribute and was registered as a virtual subclass so
isinstance() checks would pass. That mock had to be edited every time an
encoder started reading a new BMS field, and when EPU fuel and hydraulic
pressure were added in November it was not - so the suite failed with
"'MockFlightData' object has no attribute 'epuFuel'" and stayed red.

Using the real ctypes structs means every BMS field exists automatically, with
the real types and sizes, so adding an encoder cannot silently break the
fixtures. It also means a typo'd field name raises here exactly as it would
against live BMS.
"""
import pytest

from collector.simulator import SimulatedBmsData


def MockFlightData(  # noqa: N802 - kept as a class-like name for existing tests
    fwd=23450.0,
    aft=18920.0,
    total=4237,
    lightBits=0x40000 | 0x100000,
    lightBits2=0x40000,
    lightBits3=0x400,
    instrLight=2,
    PFLLines=None,
    MainPower=2,
    epuFuel=99.0,
    hydPressureA=3000.0,
    hydPressureB=3000.0,
) -> SimulatedBmsData:
    """
    Build flight data with the same keyword API the old mock class had.

    fwd/aft are taken RAW, i.e. already scaled by 10 the way BMS reports them -
    the existing tests pass values like 23450.0 meaning 2345 lb, and pass
    deliberately out-of-range values to exercise clamping. Use
    SimulatedBmsData.set_fuel() when you want to think in pounds instead.
    """
    d = SimulatedBmsData()
    d.set(
        fwd=fwd, aft=aft, total=total,
        lightBits=lightBits, lightBits2=lightBits2, lightBits3=lightBits3,
        instrLight=instrLight, MainPower=MainPower, epuFuel=epuFuel,
        hydPressureA=hydPressureA, hydPressureB=hydPressureB,
    )

    if PFLLines is None:
        d.set_pfl(["Test Line 1"] * 5)
    else:
        # Tests pass rows as str, bytes, or list[int] of character codes.
        rows = []
        for row in PFLLines:
            if isinstance(row, str):
                rows.append(row)
            elif isinstance(row, bytes | bytearray):
                rows.append(bytes(row).decode("ascii", "replace"))
            else:
                rows.append("".join(chr(c) for c in row))
        d.set_pfl(rows)

    return d


@pytest.fixture
def mock_flight_data():
    """
    Flight data with plausible values for a jet on the ramp.

    Fuel goes through set_fuel() because BMS scales fwd/aft by 10 but reports
    total in plain pounds - see SimulatedBmsData.set_fuel().
    """
    d = SimulatedBmsData()
    d.set(
        MainPower=2,
        epuFuel=99.0,
        hydPressureA=3000.0,
        hydPressureB=3000.0,
        lightBits=0x40000 | 0x100000,
        lightBits2=0x40000,
        lightBits3=0x400,
        instrLight=2,
    )
    d.set_fuel(2345.0, 1892.0, 4237.0)
    d.set_pfl(["Test Line 1"] * 5)
    return d


@pytest.fixture
def mock_flight_data_with_test_mode():
    """Flight data with TEST MODE active - more than 40 caution lights lit."""
    d = SimulatedBmsData()
    d.set(
        MainPower=2,
        epuFuel=99.0,
        hydPressureA=3000.0,
        hydPressureB=3000.0,
        lightBits=0xFFFFFFFF,
        lightBits2=0xFFFFFFFF,
        lightBits3=0xFFFFFFFF,
        instrLight=2,
    )
    d.set_fuel(2345.0, 1892.0, 4237.0)
    d.set_pfl(["Test Line 1"] * 5)
    return d
