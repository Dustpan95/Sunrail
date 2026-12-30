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
  liveSlot.size=spare.size=SlotSize;
  spare.address=0x10000+SlotSize;
  auto package=[](std::string name){return ".pio/build/"+name+"/Sunrail-"+name+".sru";};
  std::ifstream file(package(Profile), std::ios::binary);
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
  assert(bytes.size() > 65536);
  Firmware f;
  for(const char *other:{"esp32-wroom-victron","esp32-wroom-full","heltec-v3","esp32-c6-victron"}) {
    if (!strcmp(Profile,other)) continue;
    std::ifstream in(package(other),std::ios::binary);
    std::vector<uint8_t> foreign((std::istreambuf_iterator<char>(in)), {});
    assert(foreign.size()>65536);
    f.begin(foreign.size());
    f.write(foreign.data(),foreign.size());
    f.finish();assert(!f.commit() && !erases && !selected);
  }
  auto send = [&](size_t chunk, size_t end) {
    f.begin(bytes.size());
    for (size_t pos = 0; pos < end; pos += chunk)
      f.write(bytes.data() + pos, std::min(chunk, end - pos));
    f.finish();
  };
  auto fail = [&]() {
    assert(!f.commit() && !selected && !begins && !f.active);
  };
  for (size_t split = 1; split < HeaderSize + 36; ++split) {
    f.begin(bytes.size());
    unsigned before = erases;
    f.write(bytes.data(), split);
    assert(!begins && erases == before);
    f.write(bytes.data() + split, bytes.size() - split);
    f.finish();
    assert(f.commit() && selected && !f.commit());
    selected = false;
  }
  for (auto chunk : {1, 17, 128, 512, 1436, 2048, 4096}) {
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
  auto before = erases;
  for (size_t len : {size_t(0), bytes.size() - 1, bytes.size() + 1,
                     SlotSize + HeaderSize + 1}) {
    f.begin(len);
    f.write(bytes.data(), 128);
    fail();
  }
  spare.address = liveSlot.address;
  send(1436, bytes.size());
  fail();
  spare.address = 0x140000;
  send(1436, bytes.size());
  fail();
  spare.address = 0x10000+SlotSize;
  assert(erases == before);
  std::swap(liveSlot.address, spare.address);
  send(1436, bytes.size());
  assert(f.commit());
  selected = false;
  std::swap(liveSlot.address, spare.address);
  for (auto flag : {&beginFails, &writeFails, &validationFails, &bootFails}) {
    *flag = true;
    send(1024, bytes.size());
    fail();
    *flag = false;
  }
  f.begin(bytes.size());
  f.write(bytes.data(), 512);
  f.abort("interruption");
  fail();
  f.begin(bytes.size());
  f.write(bytes.data(), 512);
  clockMs += 32000;
  f.service(true);
  fail();
  // The synchronous server cannot call service() while reading the body.
  for (size_t partial : {size_t(10), size_t(512), bytes.size()}) {
    clockMs = UINT32_MAX - 12000;
    f.begin(bytes.size());
    f.write(bytes.data(), partial);
    clockMs += 30000;
    f.write(bytes.data() + partial, bytes.size() - partial);
    f.finish();
    fail();
  }
  send(1436, bytes.size());
  clockMs += 30000;
  fail();
  send(1436, bytes.size());
  assert(f.commit()); // no residual state after failures
  selected = false;
  clockMs = 19999;
  f.boot();
  f.service(true);
  assert(f.pending && !confirmed);
  clockMs = 20000;
  confirmFails = true;
  f.service(true);
  assert(f.pending && !confirmed);
  confirmFails = false;
  assert(f.pending);
  send(1024, bytes.size());
  fail();
  f.service(false);
  assert(!confirmed);
  f.service(true);
  assert(confirmed && !f.pending);
  f.boot();
  confirmed = false;
  clockMs = 119999;
  f.service(false);
  assert(!rolledBack);
  clockMs = 120000;
  f.service(true);
  assert(rolledBack && !confirmed);
  std::cout << "83 split headers, both slot directions, timeout boundaries and retry passed.\n";
  std::cout << "OTA tests passed: real build bytes, simulated flash, failures, "
               "confirmation and rollback requests.\n";
}
