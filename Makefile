CC      = gcc
CFLAGS  = -Wall -Wextra -std=c11 -O2
TARGET  = telemetry_monitor
SRC     = src/telemetry_monitor.c
DATA    = data/sample_telemetry.csv

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $(TARGET) $(SRC) -lm

data: $(DATA)

$(DATA): tools/generate_telemetry.py
	python3 tools/generate_telemetry.py $(DATA)

run: $(TARGET) $(DATA)
	./$(TARGET) $(DATA)

clean:
	rm -f $(TARGET)

.PHONY: all run clean data
