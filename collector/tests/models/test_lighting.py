"""
Unit tests for LightingEncoder business logic.

Tests focus on backlight mode mapping from BMS instrLight field.
cantools encoding functionality is not tested (handled by cantools library).
"""
import pytest

from collector.models import LightingEncoder
from collector.tests.conftest import MockFlightData


@pytest.mark.unit
def test_lighting_extract_signals(mock_flight_data):
    """Test signal extraction returns correct backlight mode."""
    encoder = LightingEncoder()
    signals = encoder.extract_signals(mock_flight_data)

    assert isinstance(signals, dict)
    assert "BacklightMode" in signals
    assert signals["BacklightMode"] in [0, 1, 2]  # OFF, DIM, BRT
    assert signals["BacklightMode"] == 2  # BRT mode from mock data


@pytest.mark.unit
def test_lighting_modes():
    """Test the three backlight modes."""
    encoder = LightingEncoder()

    # OFF mode
    mock_data_off = MockFlightData(
        fwd=0.0,
        aft=0.0,
        total=0,
        instrLight=0,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[0] * 26] * 5,
    )
    signals_off = encoder.extract_signals(mock_data_off)
    assert signals_off["BacklightMode"] == 0

    # DIM mode
    mock_data_dim = MockFlightData(
        fwd=0.0,
        aft=0.0,
        total=0,
        instrLight=1,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[0] * 26] * 5,
    )
    signals_dim = encoder.extract_signals(mock_data_dim)
    assert signals_dim["BacklightMode"] == 1

    # BRT mode
    mock_data_brt = MockFlightData(
        fwd=0.0,
        aft=0.0,
        total=0,
        instrLight=2,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[0] * 26] * 5,
    )
    signals_brt = encoder.extract_signals(mock_data_brt)
    assert signals_brt["BacklightMode"] == 2
