#include "models.h"

#include <LittleFS.h>

#include "log.h"

namespace models {

static uint8_t kinds[MAX_ID];
static int n = 0;

void begin() {
  memset(kinds, 255, sizeof kinds);
  n = 0;
  File f = LittleFS.open(PATH, "r");
  if (!f) return;
  while (f.available()) {
    String l = f.readStringUntil('\n');
    if (l.length() < 4 || l[0] != 'M') continue;
    int a = l.indexOf('\t', 2), b = l.indexOf('\t', a + 1);
    if (a < 0 || b < 0) continue;
    int id = l.substring(2, a).toInt(), k = l.substring(a + 1, b).toInt();
    if (id >= 0 && id < MAX_ID) {
      kinds[id] = k;
      n++;
    }
  }
  logf("model table: %d models", n);
}

bool ready() { return n > 0; }
int count() { return n; }
int kind(int id) { return id >= 0 && id < MAX_ID && kinds[id] != 255 ? kinds[id] : -1; }

bool line(char type, const char *key, String &out) {
  File f = LittleFS.open(PATH, "r");
  if (!f) return false;
  String pre = String(type) + "\t" + key + "\t";
  while (f.available()) {
    String l = f.readStringUntil('\n');
    if (l.startsWith(pre)) {
      out = l;
      return true;
    }
  }
  return false;
}

void search(const char *q, const std::function<bool(const String &)> &fn) {
  File f = LittleFS.open(PATH, "r");
  if (!f) return;
  String needle(q);
  needle.toLowerCase();
  while (f.available()) {
    String l = f.readStringUntil('\n');
    if (l.length() < 4 || l[0] != 'M') continue;
    int t1 = l.indexOf('\t', 2), t2 = l.indexOf('\t', t1 + 1), t3 = l.indexOf('\t', t2 + 1), t4 = l.indexOf('\t', t3 + 1);
    if (t4 < 0) continue;
    String hay = l.substring(t2 + 1, t4);  // category<TAB>name
    hay.toLowerCase();
    if (needle.length() && hay.indexOf(needle) < 0) continue;
    if (!fn(l)) return;
  }
}

}  // namespace models
