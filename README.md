# Ground Station Telemetry Monitor

A small ground-station style telemetry checker written in C. It reads a
launch-vehicle telemetry stream (CSV, one packet per second), validates
every channel against per-channel limits, detects anomalies in real time
as packets arrive, and prints a mission-style summary at end of stream:
packets processed, anomalies per channel, and the worst event seen on
each channel.

Built to demonstrate the parts of flight-software and ground-systems work
that matter on a real console: streaming validation, rate checks, and
stuck-sensor detection, with no dependencies beyond the C standard
library.

## Architecture

```
tools/generate_telemetry.py     Synthetic telemetry generator (Python)
        |  writes
        v
data/sample_telemetry.csv       600 packets, 5 channels, 4 injected faults
        |  read packet by packet
        v
src/telemetry_monitor.c         Streaming validator / anomaly detector (C)
        |
        v
stdout                          Per-anomaly log lines + mission summary
```

The monitor is a single-pass streaming program. It keeps only the
previous value, previous timestamp, and counters per channel, so memory
use is constant regardless of stream length. Each packet is checked
against three independent rules (below) before the next packet is read.

## Channels

| Channel        | Unit  | Valid range    | Max rate of change |
|----------------|-------|----------------|--------------------|
| batt_voltage   | V     | 24.0 to 32.0   | 2.0 V/s            |
| batt_temp      | degC  | -10.0 to 60.0  | 1.5 degC/s         |
| tank_pressure  | psi   | 500 to 3200    | 25 psi/s           |
| gyro_rate      | deg/s | -30.0 to 30.0  | 20 deg/s per s     |
| coolant_temp   | degC  | 0.0 to 85.0    | 1.5 degC/s         |

## Anomaly rules

1. **OUT_OF_RANGE** — a value outside the channel's valid band.
2. **RATE_SPIKE** — the change from the previous packet, divided by the
   time step, exceeds the channel's maximum plausible rate.
3. **STALE_SENSOR** — the value is bit-identical for 5 or more
   consecutive packets while time advances (a frozen sensor or a stuck
   telemetry path). Logged once per freeze episode, not per packet.

## Build and run

```sh
make            # builds ./telemetry_monitor with gcc -Wall -Wextra
make run        # regenerates sample data if needed, then runs the demo
make clean
```

Or directly:

```sh
python3 tools/generate_telemetry.py data/sample_telemetry.csv
./telemetry_monitor data/sample_telemetry.csv
```

The whole demo runs in well under a minute. Full output of the sample
run is saved in `sample_output.txt`.

## Injected faults in the sample data

The generator (fixed random seed, so the demo is reproducible) injects
four faults into an otherwise nominal 10-minute flight profile:

| Fault                     | Window        | Caught as |
|---------------------------|---------------|-----------|
| Battery voltage sag       | t = 180–189 s | 6 OUT_OF_RANGE on batt_voltage |
| Coolant temperature runaway | t = 320–351 s | 15 OUT_OF_RANGE + 31 RATE_SPIKE on coolant_temp |
| Frozen tank pressure sensor | t = 450–479 s | 1 STALE_SENSOR on tank_pressure |
| Single gyro rate spike    | t = 540 s     | 1 OUT_OF_RANGE + 2 RATE_SPIKE on gyro_rate |

## Sample output (from an actual run)

```
[   182.0 s] ANOMALY OUT_OF_RANGE  batt_voltage  value=    22.547 V (limit 24.0..32.0)
[   321.0 s] ANOMALY RATE_SPIKE    coolant_temp  rate=     2.950 degC/s (limit 1.5)
[   334.0 s] ANOMALY OUT_OF_RANGE  coolant_temp  value=    87.550 degC (limit 0.0..85.0)
[   455.0 s] ANOMALY STALE_SENSOR  tank_pressure value=  2791.910 psi unchanged for 6 packets
[   540.0 s] ANOMALY OUT_OF_RANGE  gyro_rate     value=    48.000 deg/s (limit -30.0..30.0)

=== Mission Summary ===
Packets processed : 600
Malformed lines   : 0
Total anomalies   : 56 (range 22, rate 33, stale 1)

Channel           Range     Rate    Stale
batt_voltage          6        0        0
batt_temp             0        0        0
tank_pressure         0        0        1
gyro_rate             1        2        0
coolant_temp         15       31        0

Worst event per channel:
  batt_voltage  OUT_OF_RANGE at t=183.0 s, value=20.722 V (excess 3.278)
  batt_temp     none
  tank_pressure STALE_SENSOR at t=455.0 s, value=2791.910 psi
  gyro_rate     RATE_SPIKE at t=540.0 s, value=48.000 deg/s (excess 49.500)
  coolant_temp  OUT_OF_RANGE at t=345.0 s, value=121.980 degC (excess 36.980)
```

## Limitations (honest list)

- CSV input only. Real ground systems ingest binary frames (CCSDS and
  similar); the parser here is deliberately simple text.
- Channel limits and rates are compiled into a table in the source, not
  loaded from a config file.
- Stale detection uses exact equality. A real sensor with any noise at
  all rarely freezes bit-exactly, so a production version would use a
  small epsilon band and a variance check.
- Thresholds are fixed, not adaptive; a noisy channel can false-trip the
  rate rule if its limit is set too tight (the battery temperature rate
  limit was raised from 1.0 to 1.5 degC/s during testing for exactly
  this reason).
- Single-threaded, one stream at a time; no timestamp gap detection
  beyond what the rate rule catches indirectly.

## Files

- `src/telemetry_monitor.c` — the monitor (C11, standard library only)
- `tools/generate_telemetry.py` — telemetry generator with fault injection
- `data/sample_telemetry.csv` — generated sample stream (600 packets)
- `sample_output.txt` — full output of the sample run
- `Makefile` — build / run / clean

## Author

Zemen Bariagabr — B.S. Computer Engineering, UC Santa Cruz (2028).
Systems work in C, embedded firmware, and FPGA design.
