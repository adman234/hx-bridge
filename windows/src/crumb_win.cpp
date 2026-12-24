// Breadcrumbs (crumb.h): the ESP32 keeps the last one across a crash reboot in RTC memory. On
// Windows a crash leaves a dump with the full stack instead, so this only keeps the latest one.
#include "crumb.h"

#include <stdarg.h>

static char crumbBuf[96];

void crumb(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(crumbBuf, sizeof crumbBuf, fmt, ap);
  va_end(ap);
}

const char *crumbText() { return "-"; }
