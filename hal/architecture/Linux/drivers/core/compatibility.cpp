/*
 * The MySensors Arduino library handles the wireless radio link and protocol
 * between your home built sensors/actuators and HA controller of choice.
 * The sensors forms a self healing radio network with optional repeaters. Each
 * repeater and gateway builds a routing tables in EEPROM which keeps track of the
 * network topology allowing messages to be routed to nodes.
 *
 * Created by Henrik Ekblad <henrik.ekblad@mysensors.org>
 * Copyright (C) 2013-2026 Sensnology AB
 * Full contributor list: https://github.com/mysensors/MySensors/graphs/contributors
 *
 * Documentation: http://www.mysensors.org
 * Support Forum: http://forum.mysensors.org
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * version 2 as published by the Free Software Foundation.
 */

#include <time.h>
#include <sys/time.h>
#include <stdlib.h>
#include "Arduino.h"

// For millis()/micros(): CLOCK_MONOTONIC is not affected by wall clock changes (NTP, date),
// which would otherwise make all timeouts jump
static struct timespec monotonic_at_start = {0, 0};

static void monotonicElapsed(time_t *sec, long *nsec)
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	if (monotonic_at_start.tv_sec == 0 && monotonic_at_start.tv_nsec == 0) {
		monotonic_at_start = now;
	}
	*sec = now.tv_sec - monotonic_at_start.tv_sec;
	*nsec = now.tv_nsec - monotonic_at_start.tv_nsec;
	if (*nsec < 0) {
		*sec -= 1;
		*nsec += 1000000000L;
	}
}

void yield(void) {}

unsigned long millis(void)
{
	time_t sec;
	long nsec;
	monotonicElapsed(&sec, &nsec);
	return ((unsigned long)sec * 1000ul) + (unsigned long)(nsec / 1000000L);
}

unsigned long micros()
{
	time_t sec;
	long nsec;
	monotonicElapsed(&sec, &nsec);
	return ((unsigned long)sec * 1000000ul) + (unsigned long)(nsec / 1000L);
}

void _delay_milliseconds(unsigned int millis)
{
	struct timespec sleeper;

	sleeper.tv_sec  = (time_t)(millis / 1000);
	sleeper.tv_nsec = (long)(millis % 1000) * 1000000;
	nanosleep(&sleeper, NULL);
}

void _delay_microseconds(unsigned int micro)
{
	struct timespec sleeper;

	sleeper.tv_sec  = (time_t)(micro / 1000000);
	sleeper.tv_nsec = (long)(micro % 1000000) * 1000;
	nanosleep(&sleeper, NULL);
}

void randomSeed(unsigned long seed)
{
	if (seed != 0) {
		srand(seed);
	}
}

long randMax(long howbig)
{
	if (howbig == 0) {
		return 0;
	}
	return rand() % howbig;
}

long randMinMax(long howsmall, long howbig)
{
	if (howsmall >= howbig) {
		return howsmall;
	}
	long diff = howbig - howsmall;
	return randMax(diff) + howsmall;
}
