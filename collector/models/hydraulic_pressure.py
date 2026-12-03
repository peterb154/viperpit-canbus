"""Hydraulic Pressure Encoder - A/B System Pressures"""

from .base import CANEncoder
from .simulator_data import SimulatorData


class HydraulicPressureEncoder(CANEncoder):
    """
    Encodes hydraulic pressure data for A and B systems.

    DBC Message: HYDRAULIC_PRESSURE (0x414)
    Signals:
      - HydPressureA: System A pressure (0-4500 psi)
      - HydPressureB: System B pressure (0-4500 psi)

    Source: FlightData2.hydPressureA, FlightData2.hydPressureB
    """

    DBC_MESSAGE_NAME = "HYDRAULIC_PRESSURE"

    def extract_signals(self, sim_data: "SimulatorData") -> dict:
        """Extract A/B pressures, gated on main power.

        Real cockpit behaviour: with the main power switch DOWN both gauges
        read 0 regardless of what the simulator reports for pressure.
        MainPower 1 (BATT) and 2 (MAIN) both count as powered.
        """
        if sim_data.main_power == 0:
            return {"HydPressureA": 0, "HydPressureB": 0}

        return {
            "HydPressureA": int(max(0, min(4500, sim_data.hyd_pressure_a_psi))),
            "HydPressureB": int(max(0, min(4500, sim_data.hyd_pressure_b_psi))),
        }
