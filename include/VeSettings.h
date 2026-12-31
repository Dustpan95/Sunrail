#pragma once
#include "Protocol.h"
#include <ArduinoJson.h>
#include <math.h>

// SmartSolar MPPT 100/30, BlueSolar HEX rev 18, pp. 7–18 and 21–24.
// Keep IDs, wire types and permissions here. A caller cannot supply a register,
// width or scale. The last two entries are logical operations, never polled.
namespace sunrail {
struct VeSettings {
  enum Key {
    Caps, Mask, Mode, Stage, Fault, Off, Network, Managed, Rated, Range, MinV, MaxV,
    System, Battery, Amps, Temp, Tx, Rx,
    ConfigV, Profile, Limit, Absorb, FloatV, Adaptive, Duration, Tail, Rebulk,
    Comp, Cold, ColdA, EqV, EqPct, EqStop, EqHours, Days,
    Load, Low, High, Aes, Night, DayV, Sunset, Sunrise, Shift, Speed,
    Event0, Event1, Event2, Event3, Event4, Event5, Clock, Lighting, Manual, Count
  };
  static_assert(Count<64,"transaction mask");
  struct RegDef { const char *key; uint16_t id; int8_t bytes; uint8_t scale; };
  static const RegDef &def(int i) {
    // A negative width denotes a signed value. Scale is the units divisor.
    static constexpr RegDef map[]={
      {"caps",0x0140,4,1},{"mask",0x0202,4,1},{"mode",0x0200,1,1},
      {"stage",0x0201,1,1},{"error",0xEDDA,1,1},{"off",0x0207,4,1},
      {"network",0x200E,1,1},{"managed",0xEDE8,1,1},{"rated_a",0xEDDF,2,10},
      {"range",0xEDCE,2,1},{"min_v",0x2211,2,100},{"max_v",0x2212,2,100},
      {"system_v",0xEDEF,1,1},{"terminal_v",0xEDD5,2,100},{"out_a",0xEDD7,2,10},
      {"temperature_c",0xEDEC,2,100},{"tx",0xED9E,1,1},{"rx",0xED98,1,1},
      {"configured_v",0xEDEA,1,1},{"profile",0xEDF1,1,1},{"limit_a",0xEDF0,2,10},
      {"absorb_v",0xEDF7,2,100},{"float_v",0xEDF6,2,100},{"adaptive",0xEDFE,1,1},
      {"absorb_h",0xEDFB,2,100},{"tail_a",0xEDE7,2,10},{"rebulk_v",0xED2E,2,100},
      {"comp_mv_k",0xEDF2,-2,100},{"cold_cutoff_c",0xEDE0,-2,100},{"cold_limit_a",0xEDE6,2,10},
      {"equalize_v",0xEDF4,2,100},{"equalize_pct",0xEDE4,1,1},{"equalize_stop",0xEDE5,1,1},
      {"equalize_h",0xEDE3,2,100},{"equalize_days",0xEDFD,1,1},
      {"load_mode",0xEDAB,1,1},{"low_v",0xED9C,2,100},{"high_v",0xED9D,2,100},
      {"aes_min",0xED90,2,1},{"night_v",0xED9A,2,100},{"day_v",0xED99,2,100},
      {"sunset_min",0xED96,2,1},{"sunrise_min",0xED97,2,1},{"midnight_min",0xEDA7,-2,1},
      {"dim_s",0xED9B,1,1},{"event0",0xEDA0,4,1},{"event1",0xEDA1,4,1},
      {"event2",0xEDA2,4,1},{"event3",0xEDA3,4,1},{"event4",0xEDA4,4,1},
      {"event5",0xEDA5,4,1},{"clock_min",0x2031,2,1},
      {"lighting",0xEDAB,1,1},{"manual",0x2004,1,1}
    };
    static_assert(sizeof map/sizeof *map==Count,"missing MPPT field");
    return map[i];
  }
  static uint64_t fieldBit(int i) {return uint64_t(1)<<i;}
  static uint64_t group(int a,int b) {return fieldBit(b+1)-fieldBit(a);}
  static int width(int i) {return abs(int(def(i).bytes));}
  static bool event(int i) {return i>=Event0 && i<=Event5;}
  static bool dynamic(int i) {return i==Stage||i==Fault||i==Off||i==Battery||i==Amps||i==Temp||i==Clock;}
  enum Phase {Idle, Identity, Application, SerialNo, Scan, Guard, Send, Confirm};
  Phase phase=Idle;
  bool busy() const {return phase!=Idle;}
  bool saving=false, inFlight=false, ready=false, success=false, uncertain=false;
  bool lithium=false, flooded=false;
  uint32_t snapshot=0;
  uint64_t startAt=0, sentAt=0, readAt=0, lastStore=0;
  uint64_t available=0, selected=0, done=0;
  uint32_t old[Count]{}, proposed[Count]{}, actual[Count]{};
  uint8_t serial[32]{}, serialLen=0;
  uint8_t flags[Count]{};
  int index=0, target=-1, guard=0, ceiling=0, failedFlag=0;
  uint16_t requestId=0;
  char frame[24]{};
  const char *status="Read settings from the charger first.";
  bool has(int i) const {return (available&fieldBit(i))!=0;}
  bool cap(int n) const {return (old[Caps]&(1UL<<n))!=0;}
  bool changed(int i) const {return (selected&fieldBit(i))!=0;}
  bool eligible(int k) const {
    switch(k) {
      case Managed: return cap(14);
      case Tx: return cap(10)||cap(19);
      case Rx: return cap(18);
      case Adaptive: return cap(4);
      case EqV: return cap(5)||cap(6);
      case EqPct: case EqHours: case EqStop: case Days: return cap(6);
      case Load: return cap(19);
      case Low: case High: return has(Load)&&(cap(11)||cap(25));
      case Aes: return has(Load)&&cap(25);
      default: return k<Night || (cap(9)&&has(Load));
    }
  }
  bool fresh(uint64_t now) const {return ready && now-readAt<300000;}
  void stop(const char *why,bool ok=false) {
    phase=Idle; inFlight=false; success=ok; status=why;
    ready=ok&&!saving;
  }
  void cancel() {
    if(busy()) stop(uncertain?"Link lost after SET. Result unknown. Read again.":
                    "Cancelled. Check the link and read again.");
    ready=false;
  }
  bool valid(uint64_t now,bool armed) {
    if(busy() && (!armed || now-startAt>=45000 || ((inFlight || phase==Send) && now-sentAt>=400))) cancel();
    return busy();
  }
  void read(uint64_t now,uint32_t token,int capA) {
    snapshot=token?token:1; ceiling=capA;
    selected=done=available=0; serialLen=0; failedFlag=0;
    memset(flags,0,sizeof flags);memset(old,0,sizeof old);memset(actual,0,sizeof actual);readAt=0;requestId=0;
    saving=uncertain=ready=success=inFlight=false;
    target=-1; startAt=now; phase=Identity;
    status="Reading the connected charger.";
  }
  static bool number(JsonVariantConst v,int scale,int &out){
    if(!v.is<double>()||v.is<bool>())return false;
    double x=v.as<double>()*scale;
    if(!isfinite(x)||x < -65535 || x>65535 || fabs(x-round(x))>0.00001)return false;
    out=int(round(x));return true;
  }
  bool parse(int k,JsonVariantConst v,uint32_t &raw) const {
    if(event(k)){
      int anchor,offset,percent;
      if(!v.is<JsonObjectConst>() || v.size()!=3 ||
         !number(v["anchor"],1,anchor)||anchor<1||anchor>3 ||
         !number(v["offset_min"],1,offset)||abs(offset)>720 ||
         !number(v["percent"],1,percent)||percent<0||percent>100)return false;
      raw=uint16_t(offset)|(uint32_t(anchor)<<16)|(uint32_t(percent)<<24);
      return true;
    }
    int n;
    if(!number(v,def(k).scale,n))return false;
    if(k==ColdA && n==-10)n=65535; // -1 A in the API = follow maximum
    if((def(k).bytes<0 && (n < -32768 || n>32767)) ||
       (def(k).bytes>0 && (n<0|| (width(k)==1 && n>255))))return false;
    raw=uint16_t(n);
    if(k==Profile && n!=255 && n!=1)return false; // 1 requests the physical selector
    if(k==ConfigV && n!=0 && n!=12 && n!=24)return false;
    if(k==Manual && n!=1 && n!=2)return false;
    if((k==Lighting||k==Adaptive||k==EqStop) && n>1)return false;
    if(k==Load && n>7)return false;
    return true;
  }
  // Work in integer wire units. Never infer a battery chemistry from voltage.
  const char *check(const uint32_t *v) const {
    bool stopping=changed(Manual)&&proposed[Manual]==2;
    if(!(v[Mask]&2) || v[Network] || (has(Managed)&&v[Managed]) ||
       (v[Mode]!=1 && v[Mode]!=4))return "Requires a standalone charger with remote control enabled.";
    if(stopping)return v[Stage]==7?nullptr:"Manual equalization is not active.";
    if(v[Fault] || (v[Off]&~uint32_t(5)) ||
       (v[Stage]!=0 && v[Stage]!=3 && v[Stage]!=4 && v[Stage]!=5))
      return "Check charger fault, off reason, remote control or charge stage.";
    if(!v[Rated] || v[Rated]>300 || v[Limit]>300 || !v[Profile] ||
       (v[Profile]!=255 && v[Profile]>8))return "Unexpected charger rating, limit or preset.";
    const unsigned sys=changed(ConfigV)&&proposed[ConfigV]?proposed[ConfigV]:v[System];
    if((sys!=12&&sys!=24) || sys<(v[Range]&255) || sys>(v[Range]>>8) ||
       (sys==12?(v[Battery]<800||v[Battery]>1740):(v[Battery]<=1740||v[Battery]>3480)))
      return "Check terminal voltage, battery bank and rated system voltages.";
    if(changed(ConfigV)||changed(Profile)){
      if(v[Mode]!=4 || v[Stage]!=0)return "Disable charging first. Verify the new curve before re-enabling.";
      if(changed(Profile)&&!cap(1))return "No rotary selector detected.";
      return nullptr;
    }
    if(changed(Limit) && (!ceiling || proposed[Limit]<10 || proposed[Limit]>v[Rated] ||
       proposed[Limit]>unsigned(ceiling)*10))return "Charge current exceeds the commissioned ceiling or charger rating, or is below 1 A.";
    const unsigned mult=sys/12;
    const auto &p=proposed;
    if(changed(Limit) && ((has(Tail)&&p[Tail]>p[Limit])||
       (has(ColdA)&&p[ColdA]!=65535&&p[ColdA]>p[Limit])))
      return "Reduce tail or cold current to the new maximum first.";
    if(selected&group(Absorb,Days)){
      if(v[Profile]!=255)return "Select User defined first, then read the charger again.";
      const auto lo=v[MinV],hi=v[MaxV];
      if(!has(MinV)||!has(MaxV)||!lo||hi<=lo)return "Charger voltage boundaries unavailable.";
      if(p[Absorb]<lo||p[Absorb]>hi||p[FloatV]<lo||p[FloatV]>hi||
         p[FloatV]>p[Absorb]||p[FloatV]<800*mult||p[Absorb]>1740*mult)
        return "Use the charger voltage range and keep float at or below absorption.";
      if((changed(Duration)&&p[Duration]>1298) || (changed(Tail)&&p[Tail]>p[Limit]) ||
         (changed(Rebulk)&&p[Rebulk]>p[FloatV]-800*mult))
        return "Check absorption time, tail current and re-bulk threshold.";
      if((changed(Comp)&&abs(int(int16_t(p[Comp])))>int(2100*mult)) ||
         (changed(Cold)&&(int16_t(p[Cold])< -4000 || int16_t(p[Cold])>6000)) ||
         (changed(ColdA)&&p[ColdA]!=65535&&p[ColdA]>p[Limit]))
        return "Check the bank temperature coefficient, threshold and cold current.";
      if(lithium && (p[Absorb]>1460*mult || p[Comp] || (has(Days)&&p[Days])))
        return "Lithium requires no equalization, zero voltage compensation and at most 14.6 V per 12 V bank.";
    }
    if((selected&group(EqV,EqHours)) || ((selected&group(Absorb,Days))&&has(Days)&&p[Days]) || changed(Manual)){
      if(!flooded||lithium||v[Profile]==8)return "Equalization requires a compatible flooded battery.";
      if(!has(EqV)||!has(MaxV)||p[EqV]<p[Absorb]||p[EqV]>v[MaxV]||p[EqV]>1740*mult ||
         (has(EqPct)&&(!p[EqPct]||p[EqPct]>100)) || (has(EqHours)&&(!p[EqHours]||p[EqHours]>1298)) ||
         (has(Days)&&p[Days]>250))return "Check equalization voltage, current, duration and interval.";
      if(changed(Manual) && (v[Mode]!=1||(v[Stage]!=4&&v[Stage]!=5)||!v[Amps]||v[Amps]>300))
        return "Start only during absorption or float with charging current.";
    }
    if(selected&group(Load,Clock)){
      unsigned mode=p[Load]&15;
      if((p[Load]&128) && !cap(9))return "Streetlighting unsupported.";
      if(mode>7 || (mode>=5 && (!has(Low)||!has(High)||p[Low]>=p[High]||
         p[Low]<800*mult || p[High]>1740*mult)) || (mode==7 && !has(Aes)) ||
         (mode>=5 && mode<=6 && !cap(11)) ||
         ((changed(Low)||changed(High))&&mode<5) || (changed(Aes)&&(mode!=7||p[Aes]>1440)))
        return "Check load mode, low/high thresholds and AES support.";
      if(changed(DayV)||changed(Night)){
        auto night=p[Night]?p[Night]:1140,day=p[DayV]?p[DayV]:1190;
        if(!has(Night)||!has(DayV)||day<night+50||day>10000||night<1140)
          return "Sunrise must exceed sunset by at least 0.50 V. Use zero for defaults.";
      }
      if((changed(Sunset)&&p[Sunset]>60)||(changed(Sunrise)&&p[Sunrise]>60)||
         (changed(Shift)&&abs(int(int16_t(p[Shift])))>720)||(changed(Speed)&&p[Speed]>9)||
         (changed(Clock)&&p[Clock]>=1440))return "Check solar clock, delays, shift or dimming speed.";
    }
    return nullptr;
  }
  const char *save(JsonObjectConst doc,uint64_t now,bool jbd,uint64_t lastLimit) {
    if(!fresh(now)||busy()||!doc["snapshot"].is<uint32_t>()||doc["snapshot"]!=snapshot)
      return "Read fresh settings before saving.";
    if(doc.size()!=4||!doc["changes"].is<JsonObjectConst>()||
       !doc["battery"].is<const char *>())return "Expected snapshot, challenge, battery and changes.";
    JsonObjectConst changes=doc["changes"];
    if(!changes.size()||changes.size()>12)return "Submit one to twelve named changes.";
    flooded=doc["battery"]=="flooded";
    lithium=doc["battery"]=="lfp";
    if((!flooded&&!lithium&&doc["battery"]!="lead") || (!lithium&&(jbd||old[Profile]==8)))
      return "Confirm the connected battery type. Four-cell JBD and lithium presets require LFP.";
    selected=done=0; failedFlag=0;
    memcpy(proposed,old,sizeof old);
    for(JsonPairConst pair:changes){
      int k=ConfigV;
      for(;k<Count;k++)
        if(pair.key().size()==strlen(def(k).key)&&!strcmp(pair.key().c_str(),def(k).key))break;
      if(k==Count || (k==Manual?!cap(5):k==Lighting?(!cap(9)||!has(Load)):!has(k)))
        return "Unknown, unavailable or read-only field.";
      uint32_t n;
      if(!parse(k,pair.value(),n))return "Invalid field type, precision, option or timer event.";
      if(k==Lighting)proposed[Load]=(proposed[Load]&127)|(n<<7);
      else if(k==Load)proposed[Load]=(proposed[Load]&240)|n;
      else {
        if(k==Profile && n==1 && old[Profile]!=255)continue;
        if(k==Manual||old[k]!=n){proposed[k]=n;selected|=fieldBit(k);}
      }
    }
    if(proposed[Load]!=old[Load])selected|=fieldBit(Load);
    if(!selected)return "No changes. Nothing written.";
    if((selected&(fieldBit(Profile)|fieldBit(ConfigV)|fieldBit(Manual)|fieldBit(Clock))) && (selected&(selected-1)))
      return "Save profile, system voltage, clock or manual action separately and read again.";
    if((lastStore && now-lastStore<60000 && !changed(Manual))||
       (changed(Limit)&&lastLimit&&now-lastLimit<60000))return "Wait 60 seconds between persistent saves.";
    if(const char *why=check(old))return why;
    target=-1; saving=true; ready=success=uncertain=inFlight=false;
    startAt=now; phase=Identity; status="Rechecking identity, operating conditions and snapshot.";
    return nullptr;
  }
  void next() {
    uint64_t todo=selected&~done;
    if(!todo){stop("All changes verified by independent charger reads.",true);return;}
    // Widen paired bounds before narrowing them. Enable periodic actions last.
    for(int i=ConfigV;i<Count;i++)if(todo&fieldBit(i)){target=i;break;}
    auto before=[&](int a,int b){
      if(target==a && (todo&fieldBit(b)))target=b;
    };
    if(target==Limit&&proposed[Limit]<old[Limit]){
      if((todo&fieldBit(Tail)) && old[Tail]>proposed[Limit])target=Tail;
      else if((todo&fieldBit(ColdA)) && old[ColdA]!=65535 && old[ColdA]>proposed[Limit])target=ColdA;
    }
    if(proposed[Absorb]<old[FloatV])before(Absorb,FloatV);
    if((todo&fieldBit(Days)) && !proposed[Days])target=Days;
    if(target==Load)for(int k=Low;k<=Event5;k++)if(todo&fieldBit(k)){target=k;break;}
    if(proposed[Low]>=old[High])before(Low,High);
    if((proposed[Night]?proposed[Night]:1140)+50>(old[DayV]?old[DayV]:1190))before(Night,DayV);
    guard=0; phase=Guard;
  }
  // Re-check safety, serial and the old value at each individual SET boundary.
  enum { SerialGuard=-1, OldValueGuard=-2, Checked=-3 };
  int guardKey() const {
    static const int keys[]={Mask,Network,Managed,Mode,System,Profile,Battery,Amps,Off,Fault,Stage,
                             SerialGuard,OldValueGuard,Checked};
    if(keys[guard]==OldValueGuard)return target==Manual?int(Stage):target;
    return keys[guard];
  }
  void advance() {
    if(phase==Scan){
      while(index<=Clock && (!eligible(index)||(saving&&!has(index))))++index;
      if(index<=Clock)return;
      if(!saving){readAt=sentAt;stop("Fresh settings. No writes sent.",true);return;}
      if(const char *why=check(actual)){stop(why);return;}
      next();
    }
    if(phase==Guard){
      if(guardKey()==Managed&&!has(Managed))++guard;
      if(guardKey()==Checked){
        if(const char *why=check(actual)){stop(why);return;}
        if(target==Clock&&actual[Clock]==proposed[Clock]){done|=fieldBit(Clock);next();return;}
        phase=Send;
      }
    }
  }
  const char *request(uint64_t now,bool armed,bool batteryOK){
    if(!valid(now,armed)||inFlight)return nullptr;
    if(saving && !batteryOK){cancel();return nullptr;}
    sentAt=now;inFlight=true;requestId=0;
    if(phase==Identity)return ":451\n";
    if(phase==Application)return ":154\n";
    if(phase==SerialNo || (phase==Guard&&guardKey()==SerialGuard))index=-1;
    else if(phase==Guard)index=guardKey();
    else if(phase==Send)index=target;
    else if(phase==Confirm)index=target==Manual?Stage:target;
    requestId=index<0?0x010A:def(index).id;
    if(phase!=Send){
      char buf[12];wire::get(buf,requestId);strcpy(frame,buf);return frame;
    }
    // No retry path. Exactly one SET is followed by an independent GET.
    const int n=width(target);
    unsigned lo=requestId&255,hi=requestId>>8;
    uint8_t sum=uint8_t(0x55-8-lo-hi);
    int pos=snprintf(frame,sizeof frame,":8%02X%02X00",lo,hi);
    for(int j=0;j<n;j++){
      unsigned byte=(proposed[target]>>(8*j))&255;
      sum-=byte;pos+=snprintf(frame+pos,sizeof frame-pos,"%02X",byte);
    }
    snprintf(frame+pos,sizeof frame-pos,"%02X\n",unsigned(sum));
    uncertain=true;if(target!=Manual)lastStore=now;
    status="SET sent. Waiting for acknowledgment and separate readback.";
    return frame;
  }
  bool accepts(const uint8_t *b,int n) const {
    if(!inFlight||n<2)return false;
    if(b[0]==3||b[0]==4)return true;
    if(phase==Identity)return b[0]==1;
    if(phase==Application)return b[0]==5;
    return n>=5&&b[0]==(phase==Send?8:7)&&wire::le(b+1)==requestId;
  }
  void reply(const uint8_t *b,int n){
    if(!accepts(b,n))return;
    inFlight=false;
    if(b[0]==3||b[0]==4){stop("Charger protocol error. Read again.");return;}
    if(phase==Identity){
      if(wire::productId(b,n)!=0xA056){stop("This editor requires SmartSolar 100/30 PID A056.");return;}
      phase=Application;return;
    }
    if(phase==Application){
      if(n!=4||wire::le(b+1)!=0x4174){stop("Unqualified firmware. This editor targets application 1.74.");return;}
      phase=SerialNo;return;
    }
    if(b[3]){
      if(!saving && index>=0 && (b[3]==1||b[3]==2) &&
         (index==Tx||index==Rx||index==Temp||index==MinV||index==MaxV||index>=Adaptive)){
        flags[index]=b[3];++index;advance();return;
      }
      failedFlag=b[3];
      if(phase==Send)uncertain=false; // explicit charger refusal, not an ACK timeout
      stop("Charger rejected a register. Inspect the flag and read again.");return;
    }
    if(index==-1){
      const int len=n-5;
      if(len<1||len>int(sizeof serial)||!b[4]||b[4]==255){stop("No usable serial number.");return;}
      if(saving && (len!=serialLen||memcmp(serial,b+4,len))){stop("Charger identity changed.");return;}
      if(!saving){serialLen=len;memcpy(serial,b+4,len);}
      if(phase==Guard)++guard;
      else {phase=Scan;index=0;}
      advance();return;
    }
    const int w=width(index);
    if(n!=5+w){stop("Unexpected register length. Read again.");return;}
    const uint32_t raw=w==1?b[4]:w==2?wire::le(b+4):wire::u32(b+4);
    if(phase==Scan||phase==Guard){
      if(saving && !dynamic(index) && raw!=((done&fieldBit(index))?proposed[index]:old[index])){
        stop("Settings changed on the charger. Read again before editing.");return;
      }
      actual[index]=raw;
      if(!saving){old[index]=raw;available|=fieldBit(index);}
      if(phase==Guard)++guard;else ++index;
      advance();return;
    }
    const bool rotary=target==Profile&&proposed[Profile]==1;
    bool match=rotary?(raw>=1&&raw<=8):raw==proposed[target];
    if(phase==Send){
      if(!match){stop("SET acknowledgment mismatch. Read again.");return;}
      phase=Confirm;return;
    }
    if(target==Manual)match=proposed[Manual]==1?raw==7:(raw==0||raw==3||raw==4||raw==5);
    if(!match){stop("Readback mismatch. Result unverified. Read fresh settings.");return;}
    actual[index]=raw;done|=fieldBit(target);uncertain=false;
    next();
  }
  static void put(JsonObject o,int k,uint32_t raw) {
    const char *name=def(k).key;
    if(event(k)){
      auto e=o.createNestedObject(name);
      e["anchor"]=(raw>>16)&255;e["offset_min"]=int16_t(raw);e["percent"]=raw>>24;
    }else if(k==Load)o[name]=raw&15;
    else if(k==Temp){if(raw==65535)o[name]=nullptr;else o[name]=(int(raw)-27315)/100.0;}
    else if(k==ColdA&&raw==65535)o[name]=-1;
    else if(k==Clock&&raw==65535)o[name]=nullptr;
    else if(def(k).bytes<0)o[name]=double(int16_t(raw))/def(k).scale;
    else if(def(k).scale==1)o[name]=raw;
    else o[name]=double(raw)/def(k).scale;
  }
  void report(JsonObject o,uint64_t now) const {
    o["snapshot"]=snapshot;o["busy"]=busy();o["saving"]=saving;o["ok"]=success;
    o["ready"]=fresh(now);o["status"]=status;o["ceiling_a"]=ceiling;
    o["uncertain"]=uncertain;o["flag"]=failedFlag;o["register"]=requestId;
    if(target>=0)o["field"]=def(target).key;
    if(readAt)o["age_ms"]=now-readAt;
    if(busy())return;
    auto values=o.createNestedObject("values"), skipped=o.createNestedObject("unsupported");
    auto verified=o.createNestedObject("verified");
    auto pending=o.createNestedArray("unverified");
    for(int k=0;k<Count;k++){
      if(flags[k])skipped[def(k).key]=flags[k];
      if(has(k))put(values,k,old[k]);
      if(done&fieldBit(k)){
        if(k==Manual)verified["stage"]=actual[Stage];else put(verified,k,actual[k]);
        if(k==Load)verified["lighting"]=int((actual[Load]>>7)&1);
      }else if(saving&&changed(k))pending.add(def(k).key);
    }
    if(has(Load)&&cap(9))values["lighting"]=int((old[Load]>>7)&1);
  }
};
} // namespace sunrail
