import {readFile} from "node:fs/promises";

const [cataloguePath,...projectIds]=process.argv.slice(2);
if(!cataloguePath) {
  console.error("Uso: node discover-publisher-torrents.mjs catalogo.json [autor/projeto ...]");
  process.exit(2);
}

const catalogue=JSON.parse(await readFile(cataloguePath,"utf8"));
if(catalogue.schema!=="deepstore.catalog.v1" || !Array.isArray(catalogue.entries)) {
  throw new Error("Formato de catálogo inválido.");
}
const selected=projectIds.length ? new Set(projectIds) : new Set(catalogue.entries.map(entry=>entry.id));
const entries=new Map(catalogue.entries.map(project=>[project.id,project]));
const candidates=[];
const failures=[];
let checked=0;

for(const id of selected) {
  const project=entries.get(id);
  if(!project)throw new Error("Projeto fora do catálogo: "+id);
  const source=new URL(project.source);
  if(source.origin!=="https://github.com" || !/^\/[A-Za-z0-9_.-]+\/[A-Za-z0-9_.-]+$/.test(source.pathname)
     || source.search || source.hash || source.username || source.password || source.pathname.slice(1).toLowerCase()!==id) {
    throw new Error("Origem inválida para "+id);
  }
  try {
    const url="https://api.github.com/repos"+source.pathname+"/releases?per_page=5";
    const response=await fetch(url,{headers:{
      Accept:"application/vnd.github+json",
      ...(process.env.DEEPSTORE_GITHUB_TOKEN?{Authorization:"Bearer "+process.env.DEEPSTORE_GITHUB_TOKEN}:{}),
    },redirect:"error",signal:AbortSignal.timeout(10000)});
    if(!response.ok) {
      failures.push({project:id,http:response.status});
      if(response.status===429 || response.headers.get("x-ratelimit-remaining")==="0")break;
      continue;
    }
    const releases=await response.json();
    if(!Array.isArray(releases))throw new Error("Resposta do GitHub inválida");
    for(const release of releases) {
      if(release.draft || !Array.isArray(release.assets) || typeof release.tag_name!=="string")continue;
      for(const asset of release.assets) {
        if(asset.state!=="uploaded" || !/^[A-Za-z0-9_. -]+\.torrent$/i.test(asset.name)
          || !Number.isSafeInteger(asset.size) || asset.size<=0 || asset.size>4_194_304)continue;
        const url=source.origin+source.pathname+"/releases/download/"+encodeURIComponent(release.tag_name)+"/"+encodeURIComponent(asset.name);
        if(asset.browser_download_url!==url)continue;
        candidates.push({project:id,publisher:source.href,version:release.tag_name,metadataFile:asset.name,
          metadataUrl:url,assetSha256:/^sha256:[a-f0-9]{64}$/i.test(asset.digest||"")?asset.digest.slice(7):null});
      }
    }
    checked++;
  } catch(error) {
    failures.push({project:id,error:error.message});
  }
}
console.log(JSON.stringify({requested:selected.size,checked,incomplete:checked!==selected.size,candidates,failures},null,2));
if(checked!==selected.size)process.exitCode=1;
