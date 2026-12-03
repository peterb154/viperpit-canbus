"""
Unit tests for FuelTotalizerEncoder business logic.

Tests focus on data extraction, scaling, and clamping logic.
cantools encoding functionality is not tested (handled by cantools library).
"""
import pytest

from collector.models import FuelTotalizerEncoder
from collector.tests.conftest import MockFlightData


@pytest.mark.unit
def test_fuel_totalizer_extract_signals(mock_flight_data):
    """Test signal extraction returns correct scaled values."""
    encoder = FuelTotalizerEncoder()
    signals = encoder.extract_signals(mock_flight_data)

    assert isinstance(signals, dict)
    assert "FuelFwd" in signals
    assert "FuelAft" in signals
    assert "FuelTotal" in signals
    assert signals["FuelFwd"] == 2345  # Scaled from 23450.0
    assert signals["FuelAft"] == 1892  # Scaled from 18920.0
    assert signals["FuelTotal"] == 4237


@pytest.mark.unit
def test_fuel_values_clamping():
    """Test that fuel values are clamped to valid range."""
    # Set extreme values
    mock_data = MockFlightData(
        fwd=999999.0,
        aft=-100.0,
        total=5000,
        instrLight=2,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[0] * 26] * 5,
    )

    encoder = FuelTotalizerEncoder()
    signals = encoder.extract_signals(mock_data)

    # Should clamp to valid range
    assert signals["FuelFwd"] == 4100  # Clamped to max
    assert signals["FuelAft"] == 0  # Clamped to min


@pytest.mark.unit
def test_fuel_scaling_from_bms():
    """Test BMS 10x scaling is correctly reversed."""
    mock_data = MockFlightData(
        fwd=10000.0,  # 1000 lbs actual
        aft=5000.0,   # 500 lbs actual
        total=1500,
        instrLight=2,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[0] * 26] * 5,
    )

    encoder = FuelTotalizerEncoder()
    signals = encoder.extract_signals(mock_data)

    assert signals["FuelFwd"] == 1000
    assert signals["FuelAft"] == 500
    assert signals["FuelTotal"] == 1500


@pytest.mark.unit
def test_fuel_zero_values():
    """Test handling of zero fuel values."""
    mock_data = MockFlightData(
        fwd=0.0,
        aft=0.0,
        total=0,
        instrLight=2,
        lightBits=0,
        lightBits2=0,
        lightBits3=0,
        PFLLines=[[0] * 26] * 5,
    )

    encoder = FuelTotalizerEncoder()
    signals = encoder.extract_signals(mock_data)

    assert signals["FuelFwd"] == 0
    assert signals["FuelAft"] == 0
    assert signals["FuelTotal"] == 0
