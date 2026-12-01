import {readFile} from "node:fs/promises";
import {createReadStream} from "node:fs";
import {createHash} from "node:crypto";
import {resolve, basename} from "node:path";

const cataloguePath=process.argv[2];
const ids=new Set(process.argv.slice(3));
if(!cataloguePath || !ids.size) {
  console.error("Uso: node verify-download-sources.mjs <catalogo.json> <autor/projeto> […]");
  process.exit(2);
}

const catalogue=JSON.parse(await readFile(cataloguePath,"utf8"));
if(catalogue.schema!=="deepstore.catalog.v1" || !Array.isArray(catalogue.entries)) {
  throw new Error("Formato de catálogo inválido.");
}
const request=(url,options)=>fetch(url,{signal:AbortSignal.timeout(15000),...options});
const allowedRedirect=host=>host==="github.com" || host==="release-assets.githubusercontent.com" || host==="objects.githubusercontent.com";
const reports=[];
for(const id of ids) {
  const project=catalogue.entries.find(entry=>entry.id===id);
  if(!project) throw new Error("Projeto ausente do catálogo: "+id);
  const source=new URL(project.source);
  if(source.origin!=="https://github.com" || !/^\/[\w.-]+\/[\w.-]+$/.test(source.pathname)) {
    throw new Error("Repositório inválido: "+id);
  }
  const prefix=source.origin+source.pathname+"/releases/download/"+encodeURIComponent(project.version)+"/";
  const releaseResponse=await request("https://api.github.com/repos"+source.pathname+"/releases/tags/"+encodeURIComponent(project.version));
  if(!releaseResponse.ok)throw new Error("Não foi possível verificar a publicação: "+id+" · HTTP "+releaseResponse.status);
  const release=await releaseResponse.json();
  for(const file of project.files) {
    if(file.url!==prefix+encodeURIComponent(file.name)) throw new Error("Origem inesperada: "+id);
    if(basename(file.name)!==file.name)throw new Error("Nome de ficheiro inválido: "+id);
    const expected=Number.isSafeInteger(file.sizeBytes) && file.sizeBytes>0 ? file.sizeBytes : null;
    const options={method:"HEAD",redirect:"manual"};
    let address=new URL(file.url);
    let response=await request(address,options);
    for(let hop=0;hop<4 && [301,302,303,307,308].includes(response.status);hop++) {
      const location=response.headers.get("location");
      if(!location) break;
      address=new URL(location,address);
      if(address.protocol!=="https:" || address.port || address.username || address.password || !allowedRedirect(address.hostname)) {
        throw new Error("Redirecionamento inesperado: "+id);
      }
      response=await request(address,options);
    }
    const length=Number(response.headers.get("content-length"))||null;
    const asset=release.assets.find(item=>item.name===file.name && item.browser_download_url===file.url);
    const publishedHash=/^sha256:[0-9a-f]{64}$/i.test(asset?.digest||"")?asset.digest.slice(7).toLowerCase():null;
    let localHash=null;
    if(process.env.DEEPSTORE_VERIFY_DIR) {
      const digest=createHash("sha256");
      for await(const chunk of createReadStream(resolve(process.env.DEEPSTORE_VERIFY_DIR,file.name)))digest.update(chunk);
      localHash=digest.digest("hex");
    }
    reports.push({project:id, file:file.name, url:file.url, http:response.status,
      expectedBytes:expected, reportedBytes:length,
      publishedSha256:publishedHash, localSha256:localHash,
      verified:response.ok && expected!==null && length===expected && asset?.size===expected &&
        (!localHash || localHash===publishedHash)});
  }
}
console.log(JSON.stringify(reports,null,2));
if(reports.some(file=>!file.verified)) process.exitCode=1;
