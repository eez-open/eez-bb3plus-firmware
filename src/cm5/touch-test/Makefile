CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -Wpedantic

TARGET := gsl1680_terminal

.PHONY: all clean

all: $(TARGET)

$(TARGET): gsl1680_terminal.c CM5-STM32H7/touch-gslX680_311_5_F.h
	$(CC) $(CFLAGS) -o $@ gsl1680_terminal.c

clean:
	rm -f $(TARGET)