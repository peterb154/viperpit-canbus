"""
Fuel Totalizer CAN encoder.

CAN Address: 0x415 (FUEL_QTY) - from DBC
Format: 6 bytes (3x uint16, little-endian) - from DBC

Controls a BKA30D-R5C (VID28-05) dual-shaft stepper gauge displaying forward and aft fuel tank levels.
"""

from typing import TYPE_CHECKING

from .base import CANEncoder

if TYPE_CHECKING:
    from .simulator_data import SimulatorData


class FuelTotalizerEncoder(CANEncoder):
    """
    Fuel totalizer encoder.

    DBC Message: FUEL_QTY
    Signals:
    - FuelFwd: Forward tank (0-4100 lbs)
    - FuelAft: Aft tank (0-4100 lbs)
    - FuelTotal: Total fuel (0-15000 lbs)

    Multi-Simulator Support:
    - BMS: fwd/aft scaled 10x, total is actual lbs
    - DCS: (future) direct lbs values
    """

    DBC_MESSAGE_NAME = "FUEL_QTY"

    def extract_signals(self, sim_data: "SimulatorData") -> dict:
        """Extract fuel quantities in pounds, clamped to tank capacity.

        The interface hands us pounds already - BMS scales fwd/aft by 10 and
        total by 1, and that asymmetry is handled in its adapter.
        """
        fwd = int(max(0, min(4100, sim_data.fuel_fwd_lb)))
        aft = int(max(0, min(4100, sim_data.fuel_aft_lb)))
        total = int(max(0, min(15000, sim_data.fuel_total_lb)))
        return {"FuelFwd": fwd, "FuelAft": aft, "FuelTotal": total}
