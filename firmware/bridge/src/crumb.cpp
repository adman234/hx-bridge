#include "crumb.h"

#include <esp_attr.h>
#include <esp_system.h>

static RTC_NOINIT_ATTR char crumbBuf[96];
static RTC_NOINIT_ATTR uint32_t crumbMagic;
static char atBoot[96] = "-";

void crumb(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(crumbBuf, sizeof crumbBuf, fmt, ap);
  va_end(ap);
  crumbMagic = 0xC0FFEE42;
}

const char *crumbText() {
  static bool done = false;
  if (!done) {
    done = true;
    if (crumbMagic == 0xC0FFEE42 && esp_reset_reason() != ESP_RST_POWERON) {
      memcpy(atBoot, crumbBuf, sizeof atBoot);
      atBoot[sizeof atBoot - 1] = 0;
    }
    crumbMagic = 0;
  }
  return atBoot;
}
