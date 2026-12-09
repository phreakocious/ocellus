#include "slide_store.h"
#include <LittleFS.h>
#include <cstdio>
#include <sys/stat.h>

// The core logs every missing file at [E] level straight to the UART, from open() AND remove() -- and
// arduino-esp32 2.0.17's LittleFS exists() IS an open(). Each line costs loop() ~7 ms and can split
// whatever line Serial is sending. stat() on the VFS path asks without logging. LittleFS.begin(true)
// (main.cpp) mounts at its default base path, /littlefs.
static bool has(const char* p) { char v[40]; snprintf(v, sizeof v, "/littlefs%s", p); struct stat st; return stat(v, &st) == 0; }
static void rmIf(const char* p) { if (has(p)) LittleFS.remove(p); }

static void rawPath(char* b, size_t n, int i) { snprintf(b, n, "/slide%d.raw", i); }
static void tmpPath(char* b, size_t n, int i) { snprintf(b, n, "/slide%d.tmp", i); }

bool LittleFsSlideStore::beginTmp(int i) {
  char p[24]; tmpPath(p, sizeof p, i);
  rmIf(p);
  _f = LittleFS.open(p, "w");
  return (bool)_f;
}
bool LittleFsSlideStore::write(const uint8_t* d, size_t n) {
  return _f && _f.write(d, n) == n;
}
bool LittleFsSlideStore::commit(int i) {
  if (!_f) return false;
  _f.flush(); _f.close();
  char t[24], r[24]; tmpPath(t, sizeof t, i); rawPath(r, sizeof r, i);
  rmIf(r);
  return LittleFS.rename(t, r);
}
void LittleFsSlideStore::abortTmp(int i) {
  if (_f) _f.close();
  char t[24]; tmpPath(t, sizeof t, i); rmIf(t);
}
int LittleFsSlideStore::list(SlideMeta* out, int max) {
  int n = 0;
  for (int i = 0; i < max; i++) {
    char r[24]; rawPath(r, sizeof r, i);
    if (!has(r)) break;   // dense: first gap ends the list
    File f = LittleFS.open(r, "r");
    if (!f) break;
    if (out) { out[n].index = i; out[n].bytes = (uint32_t)f.size(); }
    n++; f.close();
  }
  return n;
}
bool LittleFsSlideStore::del(int i) {
  char r[24]; rawPath(r, sizeof r, i);
  if (!has(r) || !LittleFS.remove(r)) return false;
  for (int k = i + 1; k < SLIDE_MAX; k++) {   // compact higher indices down
    char a[24], b[24]; rawPath(a, sizeof a, k); rawPath(b, sizeof b, k - 1);
    if (!has(a)) break;
    LittleFS.rename(a, b);
  }
  return true;
}
void LittleFsSlideStore::clear() {
  for (int i = 0; i < SLIDE_MAX; i++) {
    char r[24], t[24]; rawPath(r, sizeof r, i); tmpPath(t, sizeof t, i);
    rmIf(r); rmIf(t);
  }
}
