"""
Viper Pit Simulator - drive the pit without Falcon BMS running.

Stands in for collector/main.py as a data source. It builds the same
SimulatedBmsData that the real encoders expect, runs it through the same
CANEncoderCollection, and writes the same serial JSON to the master - so the
whole path downstream of BMS is exercised for real:

    simulator -> encoders -> DBC -> serial -> master -> CAN -> panels

Why a fake FlightData rather than hand-built CAN frames: every encoder does
`isinstance(sim_data, BmsFlightDataView)` and refuses anything else. Feeding
frames directly would bypass the encoders, which are exactly the layer worth
testing. SimulatedBmsData subclasses the real view with local ctypes structs
instead of shared memory, so encoders run unmodified.

Usage:
    uv run collector/simulator.py --list
    uv run collector/simulator.py -p COM4 -s sweep
    uv run collector/simulator.py -p COM4 -s all
    uv run collector/simulator.py -p None -s idle      # dry run, no serial

Scenarios are deliberately slow enough to watch a needle move.
"""

import argparse
import ctypes
import json
import sys
import time
from collections.abc import Iterator

import serial

from collector.bms_flight_data import BmsFlightData, BmsFlightData2, BmsFlightDataView
from collector.models import CANEncoderCollection


class SimulatedBmsData(BmsFlightDataView):
    """
    A BmsFlightDataView backed by local memory instead of BMS shared memory.

    Deliberately does NOT call super().__init__() - that wants shared memory
    handles. isinstance() checks in the encoders still pass because this is a
    real subclass.
    """

    def __init__(self) -> None:
        # Set via __dict__ to stay clear of the inherited __getattr__, which
        # consults self._struct and would recurse if it were not set yet.
        self.__dict__["_shm"] = None
        self.__dict__["_shm2"] = None
        self.__dict__["_struct"] = BmsFlightData()
        self.__dict__["_struct2"] = BmsFlightData2()
        self.__dict__["_size"] = ctypes.sizeof(BmsFlightData)
        self.__dict__["_size2"] = ctypes.sizeof(BmsFlightData2)

    def refresh(self) -> None:
        """No shared memory to copy from - values are set directly."""

    def __enter__(self) -> "SimulatedBmsData":
        return self

    def __exit__(self, *_: object) -> None:
        pass

    def set(self, **fields: object) -> None:
        """
        Set one or more FlightData fields by name.

        Writes into whichever struct owns the field, mirroring how
        __getattr__ reads it. Raises on unknown names rather than silently
        creating an attribute that shadows the struct - a silent shadow would
        read back correctly here and be wrong against real BMS.
        """
        for name, value in fields.items():
            if hasattr(type(self.__dict__["_struct"]), name):
                setattr(self.__dict__["_struct"], name, value)
            elif hasattr(type(self.__dict__["_struct2"]), name):
                setattr(self.__dict__["_struct2"], name, value)
            else:
                raise AttributeError(f"No BMS field named {name!r} in FlightData or FlightData2")

    def set_fuel(self, fwd_lb: float, aft_lb: float, total_lb: float) -> None:
        """
        Set fuel in POUNDS, applying BMS's own scaling.

        BMS is inconsistent here and it is easy to get wrong: `fwd` and `aft`
        are gauge needle positions scaled by 10, while `total` is plain pounds.
        FuelTotalizerEncoder divides fwd/aft by 10 and passes total straight
        through - so a scenario setting raw pounds for all three produces
        needles reading a tenth of what the totalizer display says.
        """
        self.set(fwd=fwd_lb * 10.0, aft=aft_lb * 10.0, total=total_lb)

    def set_pfl(self, lines: list[str]) -> None:
        """
        Fill the PFL text block, padded/truncated to the real geometry.

        PFLLines is char[5][26] and lives in the primary FlightData struct,
        not FlightData2 - so find it rather than assuming, the way set() does.
        """
        for key in ("_struct", "_struct2"):
            struct = self.__dict__[key]
            if hasattr(type(struct), "PFLLines"):
                pfl = struct.PFLLines
                break
        else:
            raise AttributeError("No PFLLines field in FlightData or FlightData2")

        width = ctypes.sizeof(pfl[0])
        for r in range(len(pfl)):
            text = lines[r] if r < len(lines) else ""
            # .value writes through the nested array; plain slice assignment
            # raises "expected c_char_Array_26 instance". Leave a byte for the
            # null terminator BMS would include.
            pfl[r].value = text.ljust(width - 1)[: width - 1].encode("ascii", "replace")


# ---------------------------------------------------------------------------
# Raw frame injection
#
# A few things worth testing are not produced by any encoder because they
# normally originate on the CAN bus itself rather than from BMS. Caution panel
# LED brightness is one: it comes from the MAL & IND LTS switch in
# CNSL_RT_LIGHTING (0x012), which the light-air SWITCH panel broadcasts.
#
# The master is a dumb proxy - it forwards whatever addresses the collector
# hands it - so the simulator can emit those frames directly.
#
# Caveat: the real switch panel keeps broadcasting its own 0x012 (on change,
# plus a full state every 5s), so both frames are on the bus and the last one
# received wins. The simulator re-sends every 200ms during a hold, so it
# dominates, but expect an occasional flick back to the physical switch
# position.
# ---------------------------------------------------------------------------

_extra_frames: dict[int, bytes] = {}


def set_raw_frame(addr: int, data: bytes) -> None:
    _extra_frames[addr] = data


def clear_raw_frames() -> None:
    _extra_frames.clear()


def lighting_switch_frame(brt: bool = False, dim: bool = False) -> tuple[int, bytes]:
    """
    Build a CNSL_RT_LIGHTING frame with only the MAL & IND LTS bits set.

    Built through cantools from the DBC rather than hand-packing bits, so it
    stays correct if the signal layout moves.
    """
    from collector.models import db

    msg = db.get_message_by_name("CNSL_RT_LIGHTING")
    signals = {s.name: 0 for s in msg.signals}
    signals["MAL_IND_LTS_BRT"] = 1 if brt else 0
    signals["MAL_IND_LTS_DIM"] = 1 if dim else 0
    return msg.frame_id, msg.encode(signals)


# ---------------------------------------------------------------------------
# Scenarios
#
# Each is a generator yielding (label, hold_seconds) after mutating `d`.
# Keeping them generators means the driver owns timing, serial and printing.
# ---------------------------------------------------------------------------

Scenario = Iterator[tuple[str, float]]


def scen_idle(d: SimulatedBmsData) -> Scenario:
    """Realistic values for a jet sitting on the ramp, engine running."""
    d.set(MainPower=2, epuFuel=99.0, hydPressureA=3000.0, hydPressureB=3000.0,
          lightBits=0, lightBits2=0, lightBits3=0, instrLight=2)
    d.set_fuel(1934.0, 2723.0, 5800.0)
    d.set_pfl([])
    yield "idle: 3000 PSI, 5800 lb, EPU 99%, no cautions", 5.0


def scen_fuel(d: SimulatedBmsData) -> Scenario:
    """Fuel totalizer across its range, both needles."""
    d.set(MainPower=2, instrLight=2)
    for pct in (0, 25, 50, 75, 100, 50, 0):
        fwd = 4100.0 * pct / 100.0
        aft = 4100.0 * pct / 100.0
        d.set_fuel(fwd, aft, fwd + aft)
        yield f"fuel {pct:3d}%  fwd={fwd:.0f} aft={aft:.0f} total={fwd + aft:.0f}", 2.0


def scen_epu(d: SimulatedBmsData) -> Scenario:
    """EPU fuel gauge 0-100%. Calibrated to 776 steps on the real gauge."""
    d.set(MainPower=2, instrLight=2)
    for pct in (0, 10, 25, 50, 75, 90, 100, 50, 0):
        d.set(epuFuel=float(pct))
        yield f"EPU {pct:3d}%", 2.0


def scen_hydraulic(d: SimulatedBmsData) -> Scenario:
    """
    Hydraulic A/B across their range, then the MainPower gate.

    Needle A is calibrated (4000 PSI at 901 steps); B is not yet, so B will
    read wrong until its replacement needle is fitted and measured.
    """
    d.set(MainPower=2, instrLight=2)
    for psi in (0, 1000, 2000, 3000, 4000, 3000, 0):
        d.set(hydPressureA=float(psi), hydPressureB=float(psi))
        yield f"hydraulic A=B={psi} PSI", 2.0

    # The gate added in ce107f6: both needles must read 0 with main power down,
    # regardless of what BMS reports for pressure.
    d.set(hydPressureA=3000.0, hydPressureB=3000.0, MainPower=0)
    yield "MainPower DOWN - both needles must fall to 0 despite 3000 PSI", 4.0
    d.set(MainPower=2)
    yield "MainPower MAIN - both needles must return to 3000", 4.0


def scen_engine(d: SimulatedBmsData) -> Scenario:
    """
    The four engine gauges: RPM, FTIT, nozzle position, oil pressure.

    Values follow a realistic start-and-throttle sequence rather than a bare
    ramp, because the four are correlated on the real jet and a face that
    looks right at idle can still be wrong at military power. FTIT lags RPM
    on spool-up, and the nozzle opens at idle and closes as thrust comes up -
    a nozzle that moves the same direction as RPM is wired backwards.

    Units on the wire are physical: percent for RPM/nozzle/oil, degrees C for
    FTIT. Turning those into steps is the panel firmware's job, and for FTIT
    that means a nonlinear curve - the real dial is compressed low and
    expanded through the operating band.
    """
    d.set(MainPower=2, instrLight=2)

    # (label, rpm %, ftit degC, nozzle % open, oil %)
    points = [
        ("engine OFF",            0.0,    0.0, 100.0,  0.0),
        ("JFS spool-up",         20.0,  200.0, 100.0, 15.0),
        ("light-off",            45.0,  480.0,  95.0, 35.0),
        ("IDLE",                 68.0,  590.0,  80.0, 55.0),
        ("cruise",               85.0,  700.0,  40.0, 70.0),
        ("MIL power",           100.0,  900.0,  10.0, 85.0),
        ("MAX AB",              103.0, 1050.0, 100.0, 90.0),
        ("throttle back",        85.0,  760.0,  45.0, 72.0),
        ("IDLE",                 68.0,  600.0,  80.0, 55.0),
        ("shutdown",              0.0,  250.0, 100.0,  0.0),
    ]
    for label, rpm, ftit, noz, oil in points:
        d.set(rpm=rpm, ftit=ftit, nozzlePos=noz, oilPressure=oil)
        yield (f"{label:<16} RPM {rpm:5.1f}%  FTIT {ftit:6.0f}C  "
               f"NOZ {noz:5.1f}%  OIL {oil:4.1f}%"), 2.5

    # Each gauge alone, so a needle that never moves is attributable.
    for name, field, lo, hi in (("RPM", "rpm", 0.0, 103.0),
                                ("FTIT", "ftit", 0.0, 1200.0),
                                ("NOZZLE", "nozzlePos", 0.0, 100.0),
                                ("OIL", "oilPressure", 0.0, 100.0)):
        d.set(rpm=0.0, ftit=0.0, nozzlePos=0.0, oilPressure=0.0)
        for frac in (0.0, 0.5, 1.0, 0.5, 0.0):
            d.set(**{field: lo + (hi - lo) * frac})
            yield f"{name} only: {lo + (hi - lo) * frac:.0f}", 1.2

    d.set(rpm=0.0, ftit=0.0, nozzlePos=0.0, oilPressure=0.0)
    yield "engine: all zero", 1.5


def scen_caution(d: SimulatedBmsData) -> Scenario:
    """
    Light each MAPPED caution in turn, by name, then all of them, then TEST.

    Driven from BMS_CAUTION_MASKS rather than by walking raw bit positions.
    Only ~24 specific masks map to panel positions and they are spread across
    lightBits / lightBits2 / lightBits3, so stepping bit 0..31 of one field
    mostly sets bits that map to nothing - the panel correctly showed almost
    nothing, which looked like the panel was broken.

    Reading the table means a light added or remapped is exercised here
    automatically. The panel bit comes from the encoder, which owns panel
    geometry; the mask comes from the BMS map, which owns simulator specifics.
    """
    from collector.bms_caution_map import BMS_CAUTION_MASKS
    from collector.models.caution_panel import CautionPanelEncoder

    d.set(MainPower=2, instrLight=2)

    def clear() -> None:
        d.set(lightBits=0, lightBits2=0, lightBits3=0)

    # Group by (field, mask): in principle one condition could drive several
    # lamps. Nothing does now - EEC used to share SEC's bit and lit both
    # together, which was a bug - but the grouping stays so that if it ever
    # happens again the label says so rather than looking like a fault.
    groups: dict[tuple[str, int], list] = {}
    for lb in BMS_CAUTION_MASKS:
        groups.setdefault((lb.source, lb.mask), []).append(lb)

    for (source, mask), lbs in groups.items():
        clear()
        d.set(**{source: mask})
        bits = ", ".join(str(CautionPanelEncoder.PANEL_BITS[x.name]) for x in lbs)
        name = lbs[0].name
        extra = f"  <- {len(lbs)} lamps from one condition" if len(lbs) > 1 else ""
        yield f"caution: {name}  (panel bit {bits}, {source} 0x{mask:X}){extra}", 1.0

    # Every mapped light at once, by OR-ing each field's masks together.
    clear()
    combined: dict[str, int] = {}
    for lb in BMS_CAUTION_MASKS:
        combined[lb.source] = combined.get(lb.source, 0) | lb.mask
    d.set(**combined)
    yield f"caution: all {len(BMS_CAUTION_MASKS)} mapped lights on", 4.0

    # TEST mode needs more than 40 lightbits active across the three fields,
    # which lights blanks and unmapped positions too - including NUCLEAR and
    # EEC, which have no BMS bit and can only be seen this way.
    d.set(lightBits=0xFFFFFFFF, lightBits2=0xFFFFFFFF, lightBits3=0xFFFFFFFF)
    yield "caution: TEST MODE - every position including blanks", 3.0

    # Drive both MAL & IND LTS levels while everything is lit, so BRT and DIM
    # are compared on the same lamps. A position that looks fine at BRT but
    # dead at DIM is a different fault from one that never lights at all.
    for level in ("BRT", "DIM", "BRT", "DIM"):
        addr, payload = lighting_switch_frame(brt=(level == "BRT"), dim=(level == "DIM"))
        set_raw_frame(addr, payload)
        yield f"caution: TEST MODE at {level} (0x{addr:03X} MAL & IND LTS)", 3.0

    clear_raw_frames()
    clear()
    yield "caution: all clear", 2.0


def scen_caution_leds(d: SimulatedBmsData) -> Scenario:
    """
    Light each caution PANEL BIT directly, bypassing the BMS mapping.

    scen_caution answers "does the BMS mapping work". This answers the
    different question "does the lamp work", by injecting a CAUTION_PANEL
    frame with a single bit set rather than going through lightBits.

    That matters because some positions cannot be reached any other way:
    NUCLEAR (18) and EEC (21) have no BMS bit at all, so outside TEST MODE
    they never light, and a dead LED there is indistinguishable from correct
    behaviour. Blanks (22, 26, 27, 29, 30) are included for the same reason -
    they have no legend but they do have LEDs.

    If a bit lights here but not in scen_caution, the lamp is fine and the
    mapping is wrong. If it fails here too, it is the LED or the wiring.
    """
    from collector.models import db

    msg = db.get_message_by_name("CAUTION_PANEL")
    names = {s.start: s.name for s in msg.signals}

    d.set(MainPower=2, instrLight=2, lightBits=0, lightBits2=0, lightBits3=0)

    for bit in range(31):          # 31 is TEST_MODE, handled separately
        label = names.get(bit, "[blank]")
        set_raw_frame(msg.frame_id, (1 << bit).to_bytes(msg.length, "little"))
        yield f"LED test: panel bit {bit:2d}  {label}", 1.2

    clear_raw_frames()
    d.set(lightBits=0, lightBits2=0, lightBits3=0)
    yield "LED test: all clear", 2.0


def scen_lighting(d: SimulatedBmsData) -> Scenario:
    """
    Backlight levels, then a pulse.

    instrLight drives the LIGHTING message at 0x700, which IndicatorReceiver
    handles on every panel with no panel-specific code. The pulse at the end
    makes a dead backlight obvious: a panel that stays dark while its
    neighbours blink is the one to look at.
    """
    for level, name in ((0, "OFF"), (1, "DIM"), (2, "BRT")):
        d.set(instrLight=level)
        yield f"backlight {name} ({level})", 3.0

    for i in range(6):
        d.set(instrLight=0 if i % 2 else 2)
        yield f"backlight pulse {'OFF' if i % 2 else 'BRT'}", 0.6

    d.set(instrLight=2)
    yield "backlight BRT (restored)", 1.0


def scen_pfl(d: SimulatedBmsData) -> Scenario:
    """PFL display text, including the progressive-update edge cases."""
    d.set(MainPower=2, instrLight=2)
    blocks = [
        ([], "blank"),
        (["AV      RWR        DEGR"], "one line"),
        (["AV      RWR        DEGR",
          "FLCS    RUDDER     FAIL"], "two lines"),
        (["LINE1 0123456789ABCDEF12",
          "LINE2 0123456789ABCDEF12",
          "LINE3 0123456789ABCDEF12",
          "LINE4 0123456789ABCDEF12",
          "LINE5 0123456789ABCDEF12"], "all 5 lines, full width"),
        ([], "cleared"),
    ]
    for lines, label in blocks:
        d.set_pfl(lines)
        yield f"PFL: {label}", 3.0


def scen_sweep(d: SimulatedBmsData) -> Scenario:
    """
    Every analog gauge swept together, continuously.

    This is the one to run while calibrating or checking a needle - it walks
    the whole range in both directions so lost steps show up as a needle that
    fails to return to its mark.
    """
    d.set(MainPower=2, instrLight=2)
    steps = list(range(0, 101, 10)) + list(range(90, -1, -10))
    for pct in steps:
        f = pct / 100.0
        d.set_fuel(4100.0 * f, 4100.0 * f, 8200.0 * f)
        d.set(epuFuel=100.0 * f,
              hydPressureA=4000.0 * f, hydPressureB=4000.0 * f)
        yield f"sweep {pct:3d}%", 0.8


SCENARIOS = {
    "idle":      (scen_idle,      "Static ramp values - a jet sitting there"),
    "sweep":     (scen_sweep,     "All analog gauges swept up and back, repeatedly"),
    "fuel":      (scen_fuel,      "Fuel totalizer fwd/aft across range"),
    "epu":       (scen_epu,       "EPU fuel gauge 0-100%"),
    "hydraulic": (scen_hydraulic, "Hydraulic A/B, plus the MainPower=0 gate"),
    "engine":    (scen_engine,    "Engine cluster: RPM, FTIT, nozzle, oil"),
    "caution":   (scen_caution,   "Walk every mapped caution light, all-on, TEST at BRT/DIM"),
    "caution-leds": (scen_caution_leds,
                     "Light each panel bit DIRECTLY - tests lamps, not BMS mapping"),
    "lighting":  (scen_lighting,  "Backlight OFF / DIM / BRT"),
    "pfl":       (scen_pfl,       "PFL display text patterns"),
}

# Order for the 'all' run. Lighting first so the panels are lit for everything
# that follows; caution last because it is the longest.
ALL_ORDER = ["lighting", "idle", "fuel", "epu", "hydraulic", "engine", "pfl", "caution"]

# Deliberately NOT part of 'all'. 'sweep' drives every analog gauge
# continuously and is meant to be run on its own with --loop while calibrating
# or checking a needle; folding it into 'all' would just repeat fuel/epu/
# hydraulic more slowly. Named explicitly so a genuinely forgotten scenario
# still fails test_all_scenario_covers_every_named_scenario.
ALL_EXCLUDED = {"sweep", "caution-leds"}
# caution-leds bypasses the BMS mapping to test lamps directly. It is a
# diagnostic for a suspected dead LED, not a check of normal behaviour, and
# would duplicate the caution walk in a full run.


def scen_all(d: SimulatedBmsData) -> Scenario:
    """Everything we know how to test, in turn."""
    for name in ALL_ORDER:
        fn, _desc = SCENARIOS[name]
        yield f"===== {name} =====", 1.0
        yield from fn(d)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-p", "--port", default="COM4",
                    help='Serial port of the ESP32 master (default COM4). "None" for a dry run.')
    ap.add_argument("-b", "--baud", type=int, default=921600)
    ap.add_argument("-s", "--scenario", default="all",
                    help="Scenario name, or 'all' (default). See --list.")
    ap.add_argument("--list", action="store_true", help="List scenarios and exit")
    ap.add_argument("--loop", action="store_true", help="Repeat the scenario until interrupted")
    ap.add_argument("--speed", type=float, default=1.0,
                    help="Time multiplier; 0.5 runs twice as fast (default 1.0)")
    ap.add_argument("--no-pulse", action="store_true",
                    help="Do not pulse panel backlights during the run. Pulsing is on "
                         "by default so a panel with a dead backlight stands out.")
    args = ap.parse_args()

    if args.list:
        print("Scenarios:")
        for name, (_fn, desc) in SCENARIOS.items():
            print(f"  {name:<10} {desc}")
        print(f"  {'all':<10} Every scenario in turn: {', '.join(ALL_ORDER)}")
        return 0

    if args.scenario != "all" and args.scenario not in SCENARIOS:
        print(f"Unknown scenario {args.scenario!r}. Use --list.", file=sys.stderr)
        return 2

    print("Viper Pit Simulator - no BMS required")
    print(f"Serial: {args.port} @ {args.baud}")
    encoders = CANEncoderCollection()

    ser = None
    if args.port != "None":
        try:
            # DTR/RTS deasserted before open - see collector/main.py. Leaving
            # them asserted holds the ESP32 master in reset for as long as the
            # port is open, which presents as the master having crashed.
            ser = serial.Serial()
            ser.port = args.port
            ser.baudrate = args.baud
            ser.timeout = 1
            ser.dtr = False
            ser.rts = False
            ser.open()
        except serial.serialutil.SerialException as e:
            print(f"Could not open {args.port}: {e}", file=sys.stderr)
            print("Tip: the master moves COM ports; check 'uv run pio device list'.",
                  file=sys.stderr)
            return 1
    else:
        print("Dry run - encoding only, nothing written to serial")

    data = SimulatedBmsData()

    def send() -> None:
        # Always send everything. The real collector sends only changes plus a
        # periodic sync, but a test tool should be unambiguous about what the
        # panels were told.
        frames = encoders.encode_all(data)
        frames.update(_extra_frames)   # scenario-injected raw frames
        if not frames:
            return
        msg = {
            "type": "can_data",
            "timestamp": int(time.time() * 1000),
            "data": {f"0x{addr:X}": v.hex() if isinstance(v, bytes) else v
                     for addr, v in frames.items()},
        }
        if ser:
            ser.write((json.dumps(msg) + "\n").encode("utf-8"))
            ser.flush()

    # Pulsing the backlight through every scenario makes a dead panel obvious:
    # one that stays dark while its neighbours blink is the one to look at.
    # Suspended during the lighting scenario, which sets instrLight itself and
    # would otherwise be fighting us.
    pulse_enabled = not args.no_pulse
    in_lighting = args.scenario == "lighting"
    pulse_phase = 0

    try:
        while True:
            gen = scen_all(data) if args.scenario == "all" else SCENARIOS[args.scenario][0](data)
            for label, hold in gen:
                print(f"  {label}")

                # scen_all announces each section with a "===== name =====" marker.
                if label.startswith("====="):
                    in_lighting = "lighting" in label

                pulsing = pulse_enabled and not in_lighting
                if pulsing:
                    data.set(instrLight=2)
                send()

                # Re-send during the hold so a panel that reboots or joins late
                # picks the state up rather than showing stale values.
                deadline = time.time() + hold * args.speed
                while time.time() < deadline:
                    time.sleep(0.2)
                    if pulsing:
                        pulse_phase += 1
                        # ~0.6s per half cycle at the 0.2s re-send interval
                        data.set(instrLight=2 if (pulse_phase // 3) % 2 == 0 else 0)
                    send()
            if not args.loop:
                break
    except KeyboardInterrupt:
        print("\nStopped.")
    finally:
        if ser:
            ser.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
