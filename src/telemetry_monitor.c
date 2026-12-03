/*
 * telemetry_monitor.c - Ground Station Telemetry Monitor
 *
 * Reads a launch-vehicle / spacecraft telemetry stream (CSV, one packet
 * per line) and checks every channel against three anomaly rules:
 *
 *   OUT_OF_RANGE  value outside the channel's valid [min, max] band
 *   RATE_SPIKE    |value - previous value| / dt exceeds the channel's
 *                 maximum plausible rate of change
 *   STALE_SENSOR  value bit-identical for STALE_THRESHOLD consecutive
 *                 packets while time advances (frozen sensor); logged
 *                 once per freeze episode
 *
 * Input format (header row required):
 *   t_s,batt_voltage_v,batt_temp_c,tank_pressure_psi,gyro_rate_dps,coolant_temp_c
 *
 * Usage: telemetry_monitor <telemetry.csv>
 * Exit status: 0 if the stream was processed (anomalies are findings,
 * not program errors), 1 on usage / file errors, 2 on malformed input.
 */

#define _POSIX_C_SOURCE 200809L  /* strtok_r */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NUM_CHANNELS 5
#define STALE_THRESHOLD 5   /* identical readings in a row => stale */
#define MAX_LINE 512

typedef struct {
    const char *name;
    const char *unit;
    double min_valid;
    double max_valid;
    double max_rate;        /* units per second */
} ChannelSpec;

typedef struct {
    double prev_value;
    double prev_time;
    int    have_prev;
    int    same_run;        /* consecutive packets with identical value */
    int    stale_active;    /* inside a reported freeze episode */
    long   range_count;
    long   rate_count;
    long   stale_count;
    /* worst event tracking */
    double worst_excess;    /* largest excursion beyond a limit, or rate */
    double worst_time;
    double worst_value;
    const char *worst_kind;
} ChannelState;

static const ChannelSpec CHANNELS[NUM_CHANNELS] = {
    /* name               unit      min       max     max_rate/s */
    { "batt_voltage",     "V",      24.0,     32.0,     2.0  },
    { "batt_temp",        "degC",  -10.0,     60.0,     1.5  },
    { "tank_pressure",    "psi",   500.0,   3200.0,    25.0  },
    { "gyro_rate",        "deg/s", -30.0,     30.0,    20.0  },
    { "coolant_temp",     "degC",   0.0,     85.0,     1.5  },
};

static void check_packet(ChannelState *st, const ChannelSpec *spec,
                         double t, double value)
{
    /* Rule 1: out of range */
    if (value < spec->min_valid || value > spec->max_valid) {
        double excess = (value < spec->min_valid)
                        ? spec->min_valid - value
                        : value - spec->max_valid;
        st->range_count++;
        printf("[%8.1f s] ANOMALY %-13s %-13s value=%10.3f %s "
               "(limit %.1f..%.1f)\n",
               t, "OUT_OF_RANGE", spec->name, value, spec->unit,
               spec->min_valid, spec->max_valid);
        if (excess > st->worst_excess) {
            st->worst_excess = excess;
            st->worst_time = t;
            st->worst_value = value;
            st->worst_kind = "OUT_OF_RANGE";
        }
    }

    if (st->have_prev) {
        double dt = t - st->prev_time;

        /* Rule 2: rate of change spike */
        if (dt > 0.0) {
            double rate = fabs(value - st->prev_value) / dt;
            if (rate > spec->max_rate) {
                st->rate_count++;
                printf("[%8.1f s] ANOMALY %-13s %-13s rate=%10.3f %s/s "
                       "(limit %.1f)\n",
                       t, "RATE_SPIKE", spec->name, rate, spec->unit,
                       spec->max_rate);
                if (rate > st->worst_excess) {
                    st->worst_excess = rate;
                    st->worst_time = t;
                    st->worst_value = value;
                    st->worst_kind = "RATE_SPIKE";
                }
            }
        }

        /* Rule 3: stale / frozen sensor */
        if (value == st->prev_value) {
            st->same_run++;
            if (st->same_run >= STALE_THRESHOLD && !st->stale_active) {
                st->stale_count++;
                st->stale_active = 1;
                printf("[%8.1f s] ANOMALY %-13s %-13s value=%10.3f %s "
                       "unchanged for %d packets\n",
                       t, "STALE_SENSOR", spec->name, value, spec->unit,
                       st->same_run + 1);
                if (st->worst_kind == NULL) {
                    st->worst_time = t;
                    st->worst_value = value;
                    st->worst_kind = "STALE_SENSOR";
                }
            }
        } else {
            st->same_run = 0;
            st->stale_active = 0;
        }
    }

    st->prev_value = value;
    st->prev_time = t;
    st->have_prev = 1;
}

/* Parse one CSV line into t + NUM_CHANNELS values. Returns 0 on success. */
static int parse_line(char *line, double *t, double values[NUM_CHANNELS])
{
    char *saveptr = NULL;
    char *tok = strtok_r(line, ",", &saveptr);
    if (tok == NULL) return -1;
    *t = strtod(tok, NULL);
    for (int i = 0; i < NUM_CHANNELS; i++) {
        tok = strtok_r(NULL, ",", &saveptr);
        if (tok == NULL) return -1;
        values[i] = strtod(tok, NULL);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <telemetry.csv>\n", argv[0]);
        return 1;
    }

    FILE *fp = fopen(argv[1], "r");
    if (fp == NULL) {
        fprintf(stderr, "Error: cannot open '%s'\n", argv[1]);
        return 1;
    }

    ChannelState state[NUM_CHANNELS];
    memset(state, 0, sizeof(state));

    char line[MAX_LINE];
    long packets = 0;
    long malformed = 0;

    /* Skip header row. */
    if (fgets(line, sizeof(line), fp) == NULL) {
        fprintf(stderr, "Error: empty file '%s'\n", argv[1]);
        fclose(fp);
        return 2;
    }

    printf("=== Ground Station Telemetry Monitor ===\n");
    printf("Stream: %s\n\n", argv[1]);

    while (fgets(line, sizeof(line), fp) != NULL) {
        if (line[0] == '\n' || line[0] == '\0') continue;  /* blank line */
        double t;
        double values[NUM_CHANNELS];
        if (parse_line(line, &t, values) != 0) {
            malformed++;
            continue;
        }
        packets++;
        for (int i = 0; i < NUM_CHANNELS; i++) {
            check_packet(&state[i], &CHANNELS[i], t, values[i]);
        }
    }
    fclose(fp);

    long total_range = 0, total_rate = 0, total_stale = 0;
    for (int i = 0; i < NUM_CHANNELS; i++) {
        total_range += state[i].range_count;
        total_rate  += state[i].rate_count;
        total_stale += state[i].stale_count;
    }

    printf("\n=== Mission Summary ===\n");
    printf("Packets processed : %ld\n", packets);
    printf("Malformed lines   : %ld\n", malformed);
    printf("Total anomalies   : %ld (range %ld, rate %ld, stale %ld)\n",
           total_range + total_rate + total_stale,
           total_range, total_rate, total_stale);
    printf("\n%-14s %8s %8s %8s\n", "Channel", "Range", "Rate", "Stale");
    for (int i = 0; i < NUM_CHANNELS; i++) {
        printf("%-14s %8ld %8ld %8ld\n", CHANNELS[i].name,
               state[i].range_count, state[i].rate_count,
               state[i].stale_count);
    }

    printf("\nWorst event per channel:\n");
    for (int i = 0; i < NUM_CHANNELS; i++) {
        if (state[i].worst_kind != NULL && state[i].worst_excess > 0.0) {
            printf("  %-13s %s at t=%.1f s, value=%.3f %s (excess %.3f)\n",
                   CHANNELS[i].name, state[i].worst_kind,
                   state[i].worst_time, state[i].worst_value,
                   CHANNELS[i].unit, state[i].worst_excess);
        } else if (state[i].worst_kind != NULL) {
            printf("  %-13s %s at t=%.1f s, value=%.3f %s\n",
                   CHANNELS[i].name, state[i].worst_kind,
                   state[i].worst_time, state[i].worst_value,
                   CHANNELS[i].unit);
        } else {
            printf("  %-13s none\n", CHANNELS[i].name);
        }
    }

    return 0;
}
