#ifdef SUNRAIL_MATTER
#include <Matter.h>
#include <platform/ConnectivityManager.h>
#include <app/server/Server.h>
#include <esp_random.h>
namespace mattermon {
// Two virtual dry contacts. Closed means live and healthy / actively producing.
// Missing telemetry opens both. No accessory accepts writes.
static MatterContactSensor healthy,producing;
static bool started=false,attempted=false,overThread=false;
bool start(bool thread){
  attempted=true;
  overThread=thread;
  if(!Matter.selectNetwork(thread?MATTER_NETWORK_THREAD:MATTER_NETWORK_WIFI,!thread))return false;
  uint32_t pin;
  do {pin=esp_random()%99999998u+1;} while(pin%11111111u==0||pin==12345678u||pin==87654321u);
  if(!Matter.setSetupPasscode(pin) || !Matter.setSetupDiscriminator(esp_random()&4095) ||
     !Matter.setProductName("Sunrail") || !Matter.setDeviceName("Sunrail solar monitor") ||
     !healthy.begin() || !producing.begin())return false;
  healthy.setTagList({MatterTags::Number::One});
  producing.setTagList({MatterTags::Number::Two});
  Matter.begin();
  if(!Matter.isStackStarted())return false;
  {
    esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
    using namespace chip::DeviceLayer;
    if(ConnectivityMgr().SetWiFiStationMode(ConnectivityManager::kWiFiStationMode_ApplicationControlled)!=CHIP_NO_ERROR)return false;
  }
  return started=true;
}
bool pairable(){
  if(!started)return false;
  esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
  return !Matter.isDeviceCommissioned() &&
    chip::Server::GetInstance().GetCommissioningWindowManager().IsCommissioningWindowOpen();
}
String pairingCode(){return pairable()?Matter.getManualPairingCode():String();}
const char *status(){
  if(!attempted)return "Waiting for LAN";
  if(!started)return "Matter startup failed";
  esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
  if(!Matter.isDeviceCommissioned())return "Not commissioned";
  if(overThread&&!Matter.isThreadConnected())return "Waiting for Thread";
  return "Commissioned";
}
void refresh(bool ok,bool generating){
  if(started){healthy.setContact(ok);producing.setContact(generating);}
}
}
#endif
