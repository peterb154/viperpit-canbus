"""
The interface encoders consume, independent of which simulator is running.

WHY THIS EXISTS

Every encoder used to do `isinstance(sim_data, BmsFlightDataView)` and raise
NotImplementedError otherwise, reading BMS struct fields directly by their C++
names - `sim_data.lightBits2`, `sim_data.epuFuel`. That put BMS knowledge in
seven places and meant a second simulator could only be supported by adding a
second branch to every encoder.

Everything below the DBC is already simulator-agnostic: the CAN frames, the
master, the panels, the gauge calibration. This makes the collector agnostic
too, so supporting DCS means writing ONE adapter rather than touching seven
encoders. The gauges should never know what is driving them.

TWO RULES FOR ANYTHING ADDED HERE

1. Engineering units, not needle positions. PSI, percent, degrees C, pounds.
   Each panel owns its own face calibration, so putting normalised needle
   fractions on the wire would tie the protocol to one gauge face. It also
   matters for DCS, which exports most cockpit values as 0.0-1.0 arguments -
   converting those back to real units is the adapter's job, not the panel's.

2. Simulator quirks stay behind the interface. BMS scales fuel by 10 on some
   fields and not others, and packs caution lights into three bitfields with
   its own masks. None of that is visible here - `fuel_fwd_lb` is pounds, and
   `caution_lights` is a set of names.
"""

from abc import ABC, abstractmethod


class SimulatorData(ABC):
    """
    What a simulator must provide to drive the pit.

    Implementations:
      - BmsFlightDataView   - Falcon BMS shared memory
      - SimulatedBmsData    - the test/bench simulator (subclasses the above)
      - DcsData             - future, via the DCS-BIOS UDP export stream
    """

    # --- Fuel (pounds) ------------------------------------------------------

    @property
    @abstractmethod
    def fuel_fwd_lb(self) -> float:
        """Forward tank, POUNDS. BMS reports this scaled by 10; that is the
        adapter's problem, not the encoder's."""

    @property
    @abstractmethod
    def fuel_aft_lb(self) -> float:
        """Aft tank, pounds."""

    @property
    @abstractmethod
    def fuel_total_lb(self) -> float:
        """Total fuel, pounds. Includes external tanks, so it is NOT simply
        fwd + aft."""

    # --- EPU ----------------------------------------------------------------

    @property
    @abstractmethod
    def epu_fuel_pct(self) -> float:
        """EPU fuel remaining, 0-100 percent."""

    # --- Hydraulic ----------------------------------------------------------

    @property
    @abstractmethod
    def hyd_pressure_a_psi(self) -> float:
        """System A hydraulic pressure, PSI. ~3000 nominal."""

    @property
    @abstractmethod
    def hyd_pressure_b_psi(self) -> float:
        """System B hydraulic pressure, PSI."""

    @property
    @abstractmethod
    def main_power(self) -> int:
        """Main power switch: 0=OFF (down), 1=BATT, 2=MAIN PWR.

        Gauges gate on this - the hydraulic needles must read 0 with the
        switch down regardless of what the sim reports for pressure."""

    # --- Engine -------------------------------------------------------------

    @property
    @abstractmethod
    def engine_rpm_pct(self) -> float:
        """Engine RPM, percent. Reaches 103, not 100."""

    @property
    @abstractmethod
    def engine_ftit_c(self) -> float:
        """Forward Turbine Inlet Temp, DEGREES C - not a needle fraction. The
        real FTIT dial is nonlinear; that curve belongs in the panel."""

    @property
    @abstractmethod
    def engine_nozzle_pct(self) -> float:
        """Nozzle open, percent. Open at idle, closing as thrust comes up."""

    @property
    @abstractmethod
    def engine_oil_pressure_pct(self) -> float:
        """Oil pressure, PERCENT - despite the real gauge being marked psi."""

    # --- Caution panel ------------------------------------------------------

    @property
    @abstractmethod
    def caution_lights(self) -> frozenset[str]:
        """Names of the caution lights currently lit, e.g. {"FWD FUEL LOW"}.

        Names, not bits. BMS packs these into three bitfields with its own
        masks and DCS exposes them entirely differently, so decoding is the
        adapter's job. The encoder only needs to know which lamps are on, and
        owns the name -> panel position mapping, which is panel geometry
        rather than simulator data.

        Names must match CautionPanelEncoder.PANEL_BITS."""

    @property
    @abstractmethod
    def caution_test_mode(self) -> bool:
        """MAL & IND LTS test is active - light every position, blanks too.

        How this is detected is simulator-specific: BMS has no explicit flag,
        so its adapter infers it from an implausible number of active
        lightbits."""

    # --- Lighting -----------------------------------------------------------

    @property
    @abstractmethod
    def instrument_light(self) -> int:
        """Panel backlight: 0=OFF, 1=DIM, 2=BRT."""

    # --- Displays -----------------------------------------------------------

    @property
    @abstractmethod
    def pfl_lines(self) -> list[str]:
        """PFL fault text, 5 lines. Padding and truncation to the display's
        24 columns is the encoder's job."""
