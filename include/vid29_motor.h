/**
 * VID29-05 stepper motor characteristics - MEASURED, not datasheet-guessed.
 *
 * Shared by every gauge panel driving a VID29-05 needle:
 * EPU fuel, hydraulic pressure, and any future airspeed / altitude gauge.
 * Not the fuel totalizer: its BKA30D-R5C is dual-shaft with no internal stops.
 *
 * Everything here was established on hardware on 2026-08-31 against a real
 * gauge face. Values that are inferred rather than measured say so.
 *
 * ---------------------------------------------------------------------------
 * WHY THIS FILE EXISTS
 *
 * epu_fuel.cpp, hydraulic_pressure.cpp and fuel_totalizer.cpp were each
 * written by copying the previous one, and each inherited motor constants
 * that had never been checked against hardware:
 *
 *   - the motor was documented as a VID28-05; it is a VID29-05
 *   - STEPS_PER_REVOLUTION was 945, but 945 steps is the 315-degree SWEEP.
 *     A full revolution would be 1080 steps, so every reported angle was
 *     inflated by 360/315
 *   - acceleration was left at the library default on the assumption it was
 *     fine, then later throttled to 8000us/step on the assumption it was not.
 *     Neither assumption was ever tested.
 *
 * Put measured motor facts here once so the next gauge starts from evidence.
 * ---------------------------------------------------------------------------
 */

#ifndef VID29_MOTOR_H
#define VID29_MOTOR_H

// --- Geometry (datasheet, consistent with observation) ---------------------

// VID29 series step angle is 1/3 degree. Microstepping can reach 1/12 deg,
// but SwitecX25 drives full steps only.
#define VID29_DEGREES_PER_STEP (1.0f / 3.0f)

// Full mechanical sweep, stop to stop: 315 degrees = 945 steps.
// This is a hard physical limit - commanding beyond it just grinds the needle
// against an internal stop while the step counter keeps counting.
#define VID29_STEPS_FULL_SWEEP 945

// --- Speed limits (MEASURED at 3.3V on 2026-08-31) -------------------------
//
// Method: home against the internal stop, then dash a known number of steps
// to a printed mark on the gauge face and check whether the needle lands on
// it. There is no position feedback in this system, so a physical reference
// is the ONLY way to detect lost steps - the step counter reaches its target
// whether or not the rotor followed.
//
// Result: the needle tracks reliably at 1000 steps/sec and loses steps by
// 600us/step. So ~1000 steps/sec (333 deg/sec) is the ceiling.
//
// These are 5V motors run here directly from 3.3V ESP32 GPIO through ~270 ohm
// coils - about 12mA against a rated ~18mA, so roughly 2/3 rated torque.
// GOING FASTER NEEDS A 5V DRIVER, not a firmware change.
#define VID29_MIN_STEP_DELAY_US 1000   // measured floor - do not go below at 3.3V

// Production default: ~20% margin under the measured limit. The bench motor
// was warm and unloaded; a cold or stiffer gauge pulls in slower.
#define VID29_STEP_DELAY_US 1200       // ~278 deg/sec

// Homing deliberately overshoots into a hard stop, so it gets more margin
// than normal travel. A stall during homing is far worse than a slow one -
// it silently produces a wrong absolute reference that everything downstream
// inherits.
#define VID29_HOMING_DELAY_US 2000     // ~167 deg/sec

#endif  // VID29_MOTOR_H
