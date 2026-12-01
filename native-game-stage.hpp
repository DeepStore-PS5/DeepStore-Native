#pragma once

#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#ifdef DEEPSTORE_RAR
#include <archive.h>
#include <archive_entry.h>
#endif

namespace deepstore {
namespace fs = std::filesystem;
enum class GameStage { ready, unsupported, rar_unavailable, ready_archive_kept };

inline std::string lower_ascii(std::string text)
{
    for(char &c:text)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
    return text;
}

inline bool game_extension(const std::string &extension)
{
    return extension==".ffpkg" || extension==".exfat" ||
           extension==".ffpfs" || extension==".ffpfsc";
}

inline GameStage stage_game(const fs::path &source,const fs::path &games,const std::string &hash,
                            bool (*safe_filename)(const std::string &),bool (*cancelled)(void *),
                            void *context)
{
    const std::string extension=lower_ascii(source.extension().string());
    if(!game_extension(extension) && extension!=".rar")return GameStage::unsupported;
#ifndef DEEPSTORE_RAR
    if(extension==".rar")return GameStage::rar_unavailable;
#endif
    const auto destination=games/hash;
    const auto staging=games/("."+hash+".preparing");
    if(fs::exists(fs::symlink_status(destination)))throw std::runtime_error("Game destination already exists");
    if(!fs::create_directory(staging))throw std::runtime_error("Game staging directory already exists");
    try{
        if(cancelled(context))throw std::runtime_error("Cancelled");
        if(game_extension(extension)){
            if(fs::space(staging).available<fs::file_size(source))
                throw std::runtime_error("Insufficient storage");
            auto filename=source.stem().string()+extension;
            std::ifstream input(source,std::ios::binary);
            std::ofstream output(staging/filename,std::ios::binary);
            if(!input || !output)throw std::runtime_error("Cannot copy game file");
            char buffer[65536];
            while(input){
                if(cancelled(context))throw std::runtime_error("Cancelled");
                input.read(buffer,sizeof(buffer));
                output.write(buffer,input.gcount());
                if(!output)throw std::runtime_error("Cannot write game file");
            }
            output.close();
            if(input.bad() || !input.eof() || !output ||
               fs::file_size(staging/filename)!=fs::file_size(source))
                throw std::runtime_error("Incomplete game file");
        }
#ifdef DEEPSTORE_RAR
        else{
            std::unique_ptr<archive,decltype(&archive_read_free)> reader(archive_read_new(),archive_read_free);
            if(!reader || archive_read_support_format_rar(reader.get())!=ARCHIVE_OK ||
               archive_read_support_format_rar5(reader.get())!=ARCHIVE_OK ||
               archive_read_open_filename(reader.get(),source.string().c_str(),65536)!=ARCHIVE_OK)
                throw std::runtime_error("Cannot open RAR");
            std::set<std::string> names;
            archive_entry *entry=nullptr;
            int result;
            while((result=archive_read_next_header(reader.get(),&entry))==ARCHIVE_OK){
                if(cancelled(context))throw std::runtime_error("Cancelled");
                const char *path=archive_entry_pathname(entry);
                if(!path || archive_entry_filetype(entry)!=AE_IFREG || archive_entry_hardlink(entry)
                   || archive_entry_symlink(entry))continue;
                std::string name=fs::path(path).filename().string();
                const auto nested_extension=lower_ascii(fs::path(name).extension().string());
                if(!game_extension(nested_extension))continue;
                if(!safe_filename(name) || !names.insert(lower_ascii(name)).second)
                    throw std::runtime_error("Invalid or duplicate filename");
                const auto expected=archive_entry_size(entry);
                if(expected<=0 || static_cast<std::uintmax_t>(expected)>fs::space(staging).available)
                    throw std::runtime_error("Invalid size or insufficient storage");
                name=fs::path(name).stem().string()+nested_extension;
                std::ofstream output(staging/name,std::ios::binary);
                if(!output)throw std::runtime_error("Cannot create extracted file");
                char buffer[65536];
                la_int64_t written=0;
                for(;;){
                    if(cancelled(context))throw std::runtime_error("Cancelled");
                    const auto size=archive_read_data(reader.get(),buffer,sizeof(buffer));
                    if(size<0 || size>expected-written)throw std::runtime_error("Invalid RAR entry");
                    if(!size)break;
                    output.write(buffer,size);
                    if(!output)throw std::runtime_error("Cannot write extracted file");
                    written+=size;
                }
                output.close();
                if(!output || written!=expected)throw std::runtime_error("Incomplete extracted file");
            }
            if(result!=ARCHIVE_EOF)throw std::runtime_error("Incomplete RAR");
            if(names.empty()){
                fs::remove(staging);
                return GameStage::unsupported;
            }
        }
#endif
        if(cancelled(context))throw std::runtime_error("Cancelled");
        fs::rename(staging,destination);
        if(extension==".rar"){
            std::error_code error;
            fs::remove(source,error);
            if(error)return GameStage::ready_archive_kept;
        }
        return GameStage::ready;
    }catch(...){
        std::error_code ignored;
        fs::remove_all(staging,ignored);
        throw;
    }
}
}
