#include "usbhost.h"

#include "log.h"
#include "usb/usb_host.h"

namespace usbh {

static const uint16_t LINE6_VID = 0x0E41;
static const uint8_t EP_OUT = 0x01, EP_IN = 0x81, HX_IFACE = 0;

static usb_host_client_handle_t client;
static usb_device_handle_t dev = nullptr;
static volatile uint8_t newDevAddr = 0;
static volatile bool devGone = false;
static volatile bool recovering = false;
static uint8_t devAddr = 0, reopenTries = 0;
static QueueHandle_t inQ;
static SemaphoreHandle_t outDone;
static usb_transfer_t *inXfer = nullptr, *outXfer = nullptr;
static volatile usb_transfer_status_t outStatus;
static volatile bool claimed = false, inPending = false;
static volatile uint32_t inPackets = 0, dropped = 0;

static void clientEvent(const usb_host_client_event_msg_t *msg, void *) {
  if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) newDevAddr = msg->new_dev.address;
  else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) devGone = true;
}

static void libTask(void *) {
  for (;;) {
    uint32_t flags;
    usb_host_lib_handle_events(portMAX_DELAY, &flags);
  }
}

static void clientTask(void *) {
  for (;;) usb_host_client_handle_events(client, portMAX_DELAY);
}

static void inDone(usb_transfer_t *t) {
  if (t->status == USB_TRANSFER_STATUS_COMPLETED) {
    inPackets++;
    static Pkt p;  // only this callback (client task) touches it
    p.len = t->actual_num_bytes;
    memcpy(p.data, t->data_buffer, p.len);
    if (xQueueSend(inQ, &p, 0) != pdTRUE) dropped++;
    if (!devGone && claimed && usb_host_transfer_submit(t) == ESP_OK) return;
  } else {
    logf("usb: IN transfer ended with status %d", (int)t->status);
  }
  inPending = false;
}

static void outCb(usb_transfer_t *t) {
  outStatus = t->status;
  xSemaphoreGive(outDone);
}

// CLEAR_FEATURE(ENDPOINT_HALT) on one endpoint. Besides clearing a halt, it resets the device's
// data toggle for that endpoint to DATA0. The Stomp keeps its bulk toggles across our
// re-enumeration (the bridge restarting while the Stomp stays powered), so without this the
// fresh host pipes start at DATA0 while the Stomp may be at DATA1: then each side silently drops
// the other's packets (seen once: OUT transfers completed, nothing ever came back).
static bool clearHalt(uint8_t ep) {
  usb_transfer_t *x;
  if (usb_host_transfer_alloc(64, 0, &x) != ESP_OK) return false;
  static const uint8_t setup[8] = {0x02, 0x01, 0x00, 0x00, 0, 0, 0, 0};  // endpoint, CLEAR_FEATURE, HALT
  memcpy(x->data_buffer, setup, 8);
  x->data_buffer[4] = ep;
  x->num_bytes = 8;
  x->device_handle = dev;
  x->bEndpointAddress = 0;
  x->callback = outCb;
  xSemaphoreTake(outDone, 0);
  bool ok = usb_host_transfer_submit_control(client, x) == ESP_OK &&
            xSemaphoreTake(outDone, pdMS_TO_TICKS(500)) == pdTRUE && outStatus == USB_TRANSFER_STATUS_COMPLETED;
  usb_host_transfer_free(x);
  return ok;
}

void begin() {
  inQ = xQueueCreate(48, sizeof(Pkt));
  outDone = xSemaphoreCreateBinary();
  usb_host_config_t hc = {};
  hc.intr_flags = ESP_INTR_FLAG_LEVEL1;
  esp_err_t e = usb_host_install(&hc);
  if (e != ESP_OK) logf("usb: host install failed: %s", esp_err_to_name(e));
  xTaskCreatePinnedToCore(libTask, "usblib", 4096, nullptr, 20, nullptr, 0);
  usb_host_client_config_t cc = {};
  cc.is_synchronous = false;
  cc.max_num_event_msg = 8;
  cc.async.client_event_callback = clientEvent;
  e = usb_host_client_register(&cc, &client);
  if (e != ESP_OK) logf("usb: client register failed: %s", esp_err_to_name(e));
  xTaskCreatePinnedToCore(clientTask, "usbclient", 4096, nullptr, 15, nullptr, 0);
  logf("usb: host ready, waiting for the Stomp");
}

static void strDesc(char *out, size_t n, const usb_str_desc_t *s) {
  size_t k = 0;
  if (s)
    for (int i = 0; i < (s->bLength - 2) / 2 && k + 1 < n; i++) out[k++] = (char)s->wData[i];
  out[k] = 0;
}

static void closeDevice() {
  claimed = false;
  if (dev) {
    if (inPending && !devGone) {  // still plugged in (recover): cancel the pending IN transfer
      usb_host_endpoint_halt(dev, EP_IN);
      usb_host_endpoint_flush(dev, EP_IN);
      for (int i = 0; i < 20 && inPending; i++) delay(10);
      usb_host_endpoint_clear(dev, EP_IN);
    }
    // Let the pending IN transfer finish (it ends with an error once the device is gone).
    for (int i = 0; i < 50 && inPending; i++) delay(10);
    usb_host_interface_release(client, dev, HX_IFACE);
    if (!inPending && inXfer) usb_host_transfer_free(inXfer);
    if (outXfer) usb_host_transfer_free(outXfer);
    inXfer = outXfer = nullptr;
    usb_host_device_close(client, dev);
    dev = nullptr;
  }
  xQueueReset(inQ);
}

static bool openDevice(uint8_t addr) {
  esp_err_t e = usb_host_device_open(client, addr, &dev);
  if (e != ESP_OK) {
    logf("usb: device_open failed: %s", esp_err_to_name(e));
    dev = nullptr;
    return false;
  }
  devAddr = addr;
  usb_device_info_t info;
  usb_host_device_info(dev, &info);
  const usb_device_desc_t *dd;
  usb_host_get_device_descriptor(dev, &dd);
  char man[32], prod[40];
  strDesc(man, sizeof man, info.str_desc_manufacturer);
  strDesc(prod, sizeof prod, info.str_desc_product);
  logf("usb: device %04X:%04X \"%s %s\" at address %d, %s speed", dd->idVendor, dd->idProduct, man, prod, addr,
       info.speed == USB_SPEED_FULL ? "full" : "low");
  if (dd->idVendor != LINE6_VID) {
    logf("usb: not a Line 6 device; ignoring it");
    usb_host_device_close(client, dev);
    dev = nullptr;
    return false;
  }
  const usb_config_desc_t *cd;
  usb_host_get_active_config_descriptor(dev, &cd);
  const uint8_t *d = (const uint8_t *)cd;
  bool vendorOk = false;
  int curIf = -1, curAlt = -1;
  for (int i = 0; i < cd->wTotalLength && d[i] >= 2; i += d[i]) {
    if (d[i + 1] == 0x04) curIf = d[i + 2], curAlt = d[i + 3];
    else if (d[i + 1] == 0x05 && curIf == HX_IFACE && curAlt == 0 && (d[i + 3] & 3) == 2 &&
             (d[i + 2] == EP_IN || d[i + 2] == EP_OUT))
      vendorOk = true;
  }
  if (!vendorOk) {
    logf("usb: vendor interface (if0, bulk 0x01/0x81) not offered");
    usb_host_device_close(client, dev);
    dev = nullptr;
    return false;
  }
  e = usb_host_interface_claim(client, dev, HX_IFACE, 0);
  if (e != ESP_OK) {
    logf("usb: claim if0 failed: %s", esp_err_to_name(e));
    usb_host_device_close(client, dev);
    dev = nullptr;
    return false;
  }
  bool c1 = clearHalt(EP_OUT), c2 = clearHalt(EP_IN);
  logf("usb: endpoint toggles reset: OUT %s, IN %s", c1 ? "ok" : "failed", c2 ? "ok" : "failed");
  usb_host_transfer_alloc(XFER_SIZE, 0, &inXfer);
  usb_host_transfer_alloc(XFER_SIZE, 0, &outXfer);
  inXfer->device_handle = outXfer->device_handle = dev;
  inXfer->bEndpointAddress = EP_IN;
  inXfer->num_bytes = XFER_SIZE;
  inXfer->callback = inDone;
  outXfer->bEndpointAddress = EP_OUT;
  outXfer->callback = outCb;
  xQueueReset(inQ);
  claimed = true;
  inPending = true;
  e = usb_host_transfer_submit(inXfer);
  if (e != ESP_OK) {
    logf("usb: IN submit failed: %s", esp_err_to_name(e));
    inPending = false;
    closeDevice();
    return false;
  }
  logf("usb: vendor interface claimed");
  return true;
}

Event service() {
  if (recovering && !devGone) {
    recovering = false;
    if (claimed) {
      uint8_t a = devAddr;
      closeDevice();
      logf("usb: reconnecting to the Stomp");
      reopenTries = 10;
      newDevAddr = a;  // still plugged in: the next call opens it again, which resets both endpoints
      return DETACHED;
    }
  }
  if (devGone) {
    devGone = recovering = false;
    reopenTries = 0;
    bool was = claimed;
    closeDevice();
    logf("usb: device unplugged");
    if (was) return DETACHED;
  }
  if (newDevAddr) {
    uint8_t a = newDevAddr;
    newDevAddr = 0;
    if (dev) closeDevice();
    if (openDevice(a)) {
      reopenTries = 0;
      return ATTACHED;
    }
    if (reopenTries > 0 && !devGone) {  // after recover() it is still plugged in: try again
      reopenTries--;
      delay(500);
      newDevAddr = a;
    }
  }
  return NONE;
}

bool ready() { return claimed && !devGone && !recovering; }

void recover(const char *why) {
  if (!claimed || recovering) return;
  logf("usb: recovering: %s", why);
  recovering = true;
}

bool send(const uint8_t *d, size_t n) {
  if (!ready() || n > XFER_SIZE) return false;
  memcpy(outXfer->data_buffer, d, n);
  outXfer->num_bytes = n;
  xSemaphoreTake(outDone, 0);
  esp_err_t e = usb_host_transfer_submit(outXfer);
  if (e != ESP_OK) {
    logf("usb: OUT submit failed: %s", esp_err_to_name(e));
    return false;
  }
  if (xSemaphoreTake(outDone, pdMS_TO_TICKS(2000)) != pdTRUE) {
    // The Stomp is NAKing. Cancel the transfer, or it stays in flight and every later submit
    // fails with ESP_ERR_NOT_FINISHED.
    esp_err_t h = usb_host_endpoint_halt(dev, EP_OUT);
    esp_err_t f = usb_host_endpoint_flush(dev, EP_OUT);
    bool done = xSemaphoreTake(outDone, pdMS_TO_TICKS(200)) == pdTRUE;
    esp_err_t c = usb_host_endpoint_clear(dev, EP_OUT);
    logf("usb: OUT timed out; cancelled (halt %s, flush %s, %s, clear %s)", esp_err_to_name(h), esp_err_to_name(f),
         done ? "callback" : "no callback", esp_err_to_name(c));
    // The clear above reset only this side's data toggle, so the endpoints have to start over.
    recover("it stopped taking data");
    return false;
  }
  if (outStatus != USB_TRANSFER_STATUS_COMPLETED) {
    logf("usb: OUT status %d", (int)outStatus);
    return false;
  }
  return true;
}

bool recv(Pkt &p, uint32_t ms) { return xQueueReceive(inQ, &p, pdMS_TO_TICKS(ms)) == pdTRUE; }

void stats(uint32_t &in, uint32_t &drop) {
  in = inPackets;
  drop = dropped;
}

uint16_t maxPacket() { return 64; }
bool releaseRequested() { return false; }
void release() {}

}  // namespace usbh
