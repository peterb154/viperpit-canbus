import argparse
import json
import time

import serial

from collector.bms_flight_data import open_bms_flightdata
from collector.models import CANEncoderCollection


def main():
    """
    Viper Pit Data Collector - CAN Bus Integration

    Reads flight sim shared memory (BMS; DCS planned) and sends data organized by
    CAN addresses to ESP32 emitter. Data is sent in native format (integers, floats)
    to minimize processing on both ends.
    """
    # Parse command line arguments
    parser = argparse.ArgumentParser(description='Viper Pit Data Collector - CAN Bus Integration')
    parser.add_argument('-p', '--port', default='COM17',
                        help='Serial port for ESP32 master (default: COM17), "None" can be used for testing')
    parser.add_argument('-b', '--baud', type=int, default=921600,
                        help='Baud rate (default: 921600 - must match Serial.begin() in master.cpp)')
    parser.add_argument('-s', '--sim', choices=['bms', 'dcs'], default='bms',
                        help='Flight simulator: bms (Falcon BMS); dcs is not yet implemented (default: bms)')
    parser.add_argument('-d', '--debug-filter', type=lambda x: int(x, 0), metavar='ADDR',
                        help='Filter debug output to single CAN address (e.g., 0x100, 0x415)')
    parser.add_argument('-r', '--refresh-rate', type=float, default=0.1,
                        help='Refresh rate in seconds per cycle (default: 0.1s = 10Hz)')
    parser.add_argument('-S', '--sync-rate', type=int, default=50,
                        help='Sync interval in cycles (default: 50 cycles = 5s at 10Hz). Example: -S 100 = 10s sync at 10Hz')
    args = parser.parse_args()

    print(f"Viper Pit Collector started - {args.sim} mode")
    print(f"Serial: {args.port} @ {args.baud} baud")
    if args.debug_filter is not None:
        print(f"Debug filter: 0x{args.debug_filter:03X}")

    # Configure serial port
    while args.port != "None" and True:
        try:
            # DTR/RTS MUST be deasserted before opening.
            #
            # serial.Serial(port, baud) leaves both asserted, and on an ESP32
            # devkit those lines drive the auto-reset circuit - so simply
            # opening the port holds the master in reset. It stays dark for as
            # long as the collector has the port open, which looks exactly
            # like the master having crashed.
            #
            # platformio.ini already sets monitor_dtr=0 / monitor_rts=0 for
            # the same reason; the collector never did.
            ser = serial.Serial()
            ser.port = args.port
            ser.baudrate = args.baud
            ser.timeout = 1
            ser.dtr = False
            ser.rts = False
            ser.open()
            break  # If we are still here, we were able to open the port
        except serial.serialutil.SerialException as e:
            print(e)
            time.sleep(1)  # If serial port isnt yet connected, keep trying

    # CREATE ENCODERS ONCE AT STARTUP
    encoders = CANEncoderCollection()

    loop_count = 0

    try:
        while True:
            loop_count += 1

            if args.sim == 'bms':
                with open_bms_flightdata() as bms_flight_data:
                    bms_flight_data.refresh()

                    # Send changed messages immediately, sync periodically
                    if loop_count % args.sync_rate == 0:
                        # Periodic sync - send all addresses
                        data_to_send = encoders.encode_all(bms_flight_data)
                        if loop_count % 100 == 0:
                            print(f"SYNC: Sending all {len(data_to_send)} CAN addresses. {loop_count}")
                    else:
                        # Send only changed messages immediately
                        data_to_send = encoders.encode_changed(bms_flight_data)
                        if data_to_send:
                            print(f"CHANGE: {len(data_to_send)} CAN addresses changed")

            elif args.sim == 'dcs':
                # TODO: Implement DCS-BIOS connection and data extraction
                raise NotImplementedError("DCS is not yet implemented. Please use BMS Mode")
            else:  # dcs
                raise NotImplementedError(f"{args.sim} is not yet implemented. Please use BMS Mode")

            # Only send if we have data
            if data_to_send:
                # Debug output when sending data
                if args.debug_filter is not None:
                    # Filter debug to requested address
                    if args.debug_filter in data_to_send:
                        debug_lines = encoders.debug_lines(bms_flight_data, filter_address=args.debug_filter)
                        if debug_lines:
                            for line in debug_lines:
                                print(line)
                else:
                    # Show all addresses being sent
                    for addr, value in data_to_send.items():
                        # Format value (bytes object from cantools)
                        value_str = value.hex() if isinstance(value, bytes) else str(value)
                        print(f"  0x{addr:03X}: {value_str}")

                # Convert integer CAN addresses to hex strings for JSON
                # Convert bytes to hex strings for JSON serialization
                can_data_hex_keys = {
                    f"0x{addr:X}": value.hex() if isinstance(value, bytes) else value
                    for addr, value in data_to_send.items()
                }

                # Create message with CAN addresses and native data
                message = {
                    "type": "can_data",
                    "timestamp": int(time.time() * 1000),
                    "data": can_data_hex_keys
                }

                json_str = json.dumps(message) + '\n'
                ser.write(json_str.encode('utf-8'))
                ser.flush()

            # Always sleep to maintain consistent loop rate (10Hz by default)
            time.sleep(args.refresh_rate)



    except KeyboardInterrupt:
        print("\nShutting down Viper Collector...")
    finally:
        ser.close()


if __name__ == "__main__":
    main()
