// Read-only dual UART bring-up. Build only for targets in bench/build.sh.
// Relay and inverter pins are never configured. USB is a telemetry sink.
#include "Reader.h"
#if defined(ARDUINO_ARCH_RP2040)
#define SOLAR Serial1
#define BMS_PORT Serial2
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
#if !ARDUINO_USB_CDC_ON_BOOT
#error Native USB CDC is required to keep diagnostic messages off UART0
#endif
#include <Adafruit_ST7789.h>
#define SOLAR Serial0
#define BMS_PORT Serial1
// Software SPI keeps the board-specific shared LCD/SD wiring explicit.
Adafruit_ST7789 lcd(14,15,6,7,21);
#elif defined(CONFIG_IDF_TARGET_ESP32)
#define SOLAR Serial2
#define BMS_PORT Serial1
#else
#error Unsupported board
#endif

BenchReader reader;
void setup(){
  Serial.begin(115200);
#if defined(ARDUINO_ARCH_RP2040)
  SOLAR.setTX(0);SOLAR.setRX(1);
  BMS_PORT.setTX(4);BMS_PORT.setRX(5);
  SOLAR.begin(19200);
  BMS_PORT.begin(9600);
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
  pinMode(4,OUTPUT);digitalWrite(4,HIGH); // deselect SD
  lcd.init(172,320);
  lcd.setRotation(0);
  lcd.fillScreen(0);
  lcd.setTextWrap(false);
  lcd.setTextSize(2);
  lcd.setCursor(8,8);
  lcd.setTextColor(0x07ff);
  lcd.print("SUNRAIL  RX");
  pinMode(22,OUTPUT);digitalWrite(22,HIGH);
  SOLAR.begin(19200,SERIAL_8N1,19,18);
  BMS_PORT.begin(9600,SERIAL_8N1,20,23);
#else
  SOLAR.begin(19200,SERIAL_8N1,16,17);
  BMS_PORT.begin(9600,SERIAL_8N1,26,27);
#endif
}
void field(int row,const char *key,const char *label,bool ok,double val){
  Serial.print(",\"");Serial.print(key);Serial.print("\":");
  if(ok)Serial.print(val,2);else Serial.print("null");
#if defined(CONFIG_IDF_TARGET_ESP32C6)
  lcd.fillRect(0,38+row*28,172,19,0);
  lcd.setCursor(4,38+row*28);lcd.setTextColor(ok?0xffff:0xfca0);
  lcd.print(label);
  if(ok)lcd.print(val,row==0?2:(row==2 || row==3 || row==9)?0:1);
  else lcd.print("--");
#endif
}
void loop(){
  const uint32_t t=millis();
  reader.tick(SOLAR,BMS_PORT,t);
  static uint32_t sent=0;
  if(t-sent>=2000){
    sent=t;
    const auto &p=reader.pack;
    bool ok=reader.battery(t);
    Serial.print("{\"sunrail_bench\":1");
    field(0,"v","Vbat ",ok,p.v);
    field(1,"a","A    ",ok,p.a);
    field(2,"soc","SOC% ",ok,p.soc);
    field(3,"protect","Mask ",ok,p.protect);
    field(4,"ntc1_c","NTC1 ",ok && p.ntc>0,p.temps[0]);
    field(5,"ntc2_c","NTC2 ",ok && p.ntc>1,p.temps[1]);
    field(6,"pv_v","PV V ",reader.live(0,t),reader.value[0]);
    field(7,"pv_w","PV W ",reader.live(1,t),reader.value[1]);
    field(8,"temp_c","MPPT ",reader.live(2,t),reader.value[2]);
    field(9,"error","Err  ",reader.live(4,t),reader.value[4]);
    // Battery sense may be absent, so expose it on USB only.
    Serial.print(",\"battery_temp_c\":");
    if(reader.live(3,t))Serial.print(reader.value[3],2);else Serial.print("null");
    Serial.println("}");
  }
  delay(1);
}
