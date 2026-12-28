#include "Arduino.h"
#include "Firmware.h"
#include <fstream>
#include <iostream>
#include <iterator>
int main() {
  using namespace sunrail;
  assert(!openWindow(false, 110, 100));
  assert(openWindow(true, 50, 0xfffffff0u));
  assert(!openWindow(true, 600110, 100));
  std::ifstream file(".pio/build/esp32dev/Sunrail-WROOM.sru", std::ios::binary);
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
  assert(bytes.size() > 65536);
  Firmware f;
  auto send = [&](size_t chunk, size_t end) {
    f.begin();
    for (size_t pos = 0; pos < end; pos += chunk)
      f.write(bytes.data() + pos, std::min(chunk, end - pos));
    f.finish();
  };
  auto fail = [&]() {
    assert(!f.commit() && !selected && !begins && !f.active);
  };
  for (auto chunk : {128, 512, 1436, 2048, 4096}) {
    send(chunk, bytes.size());
    assert(!selected && f.commit() && selected);
    assert(flash.size() + HeaderSize == bytes.size() &&
           std::equal(flash.begin(), flash.end(), bytes.begin() + HeaderSize));
    selected = false;
  }
  for (auto end : {0u, 45u, 130u, 10240u, unsigned(bytes.size() - 1)}) {
    send(1436, end);
    fail();
  }
  for (auto offset : {0, 12, 16, 48, 60, 71, 80, 10000}) {
    bytes[offset] ^= 1;
    send(1436, bytes.size());
    fail();
    bytes[offset] ^= 1;
  }
  bytes.push_back(5);
  send(1024, bytes.size());
  fail();
  bytes.pop_back();
  spare.size = 65536;
  send(512, bytes.size());
  fail();
  spare.size = SlotSize;
  for (auto flag : {&writeFails, &validationFails, &bootFails}) {
    *flag = true;
    send(1024, bytes.size());
    fail();
    *flag = false;
  }
  f.begin();
  f.write(bytes.data(), 512);
  f.abort("interruption");
  fail();
  f.begin();
  f.write(bytes.data(), 512);
  clockMs += 32000;
  f.service(true);
  fail();
  f.boot();
  assert(f.pending);
  send(1024, bytes.size());
  fail();
  f.service(false);
  assert(!confirmed);
  f.service(true);
  assert(confirmed && !f.pending);
  f.boot();
  clockMs = 121000;
  f.service(false);
  assert(rolledBack);
  std::cout << "OTA tests passed: real build bytes, simulated flash, failures, "
               "confirmation and rollback requests.\n";
}
