#include "native-download.h"

#ifdef DEEPSTORE_DIRECT_DOWNLOAD
#include <curl/curl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const char *source, *version, *name, *url;
    Uint64 bytes;
} Asset;
static const Asset assets[]={
    {"github.com/Marice/stk-ps5","00.001.000","PPSA69421.zip","https://github.com/Marice/stk-ps5/releases/download/00.001.000/PPSA69421.zip",746285994},
    {"github.com/darkxex/PS5_Celeste","1.00","PPSA59322.zip","https://github.com/darkxex/PS5_Celeste/releases/download/1.00/PPSA59322.zip",28183235},
    {"github.com/Marice/ScreenTester5","01.000.000","PPSA69420.zip","https://github.com/Marice/ScreenTester5/releases/download/01.000.000/PPSA69420.zip",1235565},
};

enum State { IDLE, ACTIVE, SAVED, EXISTS, FAILED, UNAVAILABLE };
static SDL_Thread *worker;
static const Asset *current_asset;
static char configured_directory[800];
static SDL_atomic_t state, progress, stopping;

typedef struct {
    FILE *file;
    Uint64 received, limit;
} Output;

static size_t write_asset(char *buffer,size_t size,size_t count,void *context)
{
    Output *output=context;
    if(size && count>SIZE_MAX/size)return 0;
    size_t bytes=size*count;
    if(SDL_AtomicGet(&stopping) || bytes>output->limit-output->received)return 0;
    size_t written=fwrite(buffer,1,bytes,output->file);
    output->received+=written;
    SDL_AtomicSet(&progress,(int)(output->received*100/output->limit));
    return written;
}

static int cancelled(void *unused,curl_off_t a,curl_off_t b,curl_off_t c,curl_off_t d)
{
    (void)unused;(void)a;(void)b;(void)c;(void)d;
    return SDL_AtomicGet(&stopping);
}

static int transfer(void *context)
{
    const Asset *asset=context;
    enum State result=FAILED;
    char destination[1024],temporary[1032];
    const char *configured=*configured_directory?configured_directory:NULL;
    char *directory=configured?NULL:SDL_GetPrefPath("DeepStore","Downloads");
    if(!configured && !directory)goto done;
    int n=SDL_snprintf(destination,sizeof(destination),"%s/%s",configured?configured:directory,asset->name);
    SDL_free(directory);
    if(n<0 || n>=(int)sizeof(destination))goto done;
    FILE *existing=fopen(destination,"rb");
    if(existing){fclose(existing);result=EXISTS;goto done;}
    SDL_snprintf(temporary,sizeof(temporary),"%s.part",destination);
    FILE *file=fopen(temporary,"wbx");
    if(!file)goto done;

    Output output={file,0,asset->bytes};
    long http=0;
    CURLcode transferred=CURLE_FAILED_INIT;
    CURL *curl=curl_easy_init();
    if(curl) {
        curl_easy_setopt(curl,CURLOPT_URL,asset->url);
        curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,1L);
        curl_easy_setopt(curl,CURLOPT_MAXREDIRS,4L);
        curl_easy_setopt(curl,CURLOPT_PROTOCOLS_STR,"https");
        curl_easy_setopt(curl,CURLOPT_REDIR_PROTOCOLS_STR,"https");
        curl_easy_setopt(curl,CURLOPT_SSL_VERIFYPEER,1L);
        curl_easy_setopt(curl,CURLOPT_SSL_VERIFYHOST,2L);
        curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
        curl_easy_setopt(curl,CURLOPT_FAILONERROR,1L);
        curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT,10L);
        curl_easy_setopt(curl,CURLOPT_LOW_SPEED_LIMIT,1024L);
        curl_easy_setopt(curl,CURLOPT_LOW_SPEED_TIME,30L);
        curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,write_asset);
        curl_easy_setopt(curl,CURLOPT_WRITEDATA,&output);
        curl_easy_setopt(curl,CURLOPT_NOPROGRESS,0L);
        curl_easy_setopt(curl,CURLOPT_XFERINFOFUNCTION,cancelled);
#ifdef DEEPSTORE_PS5
        curl_easy_setopt(curl,CURLOPT_CAINFO,"/app0/assets/ca-bundle.pem");
#else
        char ca_path[1024];
        char *base=SDL_GetBasePath();
        if(base){
            int length=SDL_snprintf(ca_path,sizeof(ca_path),"%sca-bundle.pem",base);
            SDL_free(base);
            if(length>0 && length<(int)sizeof(ca_path))curl_easy_setopt(curl,CURLOPT_CAINFO,ca_path);
        }
#endif
        transferred=curl_easy_perform(curl);
        curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&http);
        curl_easy_cleanup(curl);
    }
    int close_result=fclose(file);
    if(transferred==CURLE_OK && http==200 && close_result==0 && output.received==asset->bytes
       && !SDL_AtomicGet(&stopping) && rename(temporary,destination)==0)result=SAVED;
    if(result!=SAVED)remove(temporary);
done:
    SDL_AtomicSet(&state,result);
    return 0;
}

const char *download_status(void)
{
    static char message[64];
    switch(SDL_AtomicGet(&state)) {
    case ACTIVE:
        SDL_snprintf(message,sizeof(message),"A descarregar: %d%%",SDL_AtomicGet(&progress));
        return message;
    case SAVED:return "Ficheiro guardado em Downloads.";
    case EXISTS:return "Ja existe um ficheiro com este nome.";
    case FAILED:return "Transferencia falhou. Tenta novamente.";
    case UNAVAILABLE:return "Sem ficheiro direto nesta versao.";
    default:return "Guarda o ficheiro oficial em Downloads.";
    }
}

static const Asset *find_asset(const char *source,const char *version)
{
    for(size_t i=0;i<sizeof(assets)/sizeof(assets[0]);i++) {
        if(!SDL_strcasecmp(source,assets[i].source) && !strcmp(version,assets[i].version))return &assets[i];
    }
    return NULL;
}

int download_available(const char *source,const char *version)
{
    return find_asset(source,version)!=NULL;
}

int download_progress(const char *source,const char *version)
{
    const Asset *asset=find_asset(source,version);
    return asset && asset==current_asset && SDL_AtomicGet(&state)==ACTIVE
        ? SDL_AtomicGet(&progress) : -1;
}

void download_start(const char *source,const char *version)
{
    if(SDL_AtomicGet(&state)==ACTIVE)return;
    if(worker){SDL_WaitThread(worker,NULL);worker=NULL;curl_global_cleanup();}
    const Asset *asset=find_asset(source,version);
    current_asset=asset;
    if(asset) {
        const char *path=SDL_getenv("DEEPSTORE_DOWNLOAD_DIR");
        if(path && SDL_strlcpy(configured_directory,path,sizeof(configured_directory))>=sizeof(configured_directory)){
            SDL_AtomicSet(&state,FAILED);
            return;
        }
        if(!path)configured_directory[0]=0;
        SDL_AtomicSet(&progress,0);
        SDL_AtomicSet(&stopping,0);
        if(curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK) {
            SDL_AtomicSet(&state,ACTIVE);
            worker=SDL_CreateThread(transfer,"DeepStore download",(void *)asset);
            if(worker)return;
            curl_global_cleanup();
        }
        SDL_AtomicSet(&state,FAILED);
        return;
    }
    SDL_AtomicSet(&state,UNAVAILABLE);
}

void download_stop(void)
{
    if(worker){SDL_AtomicSet(&stopping,1);SDL_WaitThread(worker,NULL);worker=NULL;curl_global_cleanup();}
}

#else
const char *download_status(void){return "Abre a versao oficial do autor.";}
int download_progress(const char *source,const char *version){(void)source;(void)version;return -1;}
int download_available(const char *source,const char *version){(void)source;(void)version;return 0;}
void download_start(const char *source,const char *version){(void)source;(void)version;}
void download_stop(void){}
#endif
