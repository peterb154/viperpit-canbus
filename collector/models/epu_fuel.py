"""
EPU Fuel CAN encoder.

CAN Address: 0x413 (EPU_FUEL) - from DBC
Format: 2 bytes (uint16, little-endian) - from DBC

Controls single VID28-05 stepper motor gauge displaying EPU fuel percentage.
"""

from typing import TYPE_CHECKING

from .base import CANEncoder

if TYPE_CHECKING:
    from .simulator_data import SimulatorData


class EpuFuelEncoder(CANEncoder):
    """
    EPU fuel encoder.

    DBC Message: EPU_FUEL
    Signals:
    - EpuFuelPercent: EPU fuel percentage (0-100%, scaled by 100 for 0.01 precision)

    Multi-Simulator Support:
    - BMS: epuFuel field (0-100%)
    - DCS: (future) TBD
    """

    DBC_MESSAGE_NAME = "EPU_FUEL"

    def extract_signals(self, sim_data: "SimulatorData") -> dict:
        """Extract EPU fuel percentage, clamped to the DBC signal range."""
        pct = max(0.0, min(100.0, sim_data.epu_fuel_pct))
        # Pass the PHYSICAL value. The DBC's 0.01 scale is applied by cantools
        # on the way out - pre-multiplying by 100 here overflows the 16-bit
        # signal (99% became 990000 raw).
        return {"EpuFuelPercent": round(pct, 2)}
