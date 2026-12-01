#include "native-torrent.h"
#include "native-game-stage.hpp"

#include <SDL.h>
#include <libtorrent/session.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/torrent_status.hpp>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <libtorrent/load_torrent.hpp>
#ifdef DEEPSTORE_DIRECT_DOWNLOAD
#include <curl/curl.h>
#endif

namespace {
enum State { idle, downloading, saved, failed, preparing, ready, unsupported, rar_unavailable, preparation_failed, ready_archive_kept };
struct Job {
    std::string metadata, hash, url, directory, games_directory;
    SDL_atomic_t state{}, progress{}, seeds{}, stopping{};
    SDL_Thread *thread=nullptr;
    int entry=-1;
};
Job jobs[DEEPSTORE_TORRENT_LIMIT];
std::mutex transfer_mutex;
std::set<std::string> active_hashes;

struct ActiveTransfer {
    const std::string &hash;
    explicit ActiveTransfer(const std::string &value):hash(value)
    {
        const std::lock_guard<std::mutex> lock(transfer_mutex);
        if(!active_hashes.insert(hash).second)throw std::runtime_error("Torrent already active");
    }
    ~ActiveTransfer()
    {
        const std::lock_guard<std::mutex> lock(transfer_mutex);
        active_hashes.erase(hash);
    }
};

#ifdef DEEPSTORE_DIRECT_DOWNLOAD
bool curl_ready=false;

size_t receive_metadata(char *data,size_t size,size_t count,void *opaque)
{
    auto &bytes=*static_cast<std::vector<char> *>(opaque);
    constexpr size_t limit=4*1024*1024;
    if(size && count>(limit-bytes.size())/size)return 0;
    try{bytes.insert(bytes.end(),data,data+size*count);}
    catch(...){return 0;}
    return size*count;
}

int cancel_metadata(void *opaque,curl_off_t,curl_off_t,curl_off_t,curl_off_t)
{
    return SDL_AtomicGet(&static_cast<Job *>(opaque)->stopping);
}

libtorrent::add_torrent_params fetch_metadata(Job &job)
{
    std::vector<char> bytes;
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> curl(curl_easy_init(),curl_easy_cleanup);
    if(!curl)throw std::runtime_error("HTTPS unavailable");
    curl_easy_setopt(curl.get(),CURLOPT_URL,job.url.c_str());
    curl_easy_setopt(curl.get(),CURLOPT_PROTOCOLS_STR,"https");
    curl_easy_setopt(curl.get(),CURLOPT_REDIR_PROTOCOLS_STR,"https");
    curl_easy_setopt(curl.get(),CURLOPT_FOLLOWLOCATION,1L);
    curl_easy_setopt(curl.get(),CURLOPT_MAXREDIRS,3L);
    curl_easy_setopt(curl.get(),CURLOPT_CONNECTTIMEOUT,8L);
    curl_easy_setopt(curl.get(),CURLOPT_FAILONERROR,1L);
    curl_easy_setopt(curl.get(),CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl.get(),CURLOPT_TIMEOUT,20L);
    curl_easy_setopt(curl.get(),CURLOPT_WRITEFUNCTION,receive_metadata);
    curl_easy_setopt(curl.get(),CURLOPT_WRITEDATA,&bytes);
    curl_easy_setopt(curl.get(),CURLOPT_NOPROGRESS,0L);
    curl_easy_setopt(curl.get(),CURLOPT_XFERINFOFUNCTION,cancel_metadata);
    curl_easy_setopt(curl.get(),CURLOPT_XFERINFODATA,&job);
#ifdef DEEPSTORE_PS5
    curl_easy_setopt(curl.get(),CURLOPT_CAINFO,"/app0/assets/ca-bundle.pem");
#else
    std::unique_ptr<char,decltype(&SDL_free)> base(SDL_GetBasePath(),SDL_free);
    std::string ca=base?std::string(base.get())+"ca-bundle.pem":"";
    if(!ca.empty())curl_easy_setopt(curl.get(),CURLOPT_CAINFO,ca.c_str());
#endif
    if(curl_easy_perform(curl.get())!=CURLE_OK || bytes.empty())
        throw std::runtime_error("Torrent metadata unavailable");
    return libtorrent::load_torrent_buffer({bytes.data(),static_cast<std::ptrdiff_t>(bytes.size())});
}
#endif

bool safe_filename(const std::string &name)
{
    if(name.empty() || name.size()>160 || name.back()=='.' || name.back()==' ')return false;
    if(name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._ -")!=std::string::npos)return false;
    if(name.find_first_not_of(". ")!=0)return false;
    std::string stem=name.substr(0,name.find('.'));
    for(char &letter:stem)if(letter>='a'&&letter<='z')letter-=32;
    return stem!="CON"&&stem!="PRN"&&stem!="AUX"&&stem!="NUL"
        && !(stem.size()==4 && (stem.compare(0,3,"COM")==0||stem.compare(0,3,"LPT")==0)
             && stem[3]>='0'&&stem[3]<='9');
}

bool cancelled(void *opaque)
{
    return SDL_AtomicGet(&static_cast<Job *>(opaque)->stopping)!=0;
}

void prepare_game(Job &job,const std::filesystem::path &source,
                  const std::filesystem::path &root,const std::string &hash)
{
    namespace fs=std::filesystem;
    SDL_AtomicSet(&job.state,preparing);
    try{
        const fs::path games=job.games_directory.empty()?root/"Jogos":fs::path(job.games_directory);
        if(!games.is_absolute())throw std::runtime_error("Games path must be absolute");
        if(job.games_directory.empty())fs::create_directory(games);
        if(!fs::is_directory(fs::symlink_status(games)))throw std::runtime_error("Games folder unavailable");
        if(fs::is_directory(fs::symlink_status(games/hash))){
            SDL_AtomicSet(&job.state,ready);
            return;
        }
        auto result=deepstore::stage_game(source,games,hash,safe_filename,cancelled,&job);
        SDL_AtomicSet(&job.state,result==deepstore::GameStage::ready?ready:
            result==deepstore::GameStage::unsupported?unsupported:
            result==deepstore::GameStage::ready_archive_kept?ready_archive_kept:rar_unavailable);
    }catch(...){
        SDL_AtomicSet(&job.state,preparation_failed);
    }
}

int run(void *opaque)
{
    auto *job=static_cast<Job *>(opaque);
    try {
        std::string asset;
#ifdef DEEPSTORE_PS5
        asset="/app0/assets/torrents/";
#else
        char *base=SDL_GetBasePath();
        if(!base)throw std::runtime_error("Missing application path");
        asset=base;
        SDL_free(base);
        asset+="torrents/";
#endif
        libtorrent::add_torrent_params params;
#ifdef DEEPSTORE_DIRECT_DOWNLOAD
        if(!job->url.empty())params=fetch_metadata(*job);
        else
#endif
            params=libtorrent::load_torrent_file(asset+job->metadata);
        const auto info=params.ti;
        if(!info)throw std::runtime_error("Missing torrent metadata");
        const auto hashes=info->info_hashes();
        if(!hashes.has_v1())throw std::runtime_error("Missing v1 hash");
        static constexpr char hex[]="0123456789abcdef";
        std::string actual;
        for(int i=0;i<20;i++){
            unsigned char byte=static_cast<unsigned char>(hashes.v1[i]);
            actual+=hex[byte>>4];
            actual+=hex[byte&15];
        }
        if(!job->hash.empty() && actual!=job->hash)throw std::runtime_error("Metadata hash mismatch");
        const ActiveTransfer transfer(actual);
        const auto &files=info->files();
        const libtorrent::file_index_t first{0};
        if(files.num_files()!=1 || !safe_filename(files.file_path(first))
           || files.file_size(first)<=0 || (files.file_flags(first)&libtorrent::file_storage::flag_symlink))
            throw std::runtime_error("Unsupported torrent payload");
        const char *configured=job->directory.empty()?nullptr:job->directory.c_str();
        std::unique_ptr<char, decltype(&SDL_free)> preference(
            configured&&*configured?nullptr:SDL_GetPrefPath("DeepStore","Torrents"),SDL_free);
        const char *directory=preference?preference.get():configured;
        if(!directory||!*directory)throw std::runtime_error("Missing download path");
        const std::filesystem::path root(directory);
        if(!root.is_absolute())throw std::runtime_error("Download path must be absolute");
        if(!std::filesystem::is_directory(root))throw std::runtime_error("Download directory unavailable");
        const auto games=job->games_directory.empty()?root/"Jogos":std::filesystem::path(job->games_directory);
        if(games.is_absolute() && std::filesystem::is_directory(std::filesystem::symlink_status(games))
           && std::filesystem::is_directory(std::filesystem::symlink_status(games/actual))){
            SDL_AtomicSet(&job->state,ready);
            return 0;
        }
        const auto destination=root/actual;
        const auto partial=root/(actual+".partial");
        if(std::filesystem::exists(std::filesystem::symlink_status(destination))){
            const auto payload=destination/files.file_path(first);
            if(!std::filesystem::is_directory(std::filesystem::symlink_status(destination))
               || !std::filesystem::is_regular_file(std::filesystem::symlink_status(payload))
               || std::filesystem::file_size(payload)!=static_cast<std::uintmax_t>(files.file_size(first)))
                throw std::runtime_error("Download destination already occupied");
            prepare_game(*job,payload,root,actual);
            return 0;
        }
        if(!std::filesystem::create_directory(partial)){
            const auto payload=partial/files.file_path(first);
            const auto payload_status=std::filesystem::symlink_status(payload);
            if(!std::filesystem::is_directory(std::filesystem::symlink_status(partial))
               || (std::filesystem::exists(payload_status)&&!std::filesystem::is_regular_file(payload_status)))
                throw std::runtime_error("Unsafe partial download");
        }

        libtorrent::settings_pack settings;
        settings.set_str(libtorrent::settings_pack::listen_interfaces,"0.0.0.0:0");
        settings.set_bool(libtorrent::settings_pack::enable_lsd,false);
        settings.set_bool(libtorrent::settings_pack::enable_upnp,false);
        settings.set_bool(libtorrent::settings_pack::enable_natpmp,false);
        State result=failed;
        {
            libtorrent::session session{std::move(settings)};
            params.save_path=partial.string();
            auto handle=session.add_torrent(std::move(params));
            while(!SDL_AtomicGet(&job->stopping)){
                auto status=handle.status();
                if(status.errc)break;
                SDL_AtomicSet(&job->progress,status.progress_ppm/10000);
                SDL_AtomicSet(&job->seeds,status.num_seeds);
                if(status.is_seeding){result=saved;break;}
                SDL_Delay(200);
            }
        }
        if(result==saved){
            std::filesystem::rename(partial,destination);
            prepare_game(*job,destination/files.file_path(first),root,actual);
        }else SDL_AtomicSet(&job->state,result);
    }catch(...){
        SDL_AtomicSet(&job->state,failed);
    }
    return 0;
}
}

const char *torrent_start(int entry,const char *metadata,const char *hash,const char *url,int *started)
{
    *started=0;
    Job *available=nullptr;
    for(auto &job:jobs){
        int current=SDL_AtomicGet(&job.state);
        bool busy=current==downloading||current==preparing;
        if(job.entry==entry && busy)return "Este jogo ja esta em transferencia.";
        if(job.entry==entry || (!available && !busy))available=&job;
    }
    if(!available)return "Limite de 5 transferencias atingido.";
    if(!url && (!metadata||!hash||!safe_filename(metadata)||std::string(hash).size()!=40))
        return "Metadados BitTorrent invalidos.";
    if(url && std::string(url).compare(0,8,"https://"))return "Origem BitTorrent invalida.";
#ifdef DEEPSTORE_DIRECT_DOWNLOAD
    if(url && !curl_ready){
        curl_ready=curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK;
        if(!curl_ready)return "Nao foi possivel iniciar HTTPS.";
    }
#else
    if(url)return "Este build precisa de suporte HTTPS.";
#endif
    auto &job=*available;
    if(job.thread){SDL_WaitThread(job.thread,nullptr);job.thread=nullptr;}
    try{
        job.metadata=metadata?metadata:"";
        job.hash=hash?hash:"";
        job.url=url?url:"";
        const char *directory=SDL_getenv("DEEPSTORE_TORRENT_DIR");
        job.directory=directory?directory:"";
        const char *games=SDL_getenv("DEEPSTORE_GAMES_DIR");
        job.games_directory=games?games:"";
        job.entry=entry;
        SDL_AtomicSet(&job.stopping,0);
        SDL_AtomicSet(&job.progress,0);
        SDL_AtomicSet(&job.seeds,0);
        SDL_AtomicSet(&job.state,downloading);
        job.thread=SDL_CreateThread(run,"DeepStore BitTorrent",&job);
        if(job.thread){
            *started=1;
            return "Transferencia iniciada.";
        }
    }catch(...){}
    SDL_AtomicSet(&job.state,failed);
    return "Nao foi possivel iniciar a transferencia.";
}

int torrent_snapshot(int slot,int *entry,int *percent,int *seeds,const char **status)
{
    if(slot<0||slot>=DEEPSTORE_TORRENT_LIMIT)return 0;
    auto &job=jobs[slot];
    const int state=SDL_AtomicGet(&job.state);
    if(state==idle)return 0;
    *entry=job.entry;
    *percent=state==downloading||state==failed?SDL_AtomicGet(&job.progress):100;
    *seeds=SDL_AtomicGet(&job.seeds);
    switch(state){
    case downloading: *status="A transferir"; break;
    case preparing: *status="A preparar ficheiros"; break;
    case ready: *status="Pronto na pasta Jogos"; break;
    case ready_archive_kept: *status="Pronto | RAR mantido"; break;
    case unsupported: *status="Formato nao suportado"; break;
    case rar_unavailable: *status="RAR sem extrator"; break;
    case preparation_failed: *status="Falha ao preparar"; break;
    default: *status="Falhou"; break;
    }
    return 1;
}

void torrent_stop(void)
{
    for(auto &job:jobs)SDL_AtomicSet(&job.stopping,1);
    for(auto &job:jobs)if(job.thread){SDL_WaitThread(job.thread,nullptr);job.thread=nullptr;}
#ifdef DEEPSTORE_DIRECT_DOWNLOAD
    if(curl_ready){curl_global_cleanup();curl_ready=false;}
#endif
}
