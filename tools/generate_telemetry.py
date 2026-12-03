#!/usr/bin/env python3
"""Generate a realistic launch-vehicle telemetry stream with injected faults.

Output: CSV with a header row, one packet per second, columns:
    t_s, batt_voltage_v, batt_temp_c, tank_pressure_psi, gyro_rate_dps, coolant_temp_c

Injected faults (deterministic, seed fixed):
  1. Battery voltage sag      : t = 180..189 s, voltage falls to ~21 V (limit 24 V)
  2. Coolant temperature runaway : t = 320..345 s, coolant temp climbs ~3 C/s
                                   past the 85 C limit
  3. Frozen tank pressure sensor : t = 450..479 s, pressure value stops changing
  4. Single gyro rate spike   : t = 540 s, gyro rate jumps to 48 deg/s for one packet

Usage: python3 generate_telemetry.py [output.csv]
"""

import math
import random
import sys

SAMPLES = 600          # 10 minutes at 1 Hz
DT = 1.0               # seconds between packets


def main() -> int:
    out_path = sys.argv[1] if len(sys.argv) > 1 else "data/sample_telemetry.csv"
    rng = random.Random(42)

    frozen_pressure = None
    rows = []
    for i in range(SAMPLES):
        t = i * DT

        # Nominal channels: slow drift + small noise.
        batt_voltage = 28.0 - 0.0015 * t + rng.gauss(0.0, 0.05)
        batt_temp = 22.0 + 1.5 * math.sin(t / 120.0) + rng.gauss(0.0, 0.2)
        tank_pressure = 2950.0 - 0.35 * t + rng.gauss(0.0, 1.5)
        gyro_rate = 2.0 * math.sin(t / 45.0) + rng.gauss(0.0, 0.3)
        coolant_temp = 41.0 + 2.0 * math.sin(t / 200.0) + rng.gauss(0.0, 0.3)

        # Fault 1: battery voltage sag, t in [180, 190).
        if 180 <= i < 190:
            depth = min(i - 179, 190 - i, 4)  # ramp in/out over a few seconds
            batt_voltage = 28.0 - 1.8 * depth + rng.gauss(0.0, 0.05)

        # Fault 2: coolant temperature runaway, t in [320, 346).
        if 320 <= i < 346:
            coolant_temp = 41.0 + 3.1 * (i - 319) + rng.gauss(0.0, 0.3)
        elif 346 <= i < 352:  # recovery back toward nominal
            coolant_temp = 41.0 + 80.0 * (352 - i) / 6.0 + rng.gauss(0.0, 0.3)

        # Fault 3: frozen tank pressure sensor, t in [450, 480).
        if i == 450:
            frozen_pressure = tank_pressure
        if 450 <= i < 480:
            tank_pressure = frozen_pressure

        # Fault 4: single-packet gyro spike at t = 540.
        if i == 540:
            gyro_rate = 48.0

        rows.append(
            f"{t:.1f},{batt_voltage:.3f},{batt_temp:.2f},{tank_pressure:.2f},"
            f"{gyro_rate:.2f},{coolant_temp:.2f}"
        )

    with open(out_path, "w") as f:
        f.write("t_s,batt_voltage_v,batt_temp_c,tank_pressure_psi,gyro_rate_dps,coolant_temp_c\n")
        f.write("\n".join(rows) + "\n")

    print(f"Wrote {SAMPLES} packets to {out_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
