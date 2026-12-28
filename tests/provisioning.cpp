#include "Provisioning.h"
#include <cassert>
#include <iostream>
using sunrail::Provisioning;
int main() {
  Provisioning fresh;
  assert(fresh.step(100, false, false, false, false).startAP);
  assert(!fresh.step(5099, false, false, false, false).startAP);
  assert(fresh.step(5100, false, false, false, false).startAP);
  assert(!fresh.step(60000, false, false, true, false).reconnect);

  Provisioning wifi;
  assert(!wifi.step(29999, true, false, false, false).reconnect);
  assert(wifi.step(30000, true, false, false, false).reconnect);
  assert(!wifi.step(44999, true, false, false, false).startAP);
  assert(wifi.step(45000, true, false, false, false).startAP);
  assert(wifi.step(60000, true, false, true, false).reconnect);
  auto up = wifi.step(61100, true, true, true, false);
  assert(up.joined && up.stopAP && !up.reconnect);
  assert(!wifi.step(61200, true, true, false, false).joined);

  const uint32_t lost = UINT32_MAX - 20000;
  assert(wifi.step(lost, true, false, false, false).lost);
  assert(!wifi.step(lost + 44999, true, false, false, false).startAP);
  assert(wifi.step(lost + 45000, true, false, false, false).startAP);
  assert(wifi.step(lost + 45100, true, true, true, false).stopAP);
  auto arm = wifi.step(30000, true, true, false, true);
  assert(arm.lost && arm.startAP && !arm.reconnect);
  assert(wifi.step(35000, true, false, false, true).startAP);
  auto stay = wifi.step(95000, true, true, true, true);
  assert(!stay.stopAP && !stay.joined && !stay.reconnect);
  std::cout << "Wi-Fi setup, AP retry, outage, rollover and maintenance passed.\n";
}
