#pragma once
// A breadcrumb that survives a crash reboot (RTC memory), to see what the bridge was doing.
#include <Arduino.h>
void crumb(const char *fmt, ...);
const char *crumbText();  // at boot: the last crumb before the reset ("-" after power-on)
