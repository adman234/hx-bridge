#pragma once
// Small helpers around mpack's node API. The Stomp's maps use integer keys and encodes
// integers in any width, so every read goes through these type-tolerant accessors.
#include <Arduino.h>
#include <mpack/mpack.h>

struct MpTree {
  mpack_tree_t t;
  mpack_node_t root;
  bool ok;
  MpTree(const uint8_t *d, size_t n) {
    mpack_tree_init_data(&t, (const char *)d, n);
    mpack_tree_parse(&t);
    ok = mpack_tree_error(&t) == mpack_ok;
    root = mpack_tree_root(&t);
  }
  ~MpTree() { mpack_tree_destroy(&t); }
  MpTree(const MpTree &) = delete;
  MpTree &operator=(const MpTree &) = delete;
};

inline mpack_type_t mpType(mpack_node_t n) { return mpack_node_type(n); }
inline bool mpIsMap(mpack_node_t n) { return mpType(n) == mpack_type_map; }
inline bool mpIsArray(mpack_node_t n) { return mpType(n) == mpack_type_array; }
inline bool mpMissing(mpack_node_t n) { return mpType(n) == mpack_type_missing || mpType(n) == mpack_type_nil; }
inline bool mpIsNum(mpack_node_t n) {
  mpack_type_t t = mpType(n);
  return t == mpack_type_int || t == mpack_type_uint || t == mpack_type_float || t == mpack_type_double;
}

// m[key] for an integer key, or a "missing" node when m isn't a map or lacks the key.
inline mpack_node_t mpGet(mpack_node_t m, int key) {
  if (!mpIsMap(m)) return mpack_tree_missing_node(m.tree);
  return mpack_node_map_int_optional(m, key);
}
inline bool mpHas(mpack_node_t m, int key) { return mpIsMap(m) && mpack_node_map_contains_int(m, key); }

inline long mpInt(mpack_node_t n, long def = 0) {
  switch (mpType(n)) {
    case mpack_type_uint: return (long)mpack_node_u64(n);
    case mpack_type_int: return (long)mpack_node_i64(n);
    case mpack_type_float: return (long)mpack_node_float(n);
    case mpack_type_double: return (long)mpack_node_double(n);
    case mpack_type_bool: return mpack_node_bool(n) ? 1 : 0;
    default: return def;
  }
}
inline float mpFloat(mpack_node_t n, float def = 0) {
  switch (mpType(n)) {
    case mpack_type_uint: return (float)mpack_node_u64(n);
    case mpack_type_int: return (float)mpack_node_i64(n);
    case mpack_type_float: return mpack_node_float(n);
    case mpack_type_double: return (float)mpack_node_double(n);
    case mpack_type_bool: return mpack_node_bool(n) ? 1 : 0;
    default: return def;
  }
}
inline bool mpBool(mpack_node_t n, bool def = false) {
  if (mpType(n) == mpack_type_bool) return mpack_node_bool(n);
  if (mpIsNum(n)) return mpInt(n) != 0;
  return def;
}
// Copies a str/bin node into out (NUL-terminated, trailing NULs from the device dropped).
inline void mpStr(mpack_node_t n, char *out, size_t cap) {
  out[0] = 0;
  mpack_type_t t = mpType(n);
  if (t != mpack_type_str && t != mpack_type_bin) return;
  size_t len = mpack_node_data_len(n);
  const char *d = mpack_node_data(n);
  while (len && d[len - 1] == 0) len--;
  if (len >= cap) len = cap - 1;
  memcpy(out, d, len);
  out[len] = 0;
}

// Compact text form of a node for the log, e.g. {105: 49, 106: {98: 6, 59: false}}.
void mpToText(mpack_node_t n, String &out, size_t maxLen = 400);
