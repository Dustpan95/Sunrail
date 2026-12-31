// Drive the production HTTP handlers, acquisition scheduler and HEX decoder.
// No GPIO, charger, Wi-Fi or physical flash.
#define SUNRAIL_EDITOR_FIXTURE
#include "admin.cpp"
#include <vector>
using E=sunrail::VeSettings;
using namespace std;
struct Solar {
  map<int,uint32_t> reg;
  vector<int> writes;
  uint16_t pid=0xA056, fw=0x4174;
  int reject=0, badAck=0, ignore=0, skip=0;
  bool lost=false;
  Solar(){
    clockMs+=90000;
    bus=Acquisition{};gate=CommandGate{};cfg=Config{};
    strcpy(cfg.admin,"fixtureAdmin");cfg.limitCap=25;
    WiFi.online=true;
    writingOn=WebRoute::Closed;
    bus.product=pid;bus.firmware=fw;bus.hadLink=true;bus.info=4;
#ifdef SUNRAIL_C6
    bus.receiveOnly=false;cfg.veDuplex=true;
#endif
    for(int j:{0,1,3,4})bus.samples[j]={13.25,clockMs,0};
    victronPort()=FakePort{};
    reg={{0x010A,0x33424850},{0x0140,0x20c4772},{0x0202,2},{0x0200,1},{0x0201,4},
      {0xEDDF,300},{0xEDCE,0x180c},{0x2211,800},{0x2212,1740},{0xEDEF,12},
      {0xEDD5,1325},{0xEDD7,45},{0xEDEC,65535},{0xEDEA,12},{0xEDF1,255},
      {0xEDF0,200},{0xEDF7,1420},{0xEDF6,1350},{0xEDFB,200},{0xED2E,10},
      {0xEDE6,65535},{0xEDF4,1610},{0xEDE4,8},{0xEDE3,100},{0xEDAB,0x31},
      {0xED9C,1210},{0xED9D,1320},{0x2031,65535}};
    reg[0x0140]|=(1<<9)|(1<<11)|(1<<19)|(1<<25);
#ifndef SUNRAIL_VICTRON
    bus.lastBasic=clockMs; bus.pack.v=13.25;bus.pack.fets=3;bus.pack.series=4;
#endif
  }
  void step(){
    clockMs+=70;
    auto &p=victronPort();p.sent.clear();
    if(cfg.bms)bus.lastBasic=clockMs;
    bus.tick(cfg.bms,webWriteActive());
    // A regular telemetry GET may already be on the wire as the editor finishes.
    if(p.sent.empty())return;
    wire::Hex h;int result=0;
    for(auto ch:p.sent)result=h.feed(ch);
    assert(result==1);
    uint8_t *q=h.bytes;int id=q[0]==1||q[0]==4?q[0]:wire::le(q+1);
    assert(id!=0x0205 && id!=0xEDCA && id!=0xEDFC);
    int cmd=q[0],w=0,flag=0;
    vector<int> v;
    if(id==1||id==4){
      cmd=id==1?5:1;v=id==1?vector<int>{fw&255,fw>>8}:vector<int>{0,pid&255,pid>>8,255};
    }else{
      assert(cmd==7||cmd==8);
      w=id==0x010A?4:0;
      for(int j=0;j<E::Count;j++)if(E::def(j).id==id)w=E::width(j);
      for(auto &r:regs)if(r.id==id)w=r.width;
      assert(w && !q[3]);
      if(cmd==8){
        assert(h.n==w+5);writes.push_back(id);
        if(reject==id)flag=4;
        if(lost)return;
        if(!flag&&ignore!=id){
          uint32_t n=0;
          for(int j=w-1;j>=0;j--)n=n*256+q[4+j];
          reg[id]=n;
          if(id==0x2004)reg[0x0201]=n==1?7:5;
          if(id==0xEDF1&&n!=255)reg[id]=8;
        }
      }else if(skip==id)flag=1;
      v={id&255,id>>8,flag};
      if(!flag)for(int j=0;j<w;j++)
        v.push_back(cmd==8 && badAck!=id && id!=0xEDF1?q[4+j]:((reg[id]>>(j*8))&255));
      if(badAck==id&&cmd==8)v[3]^=1;
    }
    string s=":"+to_string(cmd);
    uint8_t sum=0x55-cmd;
    for(auto x:v)sum-=x;
    v.push_back(sum);
    char pair[3];for(auto x:v){snprintf(pair,sizeof pair,"%02X",unsigned(x));s+=pair;}
    p.input(s+"\n");
  }
  void finish(){
    for(int t=0;t<750&&bus.editor.busy();t++)step();
    assert(!bus.editor.busy());
  }
  int scan(){return http.request(HTTP_POST,"victron",R"({"read":true})");}
  void load(){
    size_t n=writes.size();assert(scan()==202);finish();
    if(!bus.editor.ready)cerr<<bus.editor.status<<" register "<<bus.editor.requestId<<"\n";
    assert(bus.editor.ready&&writes.size()==n);
    assert(http.request(HTTP_GET,"victron")==200);
    DynamicJsonDocument report(12000);assert(!deserializeJson(report,http.response));
    assert(report["ready"]==true && report["values"]["temperature_c"].isNull());
    assert(report["values"]["limit_a"]==reg[0xEDF0]/10.);
  }
  int save(string change,string battery="lfp"){
    auto nonce=live(true,true);
    string payload=R"({"battery":")"+battery+R"(","snapshot":)"+to_string(bus.editor.snapshot)
      +R"(,"challenge":)"+to_string(nonce)+R"(,"changes":{)"+change+"}}";
    int code=http.request(HTTP_POST,"victron",payload);
    if(code==202){
      assert(http.request(HTTP_POST,"victron",payload)==409);
      assert(http.request(HTTP_POST,"charger","{}")==409);
      assert(http.request(HTTP_POST,"rescan")==409);
      assert(!canUpload());
      finish();
      if(!bus.editor.success)cerr<<"Stopped: "<<bus.editor.status<<" field "<<bus.editor.target
        <<" register "<<bus.editor.requestId<<" after "<<writes.size()<<" SETs\n";
      assert(http.request(HTTP_POST,"victron",payload)==409);
    }
    return code;
  }
};
int main(){
  registerRoutes();
  {
    Solar f;
    http.password="wrong";assert(f.scan()==401 && http.request(HTTP_GET,"victron")==401);
    http.password=cfg.admin;http.headers["X-Sunrail"]="";assert(f.scan()==403);
    http.headers["X-Sunrail"]="1";http.peer={0x0a0802b1};assert(f.scan()==403);
    http.peer={0x0a0801b1};ota.pending=true;assert(f.scan()==403);ota.pending=false;
#ifdef SUNRAIL_C6
    bus.receiveOnly=true;assert(f.scan()==409);bus.receiveOnly=false;
#endif
    f.load();
    for(const char *p:{R"("limit_a":30)",R"("limit_a":0)",R"("limit_a":20)",R"("limit_a":5.55)",
      R"("limit_a":"5")",R"("limit_a":true)",R"("0xEDF0":1)",R"("tx":4)",R"("rx":1)",R"("managed":0)",
      R"("profile":8)",R"("profile":1)",R"("configured_v":24)",R"("absorb_v":14.7)",R"("float_v":14.5)",
      R"("equalize_days":1)",R"("manual":1)",R"("comp_mv_k":-1)",R"("absorb_h":13)",
      R"("clock_min":1440)",R"("night_v":12,"day_v":12.4)",R"("low_v":13,"load_mode":5,"high_v":11)"})
      assert(f.save(p)==409);
    assert(f.writes.empty());
    assert(f.save(R"("limit_a":18.5,"float_v":13.4,"adaptive":1,"cold_cutoff_c":-2.25,"cold_limit_a":0)")==202);
    assert(bus.editor.success && f.writes.size()==5 && f.reg[0xEDF0]==185 && f.reg[0xEDF6]==1340 &&
           f.reg[0xEDE0]==uint16_t(-225) && f.reg[0xEDE6]==0);
    f.load();assert(f.save(R"("limit_a":17)")==409);
  }
  {
    Solar f;f.load();
    assert(f.save(R"("load_mode":5,"lighting":1,"high_v":14,"low_v":13.5,"event0":{"anchor":3,"offset_min":-35,"percent":80})")==202);
    assert(bus.editor.success && f.writes.size()==4 && f.writes.back()==0xEDAB);
    assert(f.reg[0xEDAB]==0xb5 && f.reg[0xEDA0]==0x5003ffdd);
  }
  for(int i=0;i<9;i++){
    Solar f;f.load();
    if(i==0)f.reg[0x010A]++;
    if(i==1)f.reg[0xEDF0]++;
    if(i==2)f.reg[0x200E]=4;
    if(i==3)f.reg[0xEDDA]=2;
    if(i==4)f.reg[0x0207]=512;
    if(i==5)f.pid=0xA057;
    if(i==6)f.fw=0x4175;
    if(i==7)f.reg[0xEDE8]=1;
    if(i==8)f.reg[0x0202]=0;
    assert(f.save(R"("limit_a":10)")==202 && !bus.editor.success && f.writes.empty());
  }
  for(int i=0;i<4;i++){
    Solar f;f.load();
    if(i==0)f.lost=true;
    if(i==1)f.ignore=0xEDF0;
    if(i==2)f.badAck=0xEDF0;
    if(i==3)f.reject=0xEDF0;
    assert(f.save(R"("limit_a":16)")==202 && f.writes.size()==1);
    assert(!bus.editor.success && bus.editor.uncertain==(i!=3) && !bus.editor.done);
    assert(f.scan()==202);f.finish();assert(f.writes.size()==1);
  }
  {
    Solar f;f.load();f.reject=0xEDF6;
    assert(f.save(R"("limit_a":15,"float_v":13.4,"tail_a":2)")==202);
    assert(bus.samples[27].flag==0 && bus.samples[27].value==15.0);
    assert(f.writes.size()==2 && bus.editor.done==E::fieldBit(E::Limit) && bus.editor.failedFlag==4);
    assert(http.request(HTTP_GET,"victron")==200 && http.response.find("\"verified\":{\"limit_a\":15}")!=string::npos);
  }
  {
    Solar f;f.reg[0x0140]=2;f.load();
    for(const char *bad:{R"("adaptive":0)",R"("equalize_pct":10)",R"("lighting":1)",R"("load_mode":1)"})
      assert(f.save(bad)==409);
    assert(f.writes.empty());
  }
  {
    Solar f;cfg.limitCap=0;f.load();assert(f.save(R"("limit_a":10)")==409 && f.writes.empty());
  }
  {
    Solar f;f.load();assert(f.save(R"("tail_a":1.7,"absorb_h":4.25,"rebulk_v":0.2,"absorb_v":14.1)")==202);
    assert(bus.editor.success && f.reg[0xEDE7]==17 && f.reg[0xEDFB]==425 && f.reg[0xED2E]==20 && f.reg[0xEDF7]==1410);
  }
  {
    Solar f;f.load();assert(f.save(R"("clock_min":875)")==202 && bus.editor.success && f.reg[0x2031]==875);
  }
  {
    Solar f;f.load();assert(f.save(R"("night_v":11.6,"day_v":12.3,"sunset_min":14,"sunrise_min":11,"midnight_min":-10,"dim_s":3,"load_mode":7,"aes_min":25)")==202);
    assert(bus.editor.success && f.reg[0xEDAB]==0x37 && f.reg[0xEDA7]==uint16_t(-10) && f.reg[0xED90]==25);
  }
  {
    Solar f;f.skip=0xEDA0;f.load();assert(!bus.editor.has(E::Event0));
    clockMs+=300000;for(int j:{0,1,3,4})bus.samples[j].at=clockMs;
    if(cfg.bms)bus.lastBasic=clockMs;
    assert(f.save(R"("limit_a":11)")==409 && f.writes.empty());
  }
  {
    Solar f;f.reg[0x0200]=4;f.reg[0x0201]=0;f.load();
    assert(f.save(R"("profile":1)")==202&&bus.editor.success&&f.reg[0xEDF1]==8);
  }
  {
    Solar f;f.reg[0x0200]=4;f.reg[0x0201]=0;f.load();
    assert(f.save(R"("configured_v":0)")==202&&bus.editor.success&&f.reg[0xEDEA]==0);
  }
  {
    Solar f;f.load();auto n=live(true,true);
    string payload="{\"battery\":\"lfp\",\"snapshot\":"+to_string(bus.editor.snapshot)+
      ",\"challenge\":"+to_string(n)+",\"changes\":{\"limit_a\":12}}";
    assert(http.request(HTTP_POST,"victron",payload)==202);
    for(int i=0;i<12;i++)f.step();
    WiFi.online=false;f.step();WiFi.online=true;
    assert(!bus.writing()&&f.writes.empty());
  }
#ifdef SUNRAIL_VICTRON
  {
    Solar f;f.reg[0x0200]=4;f.reg[0x0201]=0;f.reg[0xEDD5]=2610;f.load();
    assert(f.save(R"("configured_v":24)")==202 && bus.editor.success && f.reg[0xEDEA]==24);
  }
  {
    Solar f;f.reg[0x0200]=4;f.reg[0x0201]=0;f.reg[0xEDF1]=8;f.load();
    assert(f.save(R"("float_v":13.4)")==409 && f.writes.empty());
    assert(f.save(R"("profile":255)")==202 && bus.editor.success && f.reg[0xEDF1]==255);
  }
  {
    Solar f;f.load();assert(f.save(R"("manual":1)","flooded")==202&&bus.editor.success&&f.reg[0x0201]==7);
    f.load();assert(f.save(R"("manual":2)","flooded")==202&&bus.editor.success);
  }
  {
    Solar f;f.load();
    assert(f.save(R"("comp_mv_k":-16,"equalize_days":7,"equalize_pct":10,"equalize_stop":1,"equalize_h":1.25)","flooded")==202);
    assert(bus.editor.success && f.reg[0xEDF2]==uint16_t(-1600) && f.writes.back()==0xEDFD);
  }
#else
  {Solar f;f.load();bus.pack.protect=1;assert(f.save(R"("limit_a":9)")==409 && f.writes.empty());}
#endif
  cout<<sunrail::Profile<<" MPPT editor passed: LAN, field types, guarded writes, fresh reads, staged changes, lost replies, link loss and no replay.\n";
}
