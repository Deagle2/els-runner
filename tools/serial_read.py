"""Read N seconds from the MCU-Link VCom port and print it."""
import sys
import time
import serial

if len(sys.argv) < 2:
    raise SystemExit("Usage: python tools/serial_read.py COMx [seconds]")
port = sys.argv[1]
seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 5.0

with serial.Serial(port, 115200, timeout=1) as ser:
    ser.reset_input_buffer()
    print(f"Listening on {port} at 115200 for {seconds}s ...")
    end = time.time() + seconds
    while time.time() < end:
        data = ser.read(ser.in_waiting or 1)
        if data:
            sys.stdout.write(data.decode("utf-8", errors="replace"))
            sys.stdout.flush()
