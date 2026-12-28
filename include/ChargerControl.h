#pragma once
#include "Protocol.h"

// One transaction owns UART2 between normal polls. No command queue or replay.
// Only the two literal device-mode frames below can change the charger.
struct ChargerControl {
  enum Step { Idle, Identify, Ping, Mask, Mode, State, Fault, Reason, Write, Verify };
  Step step = Idle;
  bool verified = false, inFlight = false, written = false, enable = false;
  uint64_t started = 0, dispatched = 0;
  const char *status = "No command since startup.";

  static bool supported(uint16_t pid) {
    return pid == 0xA056 || pid == 0xA07E;
  }
  bool busy() const { return step != Idle; }
  bool start(bool on, uint64_t now) {
    if (busy() || (started && now - started < 5000))
      return false;
    started = now;
    enable = on;
    verified = written = inFlight = false;
    step = Identify;
    status = "Checking charger identity and permissions.";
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
                 : "Cancelled before write. Check link and maintenance window.");
  }
  uint16_t id() const {
    switch (step) {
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
      if (enable && !chargeAllowed) {
        stop("Enable blocked. Check the battery link, protection and charge FET.");
        return nullptr;
      }
      written = true;
      status = "Write sent. Waiting for independent readback.";
      return enable ? ":8000200014A\n" : ":80002000447\n";
    }
    wire::get(buf, id());
    return buf;
  }
  // Called only for checksum-validated frames. Ignore asynchronous messages.
  // Return a validated mode when available, otherwise -1.
  int reply(const uint8_t *b, int n) {
    if (!inFlight || n < 2) return -1;
    if (b[0] == 3 || b[0] == 4) {
      cancel();
      return -1;
    }
    if (step == Identify) {
      if (b[0] != 1) return -1;
      if (n != 6 || b[1] != 0 || b[4] != 0xff || !supported(wire::le(b+2)))
        stop("Unsupported product. Requires SmartSolar 100/30.");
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
      if (b[3] || n != ((step == Mask || step == Reason) ? 9 : 6)) {
        stop(written ? "Write unverified. Check device mode."
                     : "Invalid or rejected register response. No write.");
        return -1;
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
        else if (value == target) stop("Already in requested mode. No write.",true);
        else step = State;
        break;
      case State:
        if (value == 250 || value == 252 || value == 255)
          stop("Charger blocked, externally controlled or unavailable.");
        else if (enable && value != 0)
          stop("Enable blocked. Charger is not idle.");
        else step = enable ? Fault : Write;
        break;
      case Fault:
        if (value) stop("Enable blocked by charger error.");
        else step = Reason;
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
