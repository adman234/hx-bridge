#include "log.h"

#include <stdarg.h>

static String logBuf;
static SemaphoreHandle_t logMux;

void logInit() {
  logMux = xSemaphoreCreateMutex();
  logBuf.reserve(33000);
}

void logf(const char *fmt, ...) {
  char line[320];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  char ts[16];
  snprintf(ts, sizeof ts, "%8.2f  ", millis() / 1000.0);
  xSemaphoreTake(logMux, portMAX_DELAY);
  logBuf += ts;
  logBuf += line;
  logBuf += '\n';
  if (logBuf.length() > 32000) {
    int cut = logBuf.indexOf('\n', logBuf.length() - 24000);
    logBuf.remove(0, cut < 0 ? logBuf.length() - 24000 : cut + 1);
  }
  xSemaphoreGive(logMux);
  Serial.println(line);  // UART0 (pin D6) for anyone with a serial adapter
}

void loghex(const char *label, const uint8_t *d, int n, int max) {
  char line[300];
  int p = snprintf(line, sizeof line, "%s (%d B):", label, n);
  for (int i = 0; i < n && i < max && p < (int)sizeof line - 5; i++) p += snprintf(line + p, sizeof line - p, " %02X", d[i]);
  if (n > max) snprintf(line + p, sizeof line - p, " ...");
  logf("%s", line);
}

String logText() {
  xSemaphoreTake(logMux, portMAX_DELAY);
  String copy = logBuf;
  xSemaphoreGive(logMux);
  return copy;
}
