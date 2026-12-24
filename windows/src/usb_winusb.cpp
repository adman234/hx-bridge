// usbhost.h on Windows: the Stomp XL's vendor interface (USB\VID_0E41&PID_4253&MI_00) through the
// WinUSB driver that Line 6's driver package already binds to it (l6winusb.inf), so the audio
// driver and HX Edit stay installed and nothing has to be swapped with Zadig.
//
// WinUSB lets one program open the interface at a time. While HX Edit has it, CreateFile fails with
// "access denied": busy() reports that and service() keeps trying once a second. release() lets go
// of it on purpose (the page's Release button, or HX Edit starting) until takeBack().
//
// The PC talks to the Stomp at high speed: 512-byte bulk packets (usbh::maxPacket), so the protocol
// sends 492 data bytes per packet instead of the ESP32's 44 (see the bridge task).
#include <windows.h>
#include <setupapi.h>
#include <winusb.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

#include "log.h"
#include "platform_win.h"
#include "usbhost.h"

namespace usbh {

// DeviceInterfaceGUIDs from Line 6's l6winusb.inf (HX Stomp XL, interface 0).
static const GUID LINE6_WINUSB = {0xFD7BDAAB, 0x7D76, 0xB4C8, {0xB9, 0xBE, 0x20, 0x9C, 0x74, 0x72, 0x94, 0xD0}};
static const UCHAR EP_OUT = 0x01, EP_IN = 0x81;
static const int NREADS = 4;  // IN transfers kept pending
static const size_t QUEUE_MAX = 256;

static HANDLE devFile = INVALID_HANDLE_VALUE;
static WINUSB_INTERFACE_HANDLE wu = nullptr;
static HANDLE outEvent = nullptr;
static std::thread reader;
static std::atomic<bool> claimed{false}, gone{false}, stopping{false}, relReq{false}, relState{false}, isBusy{false},
    isPresent{false};
static bool detachPending = false, recovering = false;
static uint16_t mps = 512;
static std::atomic<uint32_t> lastTry{0};
static std::atomic<uint32_t> inPackets{0}, dropped{0};
static std::mutex qm;
static std::condition_variable qcv;
static std::deque<Pkt> q;
static DWORD lastOpenErr = 0;

// The last transfers in both directions, written to the log when the Stomp stops taking packets, so a
// lock-up can be explained afterwards.
struct Trace {
  uint32_t ms;
  uint16_t len;
  char dir;  // '<' from the Stomp, '>' to it, 'x' a send that timed out
  uint8_t head[24];
};
static const int TRACE_N = 60;
static Trace trace[TRACE_N];
static uint32_t traceN = 0;
static std::mutex tm_;
static std::atomic<uint32_t> lastIn{0};

static void note(char dir, const uint8_t *d, size_t n) {
  std::lock_guard<std::mutex> l(tm_);
  Trace &t = trace[traceN++ % TRACE_N];
  t = Trace{(uint32_t)millis(), (uint16_t)n, dir, {}};
  memcpy(t.head, d, n < sizeof t.head ? n : sizeof t.head);
}

static void dumpTrace() {
  std::lock_guard<std::mutex> l(tm_);
  uint32_t now = millis();
  logf("usb: the last transfers (ms ago, direction, bytes, first bytes):");
  for (uint32_t i = traceN > TRACE_N ? traceN - TRACE_N : 0; i < traceN; i++) {
    const Trace &t = trace[i % TRACE_N];
    char hex[3 * sizeof t.head + 1] = "";
    for (size_t k = 0; k < sizeof t.head && k < t.len; k++) snprintf(hex + 3 * k, 4, "%02x ", t.head[k]);
    logf("  -%5u %c %3u  %s", (unsigned)(now - t.ms), t.dir, t.len, hex);
  }
}

static std::wstring findDevice() {
  std::wstring found;
  HDEVINFO h = SetupDiGetClassDevsW(&LINE6_WINUSB, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
  if (h == INVALID_HANDLE_VALUE) return found;
  SP_DEVICE_INTERFACE_DATA did{sizeof did};
  for (DWORD i = 0; found.empty() && SetupDiEnumDeviceInterfaces(h, nullptr, &LINE6_WINUSB, i, &did); i++) {
    DWORD need = 0;
    SetupDiGetDeviceInterfaceDetailW(h, &did, nullptr, 0, &need, nullptr);
    if (!need) continue;
    std::string buf(need, '\0');
    auto *det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)&buf[0];
    det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
    if (!SetupDiGetDeviceInterfaceDetailW(h, &did, det, need, nullptr, nullptr)) continue;
    std::wstring p = det->DevicePath;
    std::wstring lp = p;
    for (auto &c : lp) c = towlower(c);
    if (lp.find(L"vid_0e41") != std::wstring::npos) found = p;
  }
  SetupDiDestroyDeviceInfoList(h);
  return found;
}

static void readerLoop() {
  static uint8_t buf[NREADS][XFER_SIZE];
  OVERLAPPED ov[NREADS] = {};
  for (int i = 0; i < NREADS; i++) ov[i].hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  auto submit = [&](int i) {
    ResetEvent(ov[i].hEvent);
    if (WinUsb_ReadPipe(wu, EP_IN, buf[i], XFER_SIZE, nullptr, &ov[i])) return true;  // completed at once: GetOverlappedResult picks it up
    return GetLastError() == ERROR_IO_PENDING;
  };
  bool ok = true;
  for (int i = 0; i < NREADS && ok; i++) ok = submit(i);
  for (int i = 0; ok && !stopping;) {
    DWORD n = 0;
    if (!WinUsb_GetOverlappedResult(wu, &ov[i], &n, TRUE)) {
      DWORD e = GetLastError();
      if (!stopping) logf("usb: IN transfer ended with error %lu", e);
      break;
    }
    inPackets++;
    lastIn = millis();
    note('<', buf[i], n);
    {
      std::lock_guard<std::mutex> l(qm);
      if (q.size() >= QUEUE_MAX) dropped++;
      else {
        q.emplace_back();
        q.back().len = (uint16_t)n;
        memcpy(q.back().data, buf[i], n);
      }
    }
    qcv.notify_one();
    if (!submit(i)) {
      if (!stopping) logf("usb: IN submit failed: %lu", GetLastError());
      break;
    }
    i = (i + 1) % NREADS;
  }
  if (!stopping) gone = true;  // the device went away (or the pipe broke): the bridge task closes it
  WinUsb_AbortPipe(wu, EP_IN);
  for (int i = 0; i < NREADS; i++) {
    DWORD n;
    WinUsb_GetOverlappedResult(wu, &ov[i], &n, TRUE);
    CloseHandle(ov[i].hEvent);
  }
}

static void closeDevice() {
  claimed = false;
  stopping = true;
  if (wu) WinUsb_AbortPipe(wu, EP_IN);
  if (reader.joinable()) reader.join();
  if (wu) WinUsb_Free(wu);
  wu = nullptr;
  if (devFile != INVALID_HANDLE_VALUE) CloseHandle(devFile);
  devFile = INVALID_HANDLE_VALUE;
  stopping = false;
  gone = false;
  std::lock_guard<std::mutex> l(qm);
  q.clear();
}

static bool openDevice() {
  std::wstring path = findDevice();
  isPresent = !path.empty();
  if (path.empty()) {
    isBusy = false;
    lastOpenErr = 0;
    return false;
  }
  devFile = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
  if (devFile == INVALID_HANDLE_VALUE) {
    DWORD e = GetLastError();
    bool busyNow = e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION;
    if (e != lastOpenErr) {
      if (busyNow) logf("usb: the Stomp is open in another program%s; waiting for it to let go", win::hxEditRunning() ? " (HX Edit)" : "");
      else logf("usb: could not open the Stomp: error %lu", e);
    }
    lastOpenErr = e;
    isBusy = busyNow;
    return false;
  }
  if (!WinUsb_Initialize(devFile, &wu)) {
    DWORD e = GetLastError();
    if (e != lastOpenErr) logf("usb: WinUsb_Initialize failed: error %lu", e);
    lastOpenErr = e;
    isBusy = e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION;
    CloseHandle(devFile);
    devFile = INVALID_HANDLE_VALUE;
    wu = nullptr;
    return false;
  }
  lastOpenErr = 0;
  isBusy = false;
  USB_INTERFACE_DESCRIPTOR ifd{};
  bool outOk = false, inOk = false;
  if (WinUsb_QueryInterfaceSettings(wu, 0, &ifd)) {
    for (UCHAR i = 0; i < ifd.bNumEndpoints; i++) {
      WINUSB_PIPE_INFORMATION pi{};
      if (!WinUsb_QueryPipe(wu, 0, i, &pi) || pi.PipeType != UsbdPipeTypeBulk) continue;
      if (pi.PipeId == EP_OUT) outOk = true, mps = pi.MaximumPacketSize;
      if (pi.PipeId == EP_IN) inOk = true;
    }
  }
  if (!outOk || !inOk) {
    logf("usb: vendor interface (bulk 0x01/0x81) not offered");
    WinUsb_Free(wu);
    wu = nullptr;
    CloseHandle(devFile);
    devFile = INVALID_HANDLE_VALUE;
    return false;
  }
  UCHAR speed = 0;
  ULONG len = sizeof speed;
  WinUsb_QueryDeviceInformation(wu, DEVICE_SPEED, &len, &speed);
  // Stay awake while the bridge has it (the driver allows selective suspend after 5 s idle).
  UCHAR off = 0;
  WinUsb_SetPowerPolicy(wu, AUTO_SUSPEND, sizeof off, &off);
  // CLEAR_FEATURE(ENDPOINT_HALT) on both pipes: resets the data toggles on both sides (see usbhost.cpp),
  // then drop anything an earlier owner left unread.
  BOOL r1 = WinUsb_ResetPipe(wu, EP_OUT), r2 = WinUsb_ResetPipe(wu, EP_IN);
  WinUsb_FlushPipe(wu, EP_IN);
  logf("usb: HX Stomp XL opened through WinUSB, %s speed, %u B packets; endpoint toggles reset: OUT %s, IN %s",
       speed == HighSpeed ? "high" : speed == FullSpeed ? "full" : "low", mps, r1 ? "ok" : "failed", r2 ? "ok" : "failed");
  {
    std::lock_guard<std::mutex> l(qm);
    q.clear();
  }
  gone = false;
  stopping = false;
  claimed = true;
  reader = std::thread(readerLoop);
  SetThreadPriority(reader.native_handle(), THREAD_PRIORITY_HIGHEST);
  logf("usb: vendor interface claimed");
  return true;
}

void begin() {
  outEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  logf("usb: waiting for the Stomp (WinUSB, Line 6 driver)");
}

Event service() {
  if (detachPending) {
    detachPending = false;
    return DETACHED;
  }
  if (claimed && gone) {
    closeDevice();
    if (recovering) {
      recovering = false;
      logf("usb: reconnecting to the Stomp");
      lastTry = millis() - 700;  // give it a moment, then open again
      return RESET;
    }
    logf("usb: device unplugged (or the pipe broke)");
    recovering = false;
    return DETACHED;
  }
  if (claimed) return NONE;
  if (relState) {
    static uint32_t lastLook = 0;  // still say whether a Stomp is plugged in
    if (millis() - lastLook > 2000) {
      lastLook = millis();
      isPresent = !findDevice().empty();
    }
    return NONE;
  }
  if (lastTry && millis() - lastTry < 1000) return NONE;
  lastTry = millis();
  return openDevice() ? ATTACHED : NONE;
}

bool ready() { return claimed && !gone; }

void recover(const char *why);

bool send(const uint8_t *d, size_t n) {
  if (!ready() || n > XFER_SIZE) return false;
  OVERLAPPED o{};
  o.hEvent = outEvent;
  ResetEvent(outEvent);
  if (!WinUsb_WritePipe(wu, EP_OUT, (PUCHAR)d, (ULONG)n, nullptr, &o) && GetLastError() != ERROR_IO_PENDING) {
    DWORD e = GetLastError();
    logf("usb: OUT submit failed: %lu", e);
    if (e == ERROR_BAD_COMMAND || e == ERROR_DEVICE_NOT_CONNECTED || e == ERROR_GEN_FAILURE) gone = true;
    return false;
  }
  if (WaitForSingleObject(outEvent, 2000) != WAIT_OBJECT_0) {
    // The Stomp is NAKing: cancel the transfer so later sends don't queue up behind it.
    WinUsb_AbortPipe(wu, EP_OUT);
    DWORD k;
    WinUsb_GetOverlappedResult(wu, &o, &k, TRUE);
    note('x', d, n);
    logf("usb: OUT timed out; cancelled (nothing received for %u ms)", (unsigned)(millis() - lastIn));
    static uint32_t dumped = 0;
    if (!dumped || millis() - dumped > 60000) {
      dumped = millis();
      dumpTrace();
    }
    recover("it stopped taking data");
    return false;
  }
  DWORD done = 0;
  if (!WinUsb_GetOverlappedResult(wu, &o, &done, FALSE) || done != n) {
    logf("usb: OUT failed: error %lu (%lu of %u B)", GetLastError(), done, (unsigned)n);
    return false;
  }
  note('>', d, n);
  return true;
}

bool recv(Pkt &p, uint32_t ms) {
  std::unique_lock<std::mutex> l(qm);
  if (!qcv.wait_for(l, std::chrono::milliseconds(ms), [] { return !q.empty(); })) return false;
  p = q.front();
  q.pop_front();
  return true;
}

void stats(uint32_t &in, uint32_t &drop) {
  in = inPackets;
  drop = dropped;
}

uint16_t maxPacket() { return mps; }

void recover(const char *why) {
  if (!claimed || gone) return;
  logf("usb: recovering: %s", why);
  recovering = true;
  gone = true;
}

bool releaseRequested() { return relReq; }

void release() {
  relReq = false;
  relState = true;
  if (claimed) {
    closeDevice();
    detachPending = true;
    logf("usb: released the Stomp for HX Edit");
  }
}

void requestRelease() {
  if (claimed) relReq = true;  // the bridge task closes the channels first, then calls release()
  else relState = true;
}

void takeBack() {
  relReq = false;
  if (relState) logf("usb: taking the Stomp back");
  relState = false;
  lastTry = 0;
}

bool released() { return relState || relReq; }
bool busy() { return isBusy; }
bool present() { return isPresent || claimed; }

}  // namespace usbh
