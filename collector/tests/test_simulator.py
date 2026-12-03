"""
Tests for the pit simulator and, through it, the whole encoder layer.

These run with no BMS, no serial port and no hardware. Every test drives a
real CANEncoderCollection and decodes the resulting frames with cantools
against the real DBC, so a break anywhere in

    field -> encoder -> DBC -> CAN frame

fails here rather than on a gauge nobody is looking at.

Several assertions encode things that were learned the hard way on hardware
and are cheap to regress:
  - BMS scales fwd/aft by 10 but not total
  - hydraulic needles must read 0 with main power down
  - the caution panel's TEST bit depends on how many lightbits are set
"""

import pathlib

import cantools
import pytest

from collector.models import CANEncoderCollection
from collector.simulator import (
    ALL_EXCLUDED,
    ALL_ORDER,
    SCENARIOS,
    SimulatedBmsData,
    lighting_switch_frame,
    scen_all,
)

DBC_PATH = "viper-pit-canbus.dbc"

FUEL_QTY = 0x415
EPU_FUEL = 0x413
HYDRAULIC = 0x414
CAUTION = 0x100
LIGHTING = 0x700
PFL_LINE1_TEXT1 = 0x620


@pytest.fixture(scope="module")
def db():
    return cantools.database.load_file(DBC_PATH)


@pytest.fixture(scope="module")
def encoders():
    return CANEncoderCollection()


@pytest.fixture
def sim():
    return SimulatedBmsData()


def decode(db, encoders, sim, addr):
    """Encode everything, then decode one address back to signal values."""
    frames = encoders.encode_all(sim)
    assert addr in frames, f"0x{addr:03X} was not produced"
    return db.decode_message(addr, frames[addr])


# ---------------------------------------------------------------------------
# SimulatedBmsData itself
# ---------------------------------------------------------------------------

@pytest.mark.unit
def test_is_accepted_by_encoders(sim):
    """Encoders dispatch on isinstance(BmsFlightDataView) and reject anything else."""
    from collector.bms_flight_data import BmsFlightDataView
    assert isinstance(sim, BmsFlightDataView)


@pytest.mark.unit
def test_set_rejects_unknown_field(sim):
    """
    A silent shadow would read back fine here and be wrong against real BMS,
    so unknown names must raise rather than setattr onto the instance.
    """
    with pytest.raises(AttributeError):
        sim.set(definitely_not_a_bms_field=1)


@pytest.mark.unit
def test_set_and_read_round_trip(sim):
    sim.set(epuFuel=42.0, MainPower=2)
    assert sim.epuFuel == pytest.approx(42.0)
    assert sim.MainPower == 2


# ---------------------------------------------------------------------------
# Fuel - the x10 asymmetry
# ---------------------------------------------------------------------------

@pytest.mark.unit
def test_fuel_helper_applies_bms_x10_scaling(db, encoders, sim):
    """
    BMS reports fwd/aft as needle positions scaled by 10, and total in plain
    pounds. set_fuel() takes pounds for all three and applies that itself.
    Setting raw pounds directly produces needles reading a tenth of the total,
    which is exactly the bug this helper exists to prevent.
    """
    sim.set_fuel(2050.0, 2050.0, 4100.0)
    out = decode(db, encoders, sim, FUEL_QTY)
    assert out["FuelFwd"] == 2050
    assert out["FuelAft"] == 2050
    assert out["FuelTotal"] == 4100


@pytest.mark.unit
def test_fuel_clamps_to_tank_capacity(db, encoders, sim):
    sim.set_fuel(9999.0, 9999.0, 15000.0)
    out = decode(db, encoders, sim, FUEL_QTY)
    assert out["FuelFwd"] == 4100
    assert out["FuelAft"] == 4100


# ---------------------------------------------------------------------------
# EPU
# ---------------------------------------------------------------------------

@pytest.mark.unit
@pytest.mark.parametrize("pct", [0.0, 25.0, 50.0, 99.0, 100.0])
def test_epu_percent_round_trips(db, encoders, sim, pct):
    sim.set(epuFuel=pct)
    out = decode(db, encoders, sim, EPU_FUEL)
    assert out["EpuFuelPercent"] == pytest.approx(pct, abs=0.01)


# ---------------------------------------------------------------------------
# Hydraulic - including the MainPower gate
# ---------------------------------------------------------------------------

@pytest.mark.unit
def test_hydraulic_round_trips(db, encoders, sim):
    sim.set(MainPower=2, hydPressureA=3000.0, hydPressureB=2500.0)
    out = decode(db, encoders, sim, HYDRAULIC)
    assert out["HydPressureA"] == 3000
    assert out["HydPressureB"] == 2500


@pytest.mark.unit
def test_hydraulic_reads_zero_when_main_power_down(db, encoders, sim):
    """
    Real cockpit behaviour, added in ce107f6: with the main power switch down
    both needles fall to 0 regardless of what BMS reports for pressure.
    """
    sim.set(MainPower=0, hydPressureA=3000.0, hydPressureB=3000.0)
    out = decode(db, encoders, sim, HYDRAULIC)
    assert out["HydPressureA"] == 0
    assert out["HydPressureB"] == 0


@pytest.mark.unit
@pytest.mark.parametrize("power", [1, 2])
def test_hydraulic_indicates_on_batt_and_main(db, encoders, sim, power):
    """MainPower 1=BATT and 2=MAIN both count as powered; only 0 gates."""
    sim.set(MainPower=power, hydPressureA=3000.0, hydPressureB=3000.0)
    out = decode(db, encoders, sim, HYDRAULIC)
    assert out["HydPressureA"] == 3000


@pytest.mark.unit
def test_hydraulic_clamps_high(db, encoders, sim):
    sim.set(MainPower=2, hydPressureA=99999.0, hydPressureB=99999.0)
    out = decode(db, encoders, sim, HYDRAULIC)
    assert out["HydPressureA"] <= 4500


# ---------------------------------------------------------------------------
# Engine cluster
# ---------------------------------------------------------------------------

ENGINE = 0x501


@pytest.mark.unit
def test_engine_signals_round_trip(db, encoders, sim):
    """Units on the wire are physical: percent, and degrees C for FTIT."""
    sim.set(rpm=85.0, ftit=700.0, nozzlePos=40.0, oilPressure=70.0)
    out = decode(db, encoders, sim, ENGINE)
    assert out["Rpm"] == pytest.approx(85.0, abs=0.1)
    assert out["Ftit"] == pytest.approx(700.0, abs=1)
    assert out["NozzlePos"] == pytest.approx(40.0, abs=0.1)
    assert out["OilPressure"] == pytest.approx(70.0, abs=0.1)


@pytest.mark.unit
def test_engine_rpm_reaches_103_percent(db, encoders, sim):
    """
    BMS documents RPM as 0-103, not 0-100. Clamping at 100 would peg the
    needle just short of full scale at max AB and look like a calibration
    error on the gauge face.
    """
    sim.set(rpm=103.0)
    out = decode(db, encoders, sim, ENGINE)
    assert out["Rpm"] == pytest.approx(103.0, abs=0.1)


@pytest.mark.unit
@pytest.mark.parametrize(
    ("field", "signal", "high"),
    [("rpm", "Rpm", 103.0), ("ftit", "Ftit", 1200.0),
     ("nozzlePos", "NozzlePos", 100.0), ("oilPressure", "OilPressure", 100.0)],
)
def test_engine_values_are_clamped(db, encoders, sim, field, signal, high):
    """
    Out-of-range values must be clamped, not passed through. cantools raises
    on a signal outside its DBC range, which would take the whole collector
    down rather than pegging one needle.
    """
    sim.set(**{field: 99999.0})
    assert decode(db, encoders, sim, ENGINE)[signal] == pytest.approx(high, abs=1)

    sim.set(**{field: -500.0})
    assert decode(db, encoders, sim, ENGINE)[signal] == pytest.approx(0.0, abs=1)


@pytest.mark.unit
def test_engine_scenario_moves_nozzle_opposite_to_rpm(sim):
    """
    On the real jet the nozzle is OPEN at idle and closes as thrust comes up,
    so nozzle and RPM move in opposite directions through the mid range. A
    gauge wired backwards passes a simple ramp test but fails this.
    """
    seen = []
    for label, _hold in SCENARIOS["engine"][0](sim):
        if "RPM" in label and "NOZ" in label:
            seen.append((sim.rpm, sim.nozzlePos))

    idle = next(p for p in seen if 60 <= p[0] <= 75)
    mil = next(p for p in seen if p[0] >= 100)
    assert idle[1] > mil[1], (
        f"nozzle should be more open at idle ({idle}) than at MIL ({mil})"
    )


# ---------------------------------------------------------------------------
# Caution panel
# ---------------------------------------------------------------------------

@pytest.mark.unit
def test_caution_all_clear(db, encoders, sim):
    sim.set(lightBits=0, lightBits2=0, lightBits3=0)
    out = decode(db, encoders, sim, CAUTION)
    assert sum(out.values()) == 0


@pytest.mark.unit
def test_every_mapped_caution_light_sets_its_panel_bit(encoders, sim):
    """
    Each entry in LIGHT_BITS must light exactly the panel bit it claims.

    Only ~24 masks map to positions and they are spread across lightBits,
    lightBits2 and lightBits3 - which is why walking raw bit positions of a
    single field lights almost nothing and looks like a dead panel.
    """
    from collector.bms_caution_map import BMS_CAUTION_MASKS
    from collector.models.caution_panel import CautionPanelEncoder

    failures = []
    for lb in BMS_CAUTION_MASKS:
        bit = CautionPanelEncoder.PANEL_BITS[lb.name]
        sim.set(lightBits=0, lightBits2=0, lightBits3=0)
        sim.set(**{lb.source: lb.mask})
        raw = int.from_bytes(encoders.encode_all(sim)[CAUTION], "little")
        if not raw & (1 << bit):
            failures.append(f"{lb.name}: panel bit {bit} not set (raw=0x{raw:08X})")

    assert not failures, "mapped caution lights that did not light:\n" + "\n".join(failures)


@pytest.mark.unit
def test_every_caution_mask_exists_in_the_bms_header():
    """
    Cross-check every LIGHT_BITS mask against the enums in lib/FlightData.h,
    the authoritative BMS definition.

    The simulator cannot catch a wrong mask on its own, because it drives each
    light BY its mask - the lamp lights correctly even if that bit means
    something entirely different in BMS. Only a check against the header finds
    an invented or mistyped constant, which is how EEC ended up borrowing SEC's
    bit and lighting two lamps together.

    Asserts existence rather than naming: pairing "CABIN PRESS" with
    "CabinPress" automatically is too fuzzy to trust, but a mask that appears
    in no enum at all is unambiguously wrong.

    KNOWN LIMITATION - do not read more into a pass than it means. LightBits
    defines all 32 single-bit values, so ANY single bit is "valid" there and
    this cannot catch a mask that is real but attached to the wrong light. It
    catches invented constants, typos landing on an undefined value, and
    wrong-field mistakes where that value is unused in the target enum
    (lightBits3 has gaps; lightBits does not).

    Checking that a mask means the RIGHT light still needs a human against
    lib/FlightData.h. All 24 were eyeballed that way on 2026-08-31 and match.
    """
    import re

    from collector.bms_caution_map import BMS_CAUTION_MASKS

    header = pathlib.Path("lib/FlightData.h")
    if not header.exists():
        pytest.skip("copy FlightData.h from Falcon BMS into lib/ to run this check")
    src = header.read_text(encoding="utf-8", errors="replace")
    entry = re.compile(r"\s*([A-Za-z_][A-Za-z_0-9]*)\s*=\s*(0x[0-9A-Fa-f]+)")

    def enum_values(enum_name: str) -> dict[int, list[str]]:
        block = re.search(r"enum " + enum_name + r"\b(.*?)\};", src, re.S)
        found: dict[int, list[str]] = {}
        if block:
            for line in block.group(1).splitlines():
                m = entry.match(line)
                if m:
                    found.setdefault(int(m.group(2), 16), []).append(m.group(1))
        return found

    enums = {
        "lightBits": enum_values("LightBits"),
        "lightBits2": enum_values("LightBits2"),
        "lightBits3": enum_values("LightBits3"),
    }
    assert enums["lightBits"], "could not parse LightBits from lib/FlightData.h"

    unknown = [
        f"{lb.name}: {lb.source} 0x{lb.mask:X} matches no bit in that enum"
        for lb in BMS_CAUTION_MASKS
        if lb.mask not in enums[lb.source]
    ]
    assert not unknown, "caution masks with no BMS constant:\n" + "\n".join(unknown)


@pytest.mark.unit
def test_no_bms_condition_drives_two_lamps():
    """
    One BMS condition must not light two panel positions.

    This previously allowed a doubled SEC, on the assumption the panel carried
    two SEC lamps. It does not: row 2 is SEC and row 6 is EEC, and mapping EEC
    to the SEC condition made them light together. There is no EEC bit in BMS,
    so that position stays unmapped rather than borrowing another light's.
    """
    from collector.bms_caution_map import BMS_CAUTION_MASKS

    groups: dict[tuple[str, int], list[str]] = {}
    for lb in BMS_CAUTION_MASKS:
        groups.setdefault((lb.source, lb.mask), []).append(lb.name)

    shared = {f"{k[0]} 0x{k[1]:X}": v for k, v in groups.items() if len(v) > 1}
    assert not shared, f"one BMS condition driving several lamps: {shared}"


@pytest.mark.unit
def test_oxy_low_is_mapped():
    """
    OXY LOW is modelled by BMS (LightBits2 0x800000) and was documented as
    "not modeled" and left unmapped, so the lamp never lit outside TEST MODE.
    """
    from collector.bms_caution_map import BMS_CAUTION_MASKS

    names = {lb.name for lb in BMS_CAUTION_MASKS}
    assert "OXY LOW" in names


@pytest.mark.unit
def test_no_panel_bit_driven_by_two_entries():
    """The reverse of the above: one lamp must not be fed by two conditions."""
    from collector.bms_caution_map import BMS_CAUTION_MASKS
    from collector.models.caution_panel import CautionPanelEncoder

    by_bit: dict[int, list[str]] = {}
    for lb in BMS_CAUTION_MASKS:
        by_bit.setdefault(CautionPanelEncoder.PANEL_BITS[lb.name], []).append(lb.name)

    clashes = {b: n for b, n in by_bit.items() if len(n) > 1}
    assert not clashes, f"panel bits driven by more than one entry: {clashes}"


@pytest.mark.unit
def test_caution_led_scenario_covers_unmappable_positions(sim):
    """
    NUCLEAR (18) and EEC (21) have no BMS bit, so scen_caution can never light
    them and a dead LED there looks identical to correct behaviour. The direct
    LED scenario must reach every position including those and the blanks.
    """
    labels = [label for label, _hold in SCENARIOS["caution-leds"][0](sim)]
    joined = " ".join(labels)
    for needed in ("NUCLEAR", "EEC", "CABIN_PRESS", "OXY_LOW", "[blank]"):
        assert needed in joined, f"{needed} not exercised by caution-leds"

    bits = {int(label.split("panel bit")[1].split()[0])
            for label in labels if "panel bit" in label}
    assert bits == set(range(31)), f"missing panel bits: {set(range(31)) - bits}"


@pytest.mark.unit
def test_caution_all_bits_sets_test_mode(db, encoders, sim):
    """
    The panel enters TEST mode when more than 40 lightbits are active, which
    lights blanks and unmapped positions too.
    """
    sim.set(lightBits=0xFFFFFFFF, lightBits2=0xFFFFFFFF, lightBits3=0xFFFFFFFF)
    frames = encoders.encode_all(sim)
    raw = int.from_bytes(frames[CAUTION], "little")
    assert raw & (1 << 31), "TEST bit (31) should be set with all lightbits on"


# ---------------------------------------------------------------------------
# Lighting
# ---------------------------------------------------------------------------

@pytest.mark.unit
@pytest.mark.parametrize(("brt", "dim"), [(True, False), (False, True)])
def test_mal_ind_lts_frame_round_trips(db, brt, dim):
    """
    Caution LED brightness comes from the MAL & IND LTS switch in
    CNSL_RT_LIGHTING, which the light-air SWITCH panel normally sends - no
    encoder produces it. The simulator injects it directly so TEST MODE can be
    compared at BRT and DIM on the same lamps.
    """
    addr, payload = lighting_switch_frame(brt=brt, dim=dim)
    msg = db.get_message_by_name("CNSL_RT_LIGHTING")
    assert addr == msg.frame_id
    # Must satisfy the generated unpack's size check or the panel drops it.
    assert len(payload) >= msg.length
    out = db.decode_message(addr, payload)
    assert out["MAL_IND_LTS_BRT"] == int(brt)
    assert out["MAL_IND_LTS_DIM"] == int(dim)


@pytest.mark.unit
def test_caution_scenario_drives_both_brightness_levels(sim):
    """TEST MODE must be shown at both BRT and DIM, not just one."""
    labels = [label for label, _hold in SCENARIOS["caution"][0](sim)]
    joined = " ".join(labels)
    assert "TEST MODE at BRT" in joined
    assert "TEST MODE at DIM" in joined
    assert labels[-1].endswith("all clear"), "scenario must leave the panel dark"


@pytest.mark.unit
@pytest.mark.parametrize("level", [0, 1, 2])
def test_lighting_levels_encode(db, encoders, sim, level):
    sim.set(instrLight=level)
    out = decode(db, encoders, sim, LIGHTING)
    assert len(out) >= 1


@pytest.mark.unit
def test_lighting_scenario_pulses_and_restores(sim):
    """
    The pulse is the visual check for a dead backlight - a panel that stays
    dark while its neighbours blink is the one to look at. It must also leave
    the backlight ON, or every scenario that follows runs in the dark.
    """
    labels = [label for label, _hold in SCENARIOS["lighting"][0](sim)]
    pulses = [x for x in labels if "pulse" in x]
    assert len(pulses) >= 4, "expected several pulse steps"
    assert "OFF" in " ".join(pulses) and "BRT" in " ".join(pulses), "pulse should toggle"
    assert "restored" in labels[-1], f"lighting must end lit, ended with {labels[-1]!r}"
    assert sim.instrLight == 2


# ---------------------------------------------------------------------------
# PFL
# ---------------------------------------------------------------------------

@pytest.mark.unit
def test_pfl_text_reaches_the_wire(encoders, sim):
    """First 8 characters of line 1 land in PFL_LINE1_TEXT1 as raw ASCII."""
    sim.set_pfl(["AV      RWR        DEGR"])
    frames = encoders.encode_all(sim)
    assert PFL_LINE1_TEXT1 in frames
    assert frames[PFL_LINE1_TEXT1][:2] == b"AV"


@pytest.mark.unit
def test_pfl_blank_is_spaces_not_nulls(encoders, sim):
    """
    The display fills its buffer with spaces; nulls would render as garbage.
    """
    sim.set_pfl([])
    frames = encoders.encode_all(sim)
    assert frames[PFL_LINE1_TEXT1][:8] == b" " * 8


@pytest.mark.unit
def test_pfl_produces_all_twenty_messages(encoders, sim):
    sim.set_pfl(["L1", "L2", "L3", "L4", "L5"])
    frames = encoders.encode_all(sim)
    pfl_addrs = [a for a in frames if 0x620 <= a <= 0x633]
    assert len(pfl_addrs) == 20


@pytest.mark.unit
def test_pfl_overlong_line_is_truncated_not_an_error(sim):
    sim.set_pfl(["X" * 200])
    assert sim.PFLLines[0][:4] == b"XXXX"


# ---------------------------------------------------------------------------
# Scenarios
# ---------------------------------------------------------------------------

@pytest.mark.unit
@pytest.mark.parametrize("name", sorted(SCENARIOS))
def test_scenario_runs_and_encodes_every_step(encoders, sim, name):
    """
    Every step of every scenario must encode cleanly. This is what stops a
    scenario from failing halfway through a bring-up session on the bench.
    """
    fn, _desc = SCENARIOS[name]
    steps = 0
    for label, hold in fn(sim):
        assert isinstance(label, str) and label
        assert hold >= 0
        frames = encoders.encode_all(sim)
        assert frames, f"{name}: step {label!r} produced no CAN frames"
        steps += 1
    assert steps > 0


@pytest.mark.unit
def test_all_scenario_covers_every_named_scenario():
    """
    'all' should not quietly skip a scenario someone added. Deliberate
    omissions must be listed in ALL_EXCLUDED so the choice is recorded rather
    than being indistinguishable from an oversight.
    """
    forgotten = set(SCENARIOS) - set(ALL_ORDER) - ALL_EXCLUDED
    assert not forgotten, (
        f"scenario(s) {sorted(forgotten)} are in SCENARIOS but neither in "
        "ALL_ORDER nor declared in ALL_EXCLUDED"
    )
    assert not (set(ALL_ORDER) & ALL_EXCLUDED), "a scenario is both included and excluded"
    assert set(ALL_ORDER) <= set(SCENARIOS), "ALL_ORDER names a scenario that does not exist"


@pytest.mark.unit
def test_all_scenario_runs_end_to_end(encoders, sim):
    steps = sum(1 for _ in scen_all(sim))
    assert steps > 50


@pytest.mark.unit
def test_every_known_address_is_produced(encoders, sim):
    """
    The full set of addresses the pit expects. If an encoder is dropped from
    ENCODER_CLASSES this fails loudly instead of a panel just going quiet.
    """
    sim.set(MainPower=2, instrLight=2, epuFuel=50.0,
            hydPressureA=3000.0, hydPressureB=3000.0,
            lightBits=0, lightBits2=0, lightBits3=0)
    sim.set_fuel(2000.0, 2000.0, 4000.0)
    sim.set_pfl(["TEST"])
    frames = encoders.encode_all(sim)

    expected = {FUEL_QTY, EPU_FUEL, HYDRAULIC, CAUTION, LIGHTING}
    expected |= set(range(0x620, 0x634))       # 20 PFL messages
    missing = expected - set(frames)
    assert not missing, f"missing CAN addresses: {sorted(hex(a) for a in missing)}"
