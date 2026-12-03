"""
Unit tests for CautionPanelEncoder business logic.

Tests focus on signal extraction, bit mapping, and test mode detection.
cantools encoding functionality is not tested (handled by cantools library).
"""
import pytest

from collector.models import CautionPanelEncoder
from collector.tests.conftest import MockFlightData


@pytest.mark.unit
def test_caution_panel_extract_signals(mock_flight_data):
    """Test signal extraction from BMS lightbits."""
    encoder = CautionPanelEncoder()
    signals = encoder.extract_signals(mock_flight_data)

    assert isinstance(signals, dict)
    assert len(signals) == 27  # 27 defined signals (32 bits - 5 reserved)

    # Check that expected lights are active based on mock data
    assert "FLCS_FAULT" in signals
    assert "ENGINE_FAULT" in signals
    assert signals["FLCS_FAULT"] is True
    assert signals["ENGINE_FAULT"] is True


@pytest.mark.unit
def test_caution_panel_test_mode(mock_flight_data_with_test_mode):
    """Test caution panel TEST MODE detection (>40 lights)."""
    encoder = CautionPanelEncoder()
    signals = encoder.extract_signals(mock_flight_data_with_test_mode)

    assert signals is not None
    # TEST_MODE should be set
    assert signals["TEST_MODE"] is True


@pytest.mark.unit
def test_caution_panel_no_lights():
    """Test caution panel with no lights active."""
    mock_data = MockFlightData(
        fwd=0.0,
        aft=0.0,
        total=0,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        instrLight=2,
        PFLLines=[[0] * 26] * 5,
    )

    encoder = CautionPanelEncoder()
    signals = encoder.extract_signals(mock_data)

    # All signals should be False
    for _signal_name, value in signals.items():
        assert value is False


@pytest.mark.unit
def test_caution_panel_signal_names():
    """Test that encoder has correct signal name mappings."""
    encoder = CautionPanelEncoder()

    # 27 defined signals: 32 positions minus the 5 blanks the DBC omits.
    assert len(encoder.BIT_TO_SIGNAL) == 27

    assert "FLCS_FAULT" in encoder.BIT_TO_SIGNAL.values()
    assert "ENGINE_FAULT" in encoder.BIT_TO_SIGNAL.values()
    assert "TEST_MODE" in encoder.BIT_TO_SIGNAL.values()

    # Panel geometry lives here; every named lamp except TEST_MODE must have
    # a position, or extract_signals() would raise on a lit lamp it cannot place.
    named = set(encoder.BIT_TO_SIGNAL.values()) - {"TEST_MODE"}
    assert len(encoder.PANEL_BITS) == len(named)
