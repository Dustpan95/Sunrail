const fs=require('fs'),assert=require('assert/strict'),vm=require('vm');
const html=fs.readFileSync('web/index.html','utf8');
const fn=html.slice(html.indexOf('function firmwareUI()'),html.indexOf('async function networks()'));
const bytes=fs.readFileSync(process.argv[2]);
const profile=process.argv[3]||"esp32-c6-victron";
const tags={"esp32-c6-victron":"SR-C6VE-001!","esp32-wroom-victron":"SR-VEONLY-1!","esp32-wroom-full":"SR-WRFULL-1!","heltec-v3":"SR-HTV3RW-1!"};
assert.equal(bytes.subarray(0,12).toString(),tags[profile]);
const digest=bytes.subarray(16,48).toString('hex');
async function run(lan,fail){
 const d={slot:'ota_0',ota_lan:lan,ota_open:fail!=='pending',pending:fail==='pending',
    ota_target:tags[profile],profile,slot_bytes:profile.includes('wroom')?0x140000:0x330000};
 const b=Buffer.from(bytes);if(fail==='wrong')b[0]^=1;
 const file=new Blob([b]);file.name="Sunrail.sru";
 let dom={fw:{},image:{files:[file]},progress:{},updateMsg:{},install:{},restart:{}};
 let headers={},sent=0,preps=0,notice='',timer,reloaded=false;
 class XHR {
  upload={};
  open(method,url){assert.equal(url,"/api/ota");assert.equal(method,"POST");}
  setRequestHeader(k,v){headers[k]=v;}
  send(item){assert.equal(item,file);sent++;this.status=200;this.onloadend()}
 }
 const context={data:{d}, document:{querySelectorAll:()=>[]},$:(s)=>s==='#install'&&!d.ota_open?null:dom[s.slice(1)],tag:v=>v,line:()=>'',fmt:()=>'',esc:x=>x,
    flashing:false,saving:false,offline:false,demo:false,TextDecoder,XMLHttpRequest:XHR,confirm:()=>fail!=='cancel',
    toast:s=>notice=s,location:{reload:()=>reloaded=true},setTimeout:fn=>timer=fn,api:async(p,a)=>{
    if(p==='live')return {d:{slot:'ota_1',pending:false}};
    preps++;assert.equal(p,'ota/prepare');assert.equal(a.bytes,b.length);assert.equal(a.digest,digest);
    if(fail==='reject')throw Error('rejected');
    return 'ab'.repeat(16)}};
 vm.runInNewContext(fn+'\nfirmwareUI()',context);
 if(fail==='pending'){assert(!dom.fw.innerHTML.includes('id="install"'));return}
 await dom.install.onclick();
 assert.equal(preps,lan&&(!fail||fail==='reject')?1:0);
 assert.equal(sent,fail?0:1);
 if(!fail){
 assert.equal(headers['X-Sunrail'],'1');assert.equal(headers['Content-Type'],'application/octet-stream');
 assert.equal(headers['X-Sunrail-OTA'],lan?'ab'.repeat(16):undefined);
 if(lan){await timer();assert(reloaded)}}
 if(fail==='reject')assert.equal(dom.updateMsg.textContent,'rejected');
 if(fail==='wrong')assert.match(notice,/Wrong OTA profile/);
}
(async()=>{for(let mode of [true,false])for(let why of ['','wrong','pending','cancel',...(mode?['reject']:[])])await run(mode,why);
 console.log(profile,'Passed 9 UI scenarios: LAN token and digest, AP, reload, reject, cancel, pending boot and wrong profile.')})().catch(e=>{console.error(e);process.exitCode=1});
