#pragma once
#include "Protocol.h"

// JBD 4S transactions share UART1 with normal polls. E1 controls BOTH
// inhibits, so get a new 03 snapshot before changing one of the two bits.
struct BmsControl {
  enum Phase { Idle, Identity, Before, Settle, Verify };
  Phase phase = Idle;
  bool sent = false, enable = false, written = false, verified = false;
  uint8_t bit = 0, target = 0, profile = 0;
  uint64_t started = 0, at = 0;
  const char *status = "No BMS command.";
  char model[49] = {};
  bool busy() const { return phase != Idle; }
  bool identify(const uint8_t *p, size_t n) {
    model[0] = 0;
    while (n && !p[n-1]) --n;
    if (!n || n >= sizeof model) return false;
    for (size_t i=0; i<n; ++i)
      if (p[i]<32 || p[i]>126) return false;
    memcpy(model,p,n);
    model[n] = 0;
    const char *s = !strncmp(model,"JBD-",4) ? model+4 : model;
    return !strncmp(s,"SP04S020",8) &&
           (!s[8] || s[8]=='-' || s[8]==' ' || s[8]=='_');
  }
  bool start(uint8_t which, bool on, uint64_t now) {
    if (busy() || (which != 1 && which != 2) ||
        (started && now-started < 5000)) return false;
    sent = written = verified = false;
    bit = which;
    profile = 0;
    enable = on;
    started = now;
    phase = Identity;
    status = "Checking BMS identity.";
    return true;
  }
  bool startProfile(uint8_t desired, uint64_t now) {
    if (desired<1 || desired>3 || !start(1,true,now)) return false;
    profile = desired;
    return true;
  }
  void stop(const char *message, bool ok=false) {
    status = message;
    verified = ok;
    sent = false;
    phase = Idle;
  }
  bool valid(uint64_t now, bool armed) {
    if (busy() && (!armed || now-started >= 3200 || (sent && now-at >= 650)))
      stop(written ? "BMS result unknown. Check both FETs." : "BMS checks expired. No write.");
    return busy();
  }
  template<class Port> void service(Port &uart, uint64_t now) {
    if (!busy() || sent) return;
    if (phase == Settle) {
      if (now-at < 300) return;
      phase = Verify;
    }
    uint8_t cmd = phase == Identity ? 5 : 3;
    uint8_t req[] = {0xdd,0xa5,cmd,0,0xff,uint8_t(256-cmd),0x77};
    sent = true;
    at = now;
    uart.write(req,sizeof req);
  }
  // Only an explicit post-write status request can verify a change.
  template<class Port> bool reply(Port &uart, const uint8_t *b,
                                  wire::Pack &pack, uint64_t now) {
    if (!sent) return false;
    if (phase == Identity && b[1]==5) {
      sent = false;
      if (!identify(b+4,b[3])) stop("Expected JBD-SP04S020. No write.");
      else phase = Before;
      return false;
    }
    if (b[1]!=3 || (phase!=Before && phase!=Verify)) return false;
    sent = false;
    wire::Pack next = pack;
    if (!next.parse(3,b+4,b[3]) || next.series!=4 || next.fets>3) {
      stop(written ? "Invalid readback. Check both FETs." : "Invalid four-cell status. No write.");
      return false;
    }
    pack = next;
    if (phase == Verify) {
      if (pack.fets==target && !pack.protect) stop("Both FET states verified.",true);
      else stop("FET mismatch or protection active. Check BMS.");
    } else if (pack.protect) {
      stop("Battery protection active. No write.");
    } else if (profile ? pack.fets==profile : bool(pack.fets & bit)==enable) {
      stop("Already in requested FET state. No write.",true);
    } else {
      target = profile ? profile : pack.fets ^ bit;
      const uint8_t inhibit = target ^ 3;
      const uint16_t sum = uint16_t(0 - (0xe1+2+inhibit));
      const uint8_t frame[] = {0xdd,0x5a,0xe1,2,0,inhibit,uint8_t(sum>>8),uint8_t(sum),0x77};
      written = true;
      phase = Settle;
      at = now;
      status = "Checking FET readback.";
      uart.write(frame,sizeof frame);
    }
    return true;
  }
};
