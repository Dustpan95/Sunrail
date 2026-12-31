#pragma once
#include "Protocol.h"

// One transaction owns UART2 between normal polls. No command queue or replay.
// Allow only the software switch and an explicitly commissioned 100/30 limit.
struct ChargerControl {
  enum Step { Idle, Identify, Ping, Mask, Mode, State, Fault, Reason, Network, Limit, Write, Verify };
  Step step = Idle;
  uint16_t limit = 0; // tenths of an amp, zero selects a switch transaction
  uint64_t lastLimitWrite = 0;
  char frame[16] = {};
  bool verified = false, inFlight = false, written = false, enable = false;
  uint64_t started = 0, dispatched = 0;
  const char *status = "No command since startup.";

  static bool supported(uint16_t pid) {
    return pid == 0xA056 || pid == 0xA07E;
  }
  static bool switchSupported(uint16_t pid) {
    return supported(pid) || pid == 0xA058;
  }
  bool busy() const { return step != Idle; }
  bool start(bool on, uint64_t now) {
    if (busy() || (started && now - started < 5000))
      return false;
    started = now;
    enable = on;
    limit = 0;
    verified = written = inFlight = false;
    step = Identify;
    status = "Checking charger identity and permissions.";
    return true;
  }
  bool startLimit(int amps, int cap, uint64_t now) {
    if (amps<1 || amps>cap || cap>30 ||
        (lastLimitWrite && now-lastLimitWrite<60000) || !start(false,now)) return false;
    limit = amps*10;
    return true;
  }
  void stop(const char *reason, bool success=false) {
    verified = success;
    step = Idle;
    inFlight = false;
    status = reason;
  }
  void cancel() {
    stop(written ? "Result unknown. Check the charger before retrying."
                 : "Cancelled before write. Check the link and local command session.");
  }
  uint16_t id() const {
    switch (step) {
    case Network: return 0x200E;
    case Limit: return 0xEDF0;
    case Write: case Verify: return limit ? 0xEDF0 : 0x0200;
    case Mask: return 0x0202;
    case State: return 0x0201;
    case Fault: return 0xEDDA;
    case Reason: return 0x0207;
    default: return 0x0200;
    }
  }
  bool valid(uint64_t now, bool armed) {
    if (busy() && (!armed || now - started >= 3000 ||
                   (inFlight && now - dispatched >= 350)))
      cancel();
    return busy();
  }
  const char *request(uint64_t now, bool armed, bool chargeAllowed, char (&buf)[12]) {
    if (!valid(now, armed) || inFlight)
      return nullptr;
    dispatched = now;
    inFlight = true;
    if (step == Identify) return ":451\n";
    if (step == Ping) return ":154\n";
    if (step == Write) {
      if ((enable || limit) && !chargeAllowed) {
        stop("Write blocked. Check the battery link, protection and charge FET.");
        return nullptr;
      }
      written = true;
      status = "Write sent. Waiting for independent readback.";
      if (limit) {
        lastLimitWrite = now;
        unsigned lo = limit & 255, hi = limit >> 8;
        snprintf(frame,sizeof frame,":8F0ED00%02X%02X%02X\n",lo,hi,
                 (0x55-8-0xf0-0xed-lo-hi)&255);
        return frame;
      }
      return enable ? ":8000200014A\n" : ":80002000447\n";
    }
    wire::get(buf, id());
    return buf;
  }
  // Called only for checksum-validated frames. Ignore asynchronous messages.
  // Return a validated switch value or raw limit for the acquisition cache.
  int reply(const uint8_t *b, int n) {
    if (!inFlight || n < 2) return -1;
    if (b[0] == 3 || b[0] == 4) {
      cancel();
      return -1;
    }
    if (step == Identify) {
      if (b[0] != 1) return -1;
      const auto pid = wire::productId(b, n);
      if (!switchSupported(pid) || (limit && !supported(pid)))
        stop(limit ? "Current control requires SmartSolar 100/30."
                   : "Switch requires SmartSolar 100/30 or 150/35. Check product ID.");
      else
        step = Ping;
    } else if (step == Ping) {
      if (b[0] != 5) return -1;
      if (n != 4 || (wire::le(b+1) & 0xc000) != 0x4000 ||
          (wire::le(b+1) & 0x3fff) < 0x0144)
        stop("Unsupported firmware. Check application version.");
      else
        step = Mask;
    } else {
      if (n < 5 || b[0] != (step == Write ? 8 : 7) || wire::le(b+1) != id())
        return -1;
      const bool current = id()==0xEDF0;
      if (b[3] || n != (current ? 7 : (step == Mask || step == Reason) ? 9 : 6)) {
        stop(written ? "Write unverified. Inspect charger."
                     : "Invalid or rejected register response. No write.");
        return -1;
      }
      if (current) {
        const auto amps = wire::le(b+4);
        if (step==Write) {
          if (amps!=limit) stop("Current acknowledgement mismatch.");
          else step = Verify;
        } else if (step==Verify) {
          if (amps==limit) stop("Maximum current verified.",true);
          else stop("Current readback mismatch.");
        } else if (amps>300) stop("Unexpected current setting.");
        else if (amps==limit) stop("Current already set. No write.",true);
        else step = Write;
        inFlight = false;
        return b[0]==7 && amps<=300 ? amps : -1;
      }
      const auto value = b[4];
      const uint8_t target = enable ? 1 : 4;
      switch (step) {
      case Mask:
        if (!(wire::u32(b+4) & 2)) stop("Remote switch disabled by charger.");
        else step = Mode;
        break;
      case Mode:
        if (value != 1 && value != 4) stop("Unrecognized device mode.");
        else if (!limit && value == target) stop("Already in requested mode. No write.",true);
        else step = State;
        break;
      case State:
        if (value == 250 || value == 252 || value == 255)
          stop("Charger blocked, externally controlled or unavailable.");
        else if (limit && value!=0 && value!=3 && value!=4 && value!=5)
          stop("Change current only at idle, bulk, absorption or float.");
        else if (enable && value != 0)
          stop("Enable blocked. Charger is not idle.");
        else step = (enable || limit) ? Fault : Write;
        break;
      case Fault:
        if (value) stop("Write blocked by charger error.");
        else step = limit ? Network : Reason;
        break;
      case Network:
        if (value) stop("Current changes require a standalone charger.");
        else step = Limit;
        break;
      case Reason:
        // Only lack of sunlight and the software switch may explain idle.
        if (wire::u32(b+4) & ~uint32_t(5))
          stop("Enable blocked. Review device off reasons in Overview.");
        else step = Write;
        break;
      case Write:
        if (value != target) stop("Unexpected acknowledgement. Check device mode.");
        else step = Verify;
        break;
      case Verify:
        if (value != target) stop("Readback mismatch. Check the charger.");
        else stop(enable ? "Verified enabled. Check charging stage."
                         : "Verified disabled. Solar charging is off.",true);
        break;
      default: cancel();
      }
      inFlight = false;
      if (b[0] == 7 && wire::le(b+1) == 0x0200 && (value == 1 || value == 4))
        return value;
    }
    inFlight = false;
    return -1;
  }
};
