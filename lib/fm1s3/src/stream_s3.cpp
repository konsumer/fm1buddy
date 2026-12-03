// 2 TURN's stream (hal.h): a TinyUSB host class driver of our own for its vendor interface, one bulk OUT endpoint.
// Two buffers in turn: each is 4 KiB, 64 packets (a transfer counts at most 127: hal.h STORAGE_IO_MAX). The FM-1 NAKs
// while it has no room, and the USB core tries again by itself.
#include <Arduino.h>

#include <atomic>

#include "board.h"
#include "hal.h"
#include "tusb.h"
// (after tusb.h)
#include "host/usbh_pvt.h"

#define PART 4096

static struct {
  uint8_t daddr;  // 0: none
  uint8_t itf, ep;
  bool ready;  // configured
} out;

static std::atomic<bool> want{false};
static std::atomic<uint32_t> bytes{0}, errors{0}, worst{0}, startMs{0}, endMs{0};
static bool running, busy;  // (the host task's)
static uint32_t seq, sentAt, saidAt;
static uint32_t part[2][PART / 4] __attribute__((aligned(4)));  // (internal RAM: the host's DMA reads it)
static uint8_t next;

static bool drvInit() {
  return true;
}

static bool drvDeinit() {
  return true;
}

static uint16_t drvOpen(uint8_t, uint8_t daddr, const tusb_desc_interface_t* itf, uint16_t maxLen) {
  if (itf->bInterfaceClass != 0xFF || itf->bInterfaceSubClass != 0x32 || itf->bInterfaceProtocol != 0x54 || out.daddr ||
      itf->bNumEndpoints != 1 || maxLen < 16) {
    return 0;
  }
  const tusb_desc_endpoint_t* ep = (const tusb_desc_endpoint_t*)((const uint8_t*)itf + itf->bLength);
  if (ep->bDescriptorType != TUSB_DESC_ENDPOINT || ep->bmAttributes.xfer != TUSB_XFER_BULK ||
      tu_edpt_dir(ep->bEndpointAddress) != TUSB_DIR_OUT || !tuh_edpt_open(daddr, ep)) {
    return 0;
  }
  out.daddr = daddr, out.itf = itf->bInterfaceNumber, out.ep = ep->bEndpointAddress, out.ready = false;
  running = busy = false;
  hal::log("stream: device %u, interface %u, endpoint %02X", daddr, out.itf, out.ep);
  return itf->bLength + ep->bLength;
}

static bool drvSetConfig(uint8_t daddr, uint8_t itf) {
  if (daddr == out.daddr && itf == out.itf) {
    out.ready = true;
  }
  usbh_driver_set_config_complete(daddr, itf);
  return true;
}

// the test's packets: a count, its complement, and words made of it (2 TURN checks them)
static void fill(uint32_t* p) {
  for (int k = 0; k < PART / 64; k++, p += 16, seq++) {
    p[0] = seq;
    p[1] = ~seq;
    for (uint32_t i = 2; i < 16; i++) {
      p[i] = seq * 2654435761u + i;
    }
  }
}

static void send() {
  if (!usbh_edpt_claim(out.daddr, out.ep)) {
    return;  // (tried again from streamPoll)
  }
  sentAt = millis();
  if (!usbh_edpt_xfer(out.daddr, out.ep, (uint8_t*)part[next], PART)) {
    usbh_edpt_release(out.daddr, out.ep);
    errors++;
    return;
  }
  busy = true;
  next ^= 1;
}

static bool drvXfer(uint8_t daddr, uint8_t ep, xfer_result_t result, uint32_t n) {
  if (daddr != out.daddr || ep != out.ep) {
    return false;
  }
  uint32_t ms = millis() - sentAt;
  busy = false;
  if (result != XFER_RESULT_SUCCESS || n != PART) {
    errors++;
    hal::log("stream: a transfer failed (%d, %u bytes): stopped", (int)result, (unsigned)n);
    want = false;
    return true;
  }
  bytes += n;
  if (ms > worst) {
    worst = ms;
  }
  if (running && want) {
    send();            // the other one, ready since the last
    fill(part[next]);  // and this one again
  }
  return true;
}

static void drvClose(uint8_t daddr) {
  if (daddr == out.daddr) {
    hal::log("stream: device %u went", daddr);
    out = {};
    running = busy = false;
    want = false;
  }
}

static const usbh_class_driver_t driver = {"STREAM", drvInit, drvDeinit, drvOpen, drvSetConfig, drvXfer, drvClose};

namespace board {
const usbh_class_driver_t* streamDriver() {
  return &driver;
}
}  // namespace board

static void say(const char* what) {
  uint32_t ms = millis() - startMs;
  hal::log("stream: %s: %u KB in %u s, %u KB/s, longest 4 KB %u ms, %u errors", what, (unsigned)(bytes / 1024),
           (unsigned)(ms / 1000), (unsigned)(ms ? (uint64_t)bytes * 1000 / 1024 / ms : 0), (unsigned)worst.load(),
           (unsigned)errors.load());
}

// the host task, every turn
void board::streamPoll() {
  if (!out.daddr || !out.ready) {
    return;
  }
  if (want && !running && !busy) {
    seq = 0;
    next = 0;
    fill(part[0]);
    fill(part[1]);
    bytes = errors = worst = 0;
    startMs = saidAt = millis();
    running = true;
  }
  if (!want && running) {
    running = false;
    endMs = millis();
    say("stopped");
  }
  if (running && !busy) {
    send();
  }
  if (running && millis() - saidAt >= 10000) {
    saidAt = millis();
    say("going");
  }
}

void hal::streamStats(StreamStats& s) {
  s.there = out.daddr && out.ready;
  s.on = running;
  s.bytes = bytes;
  s.errors = errors;
  s.worst = worst;
  s.ms = (running ? millis() : endMs.load()) - startMs;
}

void hal::streamTest(bool on) {
  want = on;
}
