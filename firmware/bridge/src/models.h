#pragma once
// The model table (/models.tsv on LittleFS, made by tools/make_catalog.py from HX Edit's files on
// the PC): per model its kind code (how a block of it is added), category, name and params.
// Lines: "M<TAB>id<TAB>kind<TAB>category<TAB>name<TAB>np<TAB>name~type~min~max~display|..." and
// "D<TAB>display<TAB>scale<TAB>offset<TAB>unit<TAB>choice|choice...".
// "G<TAB>id<TAB>name<TAB>type<TAB>flags": the names of the global settings (HX Edit's table for the
// Stomp XL; type 0 int, 1 float, 2 bool; flags 256 = state the device keeps, not a setting).
#include <Arduino.h>
#include <LittleFS.h>

#include <functional>

namespace models {

static const char *PATH = "/models.tsv";
static const int MAX_ID = 1024;
// Kind codes: 0 not added this way, 1 effect, 2 amp (both: add a plain effect, then op 40),
// 15 cab, 31 IR cab, 32 pan IR cab (dual only), 9 FX loop, 25 send/return (op 39 with that family).
void begin();  // (re)loads the kind table; call again after an upload
bool ready();
int count();
int kind(int id);  // -1 = unknown
bool line(char type, const char *key, String &out);  // the M line for an id ("80") or the D line for a display type
// Global setting names from the G lines (nullptr = not named).
const char *globalName(int id);
int globalFlags(int id);  // -1 = not named

// Reads a LittleFS file line by line through a 1 KB buffer. File::readStringUntil goes a byte at a
// time: 3.4 s for models.tsv (300 KB), long enough to starve the USB task and make the Stomp drop
// its channels.
class Lines {
public:
  explicit Lines(const char *path) : f(LittleFS.open(path, "r")) {}
  explicit operator bool() const { return (bool)f; }
  bool next(String &l);  // false at the end of the file

private:
  File f;
  uint8_t buf[1024];
  size_t n = 0, i = 0;
};

// Calls fn for each M line whose name or category contains q (case-insensitive); fn returns false to stop.
void search(const char *q, const std::function<bool(const String &)> &fn);

}  // namespace models
