#include "Remote.h"
#include "CommandGate.h"
#include "LanGrant.h"
#include "UpdatePolicy.h"
#include <cassert>
#include <iostream>
#include <map>
#include <algorithm>
#include <cctype>

static Acquisition bus;
static Config cfg;
static Relay relay;
static String node="sunrail-bench";
static bool stationReady=true, maintenance=false, ap=false;
static uint32_t rebootAt=0, openedAt=0;
static struct {bool ready=false, receiving=false, pending=false;} ota;
struct IPAddress {
  uint32_t value;
  operator uint32_t() const { return value; }
  String toString() const { return "10.8.1.7"; }
};
struct Network {
  bool online=true;
  bool isConnected(){return online;}
  IPAddress localIP(){return {0x0a080107};}
  IPAddress softAPIP(){return {0xc0a80401};}
  uint32_t subnetMask(){return 0xffffff00;}
} WiFi;
struct Host : String {
  Host(const String &s):String(s){}
  void toLowerCase(){std::transform(begin(),end(),begin(),[](unsigned char c){return std::tolower(c);});}
  bool endsWith(const String &s)const{return size()>=s.size() && substr(size()-s.size())==s;}
  void remove(size_t i){erase(i);}
};
enum Method {HTTP_GET,HTTP_POST};
struct MockServer {
  std::map<std::pair<Method,String>,void(*)()> routes;
  String host="10.8.1.7",body,response,password="fixtureAdmin";
  std::map<String,String> headers={{"Origin","http://10.8.1.7"},{"Content-Type","application/json"},{"X-Sunrail","1"}};
  IPAddress local=WiFi.localIP(), peer={0x0a0801b1};
  int status=0;
  MockServer &client(){return *this;}
  IPAddress localIP(){return local;}
  IPAddress remoteIP(){return peer;}
  Host hostHeader(){return Host(host);}
  String header(const char *name){return headers[name];}
  bool counts=false;
  String arg(const char *k){return String(k)=="counts" ? (counts?"1":"") : body;}
  void sendHeader(const char*,const char*){}
  bool authenticate(const char *name,const char *secret){return String(name)=="admin" && password==secret;}
  void requestAuthentication(){status=401;}
  void send(int code,const char*,const String &text){status=code;response=text;}
  void on(const char *path,Method method,void(*fn)()){routes[{method,path}]=fn;}
  int request(Method method,const String &path,const String &payload=""){
    status=0;response.clear();body=payload;
    routes.at({method,"/api/"+path})();
    return status;
  }
} http;
struct {const char *pem="";bool store(const String &s){return s=="fixture CA";}} trust;
void releaseAccessories(){}
void diag(JsonObject){}
#include "web-fixture.inc"

uint32_t live(bool local,bool challenge) {
  assert(http.request(HTTP_GET,"live")==200);
  DynamicJsonDocument d(24576);
  assert(!deserializeJson(d,http.response));
  assert(d["control"]["local"]==local);
  uint32_t token=d["control"]["challenge"]|0u;
  assert(bool(token)==challenge);
  return token;
}
String output(const String &op,uint32_t token){
  return "{\"op\":\""+op+"\",\"challenge\":"+std::to_string(token)+"}";
}
#ifndef SUNRAIL_EDITOR_FIXTURE
int main(){
  registerRoutes();
  strcpy(cfg.admin,"fixtureAdmin");strcpy(cfg.apKey,"fixtureSetup");
  strcpy(cfg.ssid,"fixture");strcpy(cfg.wifiKey,"example123");
  http.password="wrong";
  for(const char *path:{"live","config","registers","history"})assert(http.request(HTTP_GET,path)==401);
  for(const char *path:{"config","output","charger","ca","restart","rescan"})
    assert(http.request(HTTP_POST,path)==401);
  http.password=cfg.admin;
  http.headers["X-Sunrail"]="";
  assert(http.request(HTTP_POST,"restart")==403 && !rebootAt);
  http.headers["X-Sunrail"]="1";
  http.headers["Origin"]="http://external.invalid";
  assert(http.request(HTTP_POST,"restart")==403 && !rebootAt);
  http.headers["Origin"].clear();
  assert(!localOrigin() && http.request(HTTP_GET,"config")==200);
  assert(http.response.find("fixtureAdmin")==String::npos && http.response.find("example123")==String::npos);
  http.peer={0x0a0802b1};assert(http.request(HTTP_GET,"live")==403);
  http.peer={0x0a0801b1};http.local=WiFi.softAPIP();assert(http.request(HTTP_POST,"restart")==403);
  http.local=WiFi.localIP();http.host="external.invalid";
  assert(http.request(HTTP_POST,"restart")==403);
  http.host="Sunrail-Bench.local:80";http.headers["Origin"]="http://sunrail-bench.local";
  assert(localOrigin() && canUpload());
  DynamicJsonDocument edit(8192);cfg.write(edit.to<JsonObject>());
#ifdef SUNRAIL_VICTRON
  edit["limitCap"]=21;
#endif
  edit["host"]="broker.local";edit["remote"]=true;edit["veWrite"]=true;
  edit["commandKey"]="0123456789abcdef0123456789abcdef";
  edit["admin"]="replacementAdmin";edit["apKey"]="replacementSetup";
  edit["ipMode"]="static";edit["lanIp"]="10.8.1.7";edit["lanMask"]="255.255.255.0";
  edit["lanDns"]="10.8.1.1";edit["lanGateway"]="10.8.1.1";
#ifdef SUNRAIL_C6
  live(true,false);edit["veDuplex"]=true;
  assert(http.request(HTTP_POST,"rescan")==409);
#elif !defined(SUNRAIL_VICTRON)
  edit["bmsWrite"]=true;edit["relayMode"]=1;edit["relayWrite"]=true;
  edit["schedule"]=true;edit["limitCap"]=15;
#endif
  String settings;serializeJson(edit,settings);
  ota.pending=true;live(false,false);
  assert(http.request(HTTP_POST,"config",settings)==409 && !writes);
  ota.pending=false;ota.receiving=true;live(false,false);
  assert(http.request(HTTP_POST,"restart")==409 && !rebootAt);
  ota.receiving=false;ota.ready=true;live(false,false);ota.ready=false;
  WiFi.online=false;ap=true;http.local=WiFi.softAPIP();
  live(false,false);
  assert(http.request(HTTP_POST,"config",settings)==403 && !writes);
  assert(http.request(HTTP_POST,"ca","fixture CA")==403);
  assert(http.request(HTTP_POST,"output","{}")==403);
  assert(http.request(HTTP_POST,"charger","{}")==403);
  maintenance=true;openedAt=millis();
  assert(commandClient() && canUpload());
  clockMs+=sunrail::MaintenanceMs;
  assert(!commandClient() && !canUpload());
  maintenance=ap=false;WiFi.online=true;http.local=WiFi.localIP();
  assert(http.request(HTTP_POST,"config",settings)==200 && rebootAt && writes);
  rebootAt=0;assert(cfg.load() && cfg.lan.fixed() && cfg.remote && cfg.veWrite);
#ifdef SUNRAIL_VICTRON
  assert(cfg.limitCap==21);
#endif
  assert(!strcmp(cfg.admin,"replacementAdmin") && !strcmp(cfg.apKey,"replacementSetup"));
  assert(!strcmp(cfg.wifiKey,"example123"));
  assert(http.request(HTTP_GET,"config")==401);
  http.password=cfg.admin;
#ifdef SUNRAIL_C6
  assert(cfg.veDuplex);bus.receiveOnly=false;
#endif
  assert(http.request(HTTP_POST,"ca","fixture CA")==200 && rebootAt);rebootAt=0;
  assert(http.request(HTTP_POST,"rescan")==200);
  bus.rejectCount[0]=3;
  for (bool counts:{false,true}){
    http.counts=counts;
    assert(http.request(HTTP_GET,"registers")==200);
    DynamicJsonDocument rows(16384);
    assert(!deserializeJson(rows,http.response) && rows.size()==NR);
    assert(rows[0].size()==(counts?6:5));
    if(counts)assert(rows[0][5]==3);
  }
  uint32_t n=live(true,true);
  const auto ack=output("plant.ack",n);
#ifdef SUNRAIL_VICTRON
  assert(http.request(HTTP_POST,"output",ack)==409);
#else
  assert(cfg.bmsWrite && cfg.relayWrite && cfg.schedule && cfg.limitCap==15);
  assert(http.request(HTTP_POST,"output",ack)==200);
  assert(http.request(HTTP_POST,"output",ack)==409);
  assert(http.request(HTTP_POST,"output",output("bms.both_on",live(true,true)))==409);
#endif
  n=live(true,true);
  auto cmd=String("{\"enable\":false,\"challenge\":")+std::to_string(n)+"}";
  assert(http.request(HTTP_POST,"charger",cmd)==409); // no telemetry
  for(int j:{0,1,3,4})bus.samples[j]={1,clockMs,0};
  assert(http.request(HTTP_POST,"charger",cmd)==202 && webWriteActive() && !gate.current());
  assert(http.request(HTTP_POST,"config",settings)==409 && !canUpload());
  bus.tick(false,webWriteActive());assert(victronPort().sent==":451\n");
  WiFi.online=false;assert(!webWriteActive());
  bus.tick(false,webWriteActive());assert(!bus.writing() && !bus.control.written);
  WiFi.online=true;clockMs+=5000;
  assert(http.request(HTTP_POST,"charger",cmd)==409);
  assert(http.request(HTTP_POST,"restart")==200 && rebootAt && !commandClient());
  std::cout<<sunrail::Profile<<" HTTP handlers passed: login, subnet, headers, recovery, permissions, admin, challenge and link loss.\n";
}
#endif
