// Run against a release ZIP plus a directory of independently unpacked images.
const fs=require("node:fs"),vm=require("node:vm"),assert=require("node:assert/strict");
const html=fs.readFileSync("web/index.html","utf8");
const fn=html.slice(html.indexOf("async function bundleImage("),html.indexOf("async function networks()"));
const context={Blob,TextDecoder,DecompressionStream,DataView,Uint8Array,Uint32Array};
vm.runInNewContext(fn,context);
const names={"heltec-v3":"SR-HTV3RW-1!","esp32-c6-victron":"SR-C6VE-001!","esp32-wroom-full":"SR-WRFULL-1!","esp32-wroom-victron":"SR-VEONLY-1!"};
async function main(){
 const file=new Blob([fs.readFileSync(process.argv[2])]);
 const source=process.argv[3];
 for(const [profile,target] of Object.entries(names)){
   const modes=profile.includes("wroom")?["standard"]:profile==="heltec-v3"?["standard","matter"]:["standard","matter","zigbee"];
   for(const mode of modes){
     const name=mode==="standard"?profile+"/Sunrail-"+profile+".sru":"radio/Sunrail-"+profile+"-"+mode+".sru";
     if(!fs.existsSync(source+"/"+name)&&process.argv[4]==="primary")continue;
     const data=fs.readFileSync(source+"/"+name);
     const image=await context.bundleImage(file,profile,mode,profile.includes("wroom")?0x140000:0x330000,target);
     assert.equal(image.name,name.split("/")[1]);
     assert.ok(data.equals(Buffer.from(await image.arrayBuffer())));
     console.log("Local ZIP selection matched",name);
   }
   await assert.rejects(context.bundleImage(file,profile,"standard",1024,target));
   await assert.rejects(context.bundleImage(file,profile,"standard",0x330000,"invalid"));
   await assert.rejects(context.bundleImage(file,profile,"unknown",0x330000,target));
 }
 await assert.rejects(context.bundleImage(file.slice(0,-2),"heltec-v3","standard",0x330000,names["heltec-v3"]));
}
main().catch(e=>{console.error(e);process.exitCode=1});
