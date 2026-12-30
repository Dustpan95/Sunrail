#pragma once
#include "Outputs.h"
#include <Wire.h>
#include <OneWire.h>
#include <RTClib.h>
#include <Adafruit_SSD1306.h>
#include <driver/gpio.h>
#include <esp_timer.h>
#include <sys/time.h>
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
#include "heltec/Wired.h"
#endif

// One externally powered DS18B20 per input. A second ROM on a channel is
// a fault, never silently change which probe controls a heater.
struct Thermometer {
  OneWire port;
  uint8_t rom[8]={};
  bool started=false;
  void cycle(Probe &dest) {
    bool good=false;
    if(started && port.reset()){
      port.select(rom);port.write(0xbe);
      uint8_t data[9];
      for(auto &v:data)v=port.read();
      float c=int16_t(data[0] | data[1]<<8)/16.f;
      if(OneWire::crc8(data,8)==data[8] && data[5]==0xff && data[7]==0x10 &&
         c>=-40 && c<=80){
        dest.value=c;dest.at=uptimeMs();good=true;
      }
    }
    port.reset_search();
    uint8_t other[8];
    started=port.search(rom) && rom[0]==0x28 && OneWire::crc8(rom,7)==rom[7] &&
            !port.search(other) && port.reset();
    if(!good || !started)dest.at=0;
    if(started){port.select(rom);port.write(0x44);}
  }
};

// 32 KiB FRAM, 1023 fixed-length records plus a checked head pointer.
// The device must be dedicated to Sunrail. No writes until explicitly enabled.
struct Journal {
  struct Row {
    uint32_t seq, utc;
    int16_t soc, centivolts, deciamps, pv, load, temp, ac, dc;
    uint16_t alarms, outputs, signature, crc;
    void seal(){signature=0x7352;crc=OneWire::crc16((uint8_t*)this,30);}
    bool valid(){return signature==0x7352 && crc==OneWire::crc16((uint8_t*)this,30);}
  };
  static_assert(sizeof(Row)==32,"FRAM format");
  uint32_t head=0;
  uint64_t last=0;
  static bool transfer(int slot,Row &r,bool write) {
    uint16_t addr=slot*32;
    Wire.beginTransmission(0x50);
    Wire.write(uint8_t(addr>>8));Wire.write(uint8_t(addr));
    if(write)Wire.write((uint8_t*)&r,sizeof r);
    if(Wire.endTransmission()!=0)return false;
    if(write)return true;
    if(Wire.requestFrom(uint8_t(0x50),uint8_t(32))!=32)return false;
    for(int i=0;i<32;++i)reinterpret_cast<uint8_t *>(&r)[i]=Wire.read();
    return true;
  }
  bool begin() {
    Row r{};
    if(!transfer(0,r,false))return false;
    if(r.valid()){head=r.seq;return true;}
    // Only initialize uniformly erased or zero-filled media.
    const auto *p=(const uint8_t*)&r;
    for(unsigned i=0;i<sizeof r;++i)if(p[i]!=p[0])return false;
    return !p[0] || p[0]==255;
  }
  static int16_t raw(float v) {
    return std::isfinite(v) && fabsf(v)<32767 ? int16_t(lroundf(v)) : -32768;
  }
  void save(Relay &r,Acquisition &bus) {
    if(!r.framOK || uptimeMs()-last<60000)return;
    last=uptimeMs();
    Row row{};
    row.seq=head+1;
    time_t utc=time(nullptr);
    row.utc=utc>=1704067200?utc:0;
    bool ok=bus.bmsOK();
    row.soc=raw(ok?bus.pack.soc:NAN);
    row.centivolts=raw(ok?bus.pack.v*100:NAN);
    row.deciamps=raw(ok?bus.pack.a*10:NAN);
    row.pv=raw(bus.fresh(1)?bus.samples[1].value:NAN);
    Flow f;
    row.load=raw(bus.flowReading(f)?f.demand():NAN);
    row.temp=raw(r.coldest*10);row.ac=raw(r.ac);row.dc=raw(r.dc);
    row.alarms=r.alarms;
    row.outputs=r.active.load() | r.heat<<1 | r.aux[0].on<<2 | r.aux[1].on<<3;
    row.seal();
    if(transfer(1+head%1023,row,true) && transfer(0,row,true))++head;
    else r.framOK=false;
  }
  void page(JsonArray rows,unsigned offset){
    for(unsigned i=offset;i<offset+16 && i<head && i<1023;++i){
      Row r{};
      if(!transfer(1+(head-i-1)%1023,r,false) || !r.valid() || r.seq!=head-i)break;
      auto a=rows.createNestedArray();
      a.add(r.seq);a.add(r.utc);
      for(int v:{r.soc,r.centivolts,r.deciamps,r.pv,r.load,r.temp,r.ac,r.dc}){
        if(v==-32768)a.add(nullptr);else a.add(v);
      }
      a.add(r.alarms);a.add(r.outputs);
    }
  }
};

struct BoardIO {
  RTC_DS3231 rtc;
  Thermometer probes[2];
  Journal journal;
  Adafruit_SSD1306 screen{128,64,&Wire,-1};
  uint64_t lastScan=0;
  bool rtcSeed=false, initialized=false;
  std::atomic<uint32_t> heartbeat{0};
  std::atomic<bool> timeout{false};
  bool enabled[3]={};
#ifdef SUNRAIL_WIRED
  int pins[3]={wired::heater,wired::auxiliary1,wired::auxiliary2};
  static constexpr int inactive=1;
  static constexpr int switchPin=wired::permissive;
  bool inverterEnabled=false;
#else
  int pins[3]={32,33,23};
  static constexpr int inactive=0;
  static constexpr int switchPin=13;
#endif
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
  wired::Switch permitSwitch;
  wired::ProbeBus thermometers;
  std::atomic<bool> opened{true};
  bool monitorSwitch=false;
  void guardSwitch(){
    if(monitorSwitch && gpio_get_level(gpio_num_t(switchPin))){
      opened=true;
      if(enabled[0])gpio_set_level(gpio_num_t(pins[0]),inactive);
    }
  }
#endif
  esp_timer_handle_t watchdog=nullptr;
  void allOff() {
    for(int i=0;i<3;++i)if(enabled[i])gpio_set_level(gpio_num_t(pins[i]),inactive);
#ifdef SUNRAIL_WIRED
    if(inverterEnabled)gpio_set_level(gpio_num_t(wired::inverter),inactive);
#endif
  }
  void begin(const PlantConfig &p,Relay &r) {
    initialized=true;
    r.log("start");
    enabled[0]=p.heater;enabled[1]=p.rule[0].first;enabled[2]=p.rule[1].first;
#ifdef SUNRAIL_WIRED
    inverterEnabled=r.ready;
    monitorSwitch=true;
#elif defined(SUNRAIL_FULL)
    monitorSwitch=enabled[0];
#endif
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
    if(monitorSwitch){
    gpio_config_t sw{};
    sw.mode=GPIO_MODE_INPUT;sw.pin_bit_mask=1ULL<<switchPin;
    sw.pull_up_en=GPIO_PULLUP_ENABLE;
    if(gpio_config(&sw)!=ESP_OK)timeout=true;
    }
#endif
#ifdef SUNRAIL_WIRED
    for(int i=0;i<3;++i)if(enabled[i]){
      gpio_config_t driver{};
      driver.mode=GPIO_MODE_OUTPUT;
      driver.pin_bit_mask=1ULL<<pins[i];
      if(gpio_set_level(gpio_num_t(pins[i]),inactive)!=ESP_OK ||
         gpio_config(&driver)!=ESP_OK)timeout=true;
    }
    if(p.probes)probes[0].port.begin(wired::oneWire);
#else
    allOff();
    for(int i=0;i<3;++i)if(enabled[i])pinMode(pins[i],OUTPUT);
    allOff();
    if(p.feedback)pinMode(39,INPUT);
    for(int i=0;i<p.probes;++i)probes[i].port.begin(i?19:18);
#endif
    if(p.i2c()){
#ifdef SUNRAIL_HELTEC
      pinMode(36,OUTPUT); digitalWrite(36,LOW); // Vext, active low
      pinMode(21,OUTPUT); digitalWrite(21,LOW); delay(10);
      digitalWrite(21,HIGH); delay(30);
      Wire.begin(17,18);
#else
      Wire.begin(21,22);
#endif
      Wire.setTimeOut(15);
      if(p.rtc && rtc.begin()){
        r.rtcOK=true;
        if(!rtc.lostPower() && time(nullptr)<1704067200){
          auto t=rtc.now().unixtime();
          if(t>=1704067200 && t<2147483647){
            timeval tv{time_t(t),0};settimeofday(&tv,nullptr);
            rtcSeed=true;
          }
        }
      }
      if(p.fram)r.framOK=journal.begin();
      if(p.oled){
        Wire.beginTransmission(0x3c);
        r.displayOK=Wire.endTransmission()==0 && screen.begin(SSD1306_SWITCHCAPVCC,0x3c,false,false);
      }
    }
#ifdef SUNRAIL_WIRED
    if(!p.outputs() && !inverterEnabled)return;
#else
    if(!p.outputs())return;
#endif
    esp_timer_create_args_t args{};
    args.name="io-guard";args.arg=this;
    args.callback=[](void *ptr){
      BoardIO *io=(BoardIO*)ptr;
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
      io->guardSwitch();
#endif
      if(uint32_t(millis()-io->heartbeat.load())>2200){
        io->timeout=true;
        io->allOff();
      }
    };
    heartbeat=millis();
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
    const int period=10000;
#else
    const int period=200000;
#endif
    if(esp_timer_create(&args,&watchdog)!=ESP_OK ||
       esp_timer_start_periodic(watchdog,period)!=ESP_OK){timeout=true;r.ioFault=true;allOff();}
  }
  static float watts(int pin,int scale){
    uint32_t mv=0;
    for(int i=0;i<8;++i)mv+=analogReadMilliVolts(pin);
    float v=mv/8.f;
    return v>=475 && v<=2525 ? fmaxf(0,v-500)*scale/2000.f : NAN;
  }
  void read(const PlantConfig &p,Relay &r,Acquisition &bus,bool sync) {
    if(timeout)r.ioFault=true;
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
    const bool closed=monitorSwitch && !gpio_get_level(gpio_num_t(switchPin));
    const bool openedSince=opened.exchange(false);
    r.setSwitch(permitSwitch.sample(closed && !openedSince && !timeout,uptimeMs()));
#ifdef SUNRAIL_WIRED
    if(timeout){ r.release();r.ready=false;r.resume=false; }
#endif
#endif
    if(p.feedback){
      r.confirmed=digitalRead(39)==HIGH;r.sensed=true;
    }
    if(uptimeMs()-lastScan<1000)return;
    lastScan=uptimeMs();
#ifdef SUNRAIL_WIRED
    if(p.probes)thermometers.cycle(probes[0].port,r,p.probes,lastScan);
#else
    for(int i=0;i<p.probes;++i)probes[i].cycle(r.probe[i]);
#endif
    if(p.meters){r.ac=watts(34,p.acScale);r.dc=watts(35,p.dcScale);}
    if(r.rtcOK && sync && time(nullptr)>=1704067200)rtc.adjust(DateTime(uint32_t(time(nullptr))));
    if(r.displayOK){
      screen.clearDisplay();screen.setCursor(0,0);screen.setTextColor(SSD1306_WHITE);
      screen.println("SUNRAIL");
      if(bus.bmsOK())screen.printf("SOC %u%%  %.2f V\nPack %+.1f A\n",bus.pack.soc,bus.pack.v,bus.pack.a);
      else screen.println("BMS offline");
      if(bus.fresh(1))screen.printf("PV %.0f W\n",bus.samples[1].value);
#ifdef SUNRAIL_WIRED
      screen.printf("SPST %s  K2 %d\n",r.heatSwitch?"ARM":"OFF",r.heat);
      screen.printf("Heat %s\n",r.heatReason);
      screen.printf("K1 %d  K3 %d  K4 %d\n",r.active.load(),r.aux[0].on,r.aux[1].on);
      screen.printf("T %.1f / %.1f C",r.probe[0].read(lastScan),r.probe[1].read(lastScan));
#elif defined(SUNRAIL_HELTEC)
      if(bus.fresh(0))screen.printf("PV %.2f V\\n",bus.samples[0].value);
      if(bus.bmsOK()) {
        screen.printf("Protection %04X\\n",bus.pack.protect);
        for(int i=0;i<bus.pack.ntc && i<2;++i)screen.printf("NTC%d %.1f C\\n",i+1,bus.pack.temps[i]);
      }
#else
      screen.printf("Heat %s\nAux %d %d  Relay %d\nAlarm %04X",r.heatReason,r.aux[0].on,r.aux[1].on,r.active.load(),r.alarms);
#endif
      screen.display();
    }
  }
  void drive(Relay &r,bool inhibit) {
    heartbeat=millis();
    if(inhibit || timeout || r.ioFault){allOff();return;}
    bool levels[]={r.heat,r.aux[0].on,r.aux[1].on};
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
    levels[0]=levels[0] && r.heatSwitch && !opened.load();
#endif
    for(int i=0;i<3;++i)if(enabled[i])gpio_set_level(gpio_num_t(pins[i]),levels[i]!=inactive);
#if defined(SUNRAIL_WIRED) || defined(SUNRAIL_FULL)
    guardSwitch();
    if(timeout)allOff();
#endif
  }
};
