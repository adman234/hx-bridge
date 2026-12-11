#pragma once
#include <Arduino.h>

// A ring of recent log lines, served at /log. Thread-safe.
void logInit();
void logf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void loghex(const char *label, const uint8_t *d, int n, int max = 40);
String logText();
