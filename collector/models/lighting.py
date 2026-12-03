"""
Lighting Control CAN encoder.

CAN Address: 0x700 (LIGHTING) - from DBC
Format: 1 byte (lighting mode) - from DBC

Controls cockpit lighting (flood, backlights, etc.) from BMS cockpit lighting controls.
"""

from typing import TYPE_CHECKING

from .base import CANEncoder

if TYPE_CHECKING:
    from .simulator_data import SimulatorData


class LightingEncoder(CANEncoder):
    """
    Lighting control encoder.

    DBC Message: LIGHTING
    Signals:
    - BacklightMode: 0=OFF, 1=DIM, 2=BRT

    Multi-Simulator Support:
    - BMS: instrLight field (0=OFF, 1=DIM, 2=BRT)
    - DCS: (future) similar lighting control field
    """

    DBC_MESSAGE_NAME = "LIGHTING"

    def extract_signals(self, sim_data: "SimulatorData") -> dict:
        """Extract panel backlight level: 0=OFF, 1=DIM, 2=BRT."""
        level = int(sim_data.instrument_light)
        return {"BacklightMode": max(0, min(2, level))}
