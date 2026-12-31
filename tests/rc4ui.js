const fs=require("fs"), assert=require("assert").strict;
const html=fs.readFileSync('web/index.html','utf8'),s=html.match(/<script[^>]*>([\s\S]*?)<\/script>/)[1];
new Function(s);
const checkIp=new Function('demo',s.slice(s.indexOf('function checkIp(a)'),s.indexOf('function heltecSettings'))+';return checkIp')(false);
const setup=s.slice(s.indexOf("if(f.elements.veDuplex)"),s.indexOf("bindTools();",s.indexOf("if(f.elements.veDuplex)")));
const form=s.slice(s.indexOf('if(C.profile)a.profile=C.profile;',s.indexOf('function settings()')),s.indexOf('if(C.wired)a.relayLow=true;',s.indexOf('function settings()')));
const submit=new Function('f','C','a','demo','checkIp','toast',form+';return a;');
const net={ssid:"bench",ipMode:"static",lanIp:"10.20.7.42",lanMask:"255.255.254.0",lanGateway:"10.20.6.1",lanDns:"10.20.6.16",lanDns2:"10.20.6.17"};
const C={profile:'esp32-c6-victron'},label={},f={elements:{veDuplex:{value:'rx'},vtx:{closest:()=>label},veWrite:{checked:true}}};
new Function('f',setup)(f);
for(const mode of ["rx","both","rx"]){
 f.elements.veDuplex.value=mode;f.elements.veDuplex.onchange();
 const a=submit(f,C,{...net,vrx:'18',vtx:'19',veDuplex:mode},false,checkIp,assert.fail);
 assert.equal(a.veDuplex,mode==='both');assert.equal(a.vrx,18);assert.equal(a.vtx,19);
 assert.equal(label.hidden,!a.veDuplex);assert.equal(f.elements.veWrite.disabled,!a.veDuplex);
 assert.equal(a.veWrite,false);for(let k of Object.keys(net))assert.equal(a[k],net[k]);
 console.log("Pass",mode,a.vrx,a.vtx,a.ipMode);
}
