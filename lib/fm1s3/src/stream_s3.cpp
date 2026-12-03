// 2 TURN's stream (hal.h): a TinyUSB host class driver of our own for its vendor interface: bulk OUT (messages to it) and
// bulk IN (64-byte packets from it). What's sent goes through a ring, up to 4 KiB (64 packets) a transfer: a transfer
// counts at most 127 (hal.h STORAGE_IO_MAX). The FM-1 NAKs while it has no room, and the USB core tries again by itself.
#include <Arduino.h>
#include <string.h>

#include <atomic>

#include "board.h"
#include "hal.h"
#include "port.h"
#include "tusb.h"
// (after tusb.h)
#include "host/usbh_pvt.h"

#define PART 4096
#define RING 16384
#define IN_N 16  // packets that came, waiting

static struct {
  uint8_t daddr;  // 0: none
  uint8_t itf, out, in;
  bool ready;  // configured
} dev;

static std::atomic<uint32_t> there{0};  // (hal::streamThere)
static uint32_t times;
static uint8_t* ring;  // (made the first time one comes)
static std::atomic<uint32_t> ringW{0}, ringR{0};
static uint8_t came[IN_N][64];
static std::atomic<uint32_t> cameW{0}, cameR{0};
static bool outBusy, inBusy;  // (the host task's)
// (internal RAM: the host's DMA)
static uint8_t part[PART] __attribute__((aligned(4)));
static uint8_t inBuf[64] __attribute__((aligned(4)));
static uint32_t bytes, errors, worst, sentAt;

static bool drvInit() {
  return true;
}

static bool drvDeinit() {
  return true;
}

static uint16_t drvOpen(uint8_t, uint8_t daddr, const tusb_desc_interface_t* itf, uint16_t maxLen) {
  if (itf->bInterfaceClass != 0xFF || itf->bInterfaceSubClass != 0x32 || itf->bInterfaceProtocol != 0x54 || dev.daddr ||
      itf->bNumEndpoints != 2 || maxLen < itf->bLength + 14) {
    return 0;
  }
  uint16_t len = itf->bLength;
  const uint8_t* p = (const uint8_t*)itf + len;
  uint8_t in = 0, out = 0;
  for (int k = 0; k < 2; k++, len += 7, p += 7) {
    const tusb_desc_endpoint_t* ep = (const tusb_desc_endpoint_t*)p;
    if (ep->bLength != 7 || ep->bDescriptorType != TUSB_DESC_ENDPOINT || ep->bmAttributes.xfer != TUSB_XFER_BULK ||
        !tuh_edpt_open(daddr, ep)) {
      return 0;
    }
    (tu_edpt_dir(ep->bEndpointAddress) == TUSB_DIR_IN ? in : out) = ep->bEndpointAddress;
  }
  if (!in || !out) {
    return 0;
  }
  if (!ring) {
    ring = (uint8_t*)bigAlloc(RING);
  }
  if (!ring) {
    return 0;
  }
  dev.daddr = daddr, dev.itf = itf->bInterfaceNumber, dev.in = in, dev.out = out, dev.ready = false;
  outBusy = inBusy = false;
  bytes = errors = worst = 0;
  hal::log("stream: device %u, interface %u, endpoints %02X %02X", daddr, dev.itf, dev.out, dev.in);
  return len;
}

static bool drvSetConfig(uint8_t daddr, uint8_t itf) {
  if (daddr == dev.daddr && itf == dev.itf) {
    dev.ready = true;
    ringR = ringW.load();  // (nothing from before)
    cameR = cameW.load();
    there = ++times;
  }
  usbh_driver_set_config_complete(daddr, itf);
  return true;
}

static void sendMore() {
  uint32_t r = ringR, n = ringW - r;
  if (outBusy || !n) {
    return;
  }
  n = n < PART ? n : PART;
  uint32_t at = r % RING, first = n < RING - at ? n : RING - at;
  memcpy(part, ring + at, first);
  memcpy(part + first, ring, n - first);
  if (!usbh_edpt_claim(dev.daddr, dev.out)) {
    return;  // (tried again from streamPoll)
  }
  sentAt = millis();
  if (!usbh_edpt_xfer(dev.daddr, dev.out, part, n)) {
    usbh_edpt_release(dev.daddr, dev.out);
    errors++;
    return;
  }
  outBusy = true;
  ringR = r + n;
}

static void askMore() {
  if (!inBusy && cameW - cameR < IN_N && usbh_edpt_claim(dev.daddr, dev.in)) {
    inBusy = usbh_edpt_xfer(dev.daddr, dev.in, inBuf, sizeof inBuf);
    if (!inBusy) {
      usbh_edpt_release(dev.daddr, dev.in);
    }
  }
}

static bool drvXfer(uint8_t daddr, uint8_t ep, xfer_result_t result, uint32_t n) {
  if (daddr != dev.daddr) {
    return false;
  }
  if (result != XFER_RESULT_SUCCESS && errors++ < 5) {
    hal::log("stream: a transfer failed (%02X: %d, %u bytes)", ep, (int)result, (unsigned)n);
  }
  if (ep == dev.out) {
    outBusy = false;
    bytes += n;
    uint32_t ms = millis() - sentAt;
    worst = ms > worst ? ms : worst;
    sendMore();
    return true;
  }
  if (ep == dev.in) {
    inBusy = false;
    if (result == XFER_RESULT_SUCCESS && n == sizeof inBuf) {
      memcpy(came[cameW % IN_N], inBuf, sizeof inBuf);
      cameW++;
    }
    if (result == XFER_RESULT_SUCCESS) {
      askMore();
    }
    return true;
  }
  return false;
}

static void drvClose(uint8_t daddr) {
  if (daddr == dev.daddr) {
    hal::log("stream: device %u went (%u KB sent, longest send %u ms, %u errors)", daddr, (unsigned)(bytes / 1024),
             (unsigned)worst, (unsigned)errors);
    there = 0;
    dev = {};
    outBusy = inBusy = false;
  }
}

static const usbh_class_driver_t driver = {"STREAM", drvInit, drvDeinit, drvOpen, drvSetConfig, drvXfer, drvClose};

namespace board {
const usbh_class_driver_t* streamDriver() {
  return &driver;
}
}  // namespace board

// the host task, every turn
void board::streamPoll() {
  if (dev.daddr && dev.ready && errors < 100) {
    sendMore();
    askMore();
  }
}

uint32_t hal::streamThere() {
  return there;
}

bool hal::streamSend(const void* p, uint32_t n) {
  uint32_t w = ringW;
  if (!there || RING - (w - ringR) < n) {
    return false;
  }
  uint32_t at = w % RING, first = n < RING - at ? n : RING - at;
  memcpy(ring + at, p, first);
  memcpy(ring, (const uint8_t*)p + first, n - first);
  ringW = w + n;
  return true;
}

bool hal::streamRecv(uint8_t b[64]) {
  uint32_t r = cameR;
  if (r == cameW) {
    return false;
  }
  memcpy(b, came[r % IN_N], 64);
  cameR = r + 1;
  return true;
}
