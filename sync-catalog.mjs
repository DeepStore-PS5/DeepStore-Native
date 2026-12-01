import {writeFile} from "node:fs/promises";
const r=await fetch("https://deepstore-ps5.pages.dev/catalogo.json",{signal:AbortSignal.timeout(10000)});
if(!r.ok)throw Error("Catalogue: "+r.status);
const feed=await r.json();
if(feed.schema!=="deepstore.catalog.v1"||!Array.isArray(feed.entries)||!feed.entries.length||feed.entries.length>1000)throw Error("Invalid catalogue");
const list=feed.entries.map(entry=>{
 const url=new URL(entry.source);
 if(url.origin!=="https://github.com"||!/^\/[A-Za-z0-9_.-]+\/[A-Za-z0-9_.-]+$/.test(url.pathname))throw Error("Invalid project source");
 const primary=entry.files[0];
 const fileSize=primary.sizeBytes? (primary.sizeBytes/1000000).toFixed(1)+" MB":primary.sizeLabel||"";
 const release=url.origin+url.pathname+"/releases/tag/"+encodeURIComponent(entry.version);
 return [entry.name,entry.type,entry.description,url.hostname+url.pathname,entry.version,primary.format.toUpperCase()+" "+fileSize,entry.requirements.tested||"",release];
});
function cLiteral(input){
 const ascii=String(input??"").normalize("NFD").replace(/[\u0300-\u036f]/g,"").replace(/[^ -~]/g," ").replace(/\s+/g," ").trim();
 return JSON.stringify(ascii);
}
await writeFile(new URL("./catalog.inc",import.meta.url),list.map(values=>"    {"+values.map(cLiteral).join(", ")+"},").join("\n")+"\n");
console.log(list.length+" projects embedded");
