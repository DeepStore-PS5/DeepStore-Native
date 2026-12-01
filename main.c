#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif
#include "native-auth.h"
#ifdef DEEPSTORE_BITTORRENT
#include "native-torrent.h"
#endif
#include "native-download.h"

typedef struct {
    const char *title, *type, *note, *source, *version, *package, *tested, *release;
} Entry;

static const Entry catalog[] = {
#include "catalog.inc"
#include "catalog-extra.inc"
#include "catalog-ps5.inc"
};
static const int ps5_game_art[]={
#include "catalog-ps5-art.inc"
};
static const int cover_sizes[][2] = {
#include "cover-layout.inc"
};

enum {
    WIDTH = 1152, HEIGHT = 648, GLYPH_W = 10, GLYPH_H = 17,
    RENDER_W = 3840, RENDER_H = 2160, FONT_SCALE = 4, TILE_W = 392, TILE_H = 216, PAGE_SIZE = 7
};
enum Action { NONE, UP, DOWN, LEFT, RIGHT, PREVIOUS_PAGE, NEXT_PAGE, FILTER, SELECT, BACK };
static const SDL_Rect install_button={176,511,190,36};
static const char *install_status=NULL;
static SDL_Texture *ui_frame;
static const int count = (int)(sizeof(catalog) / sizeof(catalog[0]));

static const char *language_codes[]={"pt","en","es","fr","de","it","nl","pl"};
static const char *language_names[]={"Português","English","Español","Français","Deutsch","Italiano","Nederlands","Polski"};
static int language, language_open;

static const char *tr(const char *text)
{
    static const struct { const char *key,*values[7]; } dictionary[]={
#include "native-locales.inc"
    };
    if(language){
        for(size_t i=0;i<SDL_arraysize(dictionary);i++)
            if(!strcmp(dictionary[i].key,text))return dictionary[i].values[language-1];
    }
    return text;
}

static int glyph_index(unsigned code)
{
    static const Uint16 extra[]={
#include "font-extra.inc"
    };
    if(code>=32 && code<=126)return (int)code-32;
    for(size_t i=0;i<SDL_arraysize(extra);i++)if(extra[i]==code)return (int)i+95;
    return '?' - 32;
}

static const Uint8 font_widths[]={
#include "font-widths.inc"
};

static int next_glyph(const unsigned char **cursor)
{
    const unsigned char *p=*cursor;
    unsigned code=*p++;
    if((code&0xe0)==0xc0 && (*p&0xc0)==0x80)
        code=((code&0x1f)<<6)|(*p++&0x3f);
    else if((code&0xf0)==0xe0 && (p[0]&0xc0)==0x80 && (p[1]&0xc0)==0x80){
        code=((code&0xf)<<12)|((p[0]&0x3f)<<6)|(p[1]&0x3f);
        p+=2;
    }
    *cursor=p;
    return glyph_index(code);
}

static int text_width(const char *text,int scale)
{
    int width=0;
    for(const unsigned char *p=(const unsigned char *)text;*p;)
        width+=(font_widths[next_glyph(&p)]*scale+3)/4;
    return width;
}

static void label(SDL_Renderer *renderer,SDL_Texture *font,int x,int y,const char *text,int scale)
{
    for(const unsigned char *p=(const unsigned char *)text;*p;){
        int index=next_glyph(&p);
        int advance=(font_widths[index]*scale+3)/4;
        SDL_Rect src={index%16*40,index/16*68,40,68};
        SDL_Rect dst={x+(advance-10*scale)/2,y,10*scale,17*scale};
        SDL_RenderCopy(renderer,font,&src,&dst);
        x+=advance;
    }
}

static void fill(SDL_Renderer *renderer,int x,int y,int w,int h,Uint8 r,Uint8 g,Uint8 b)
{
    SDL_Rect rect={x,y,w,h};
    SDL_SetRenderDrawColor(renderer,r,g,b,255);
    SDL_RenderFillRect(renderer,&rect);
}

static void overlay_surface(SDL_Renderer *renderer,SDL_Rect rect)
{
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer,10,12,19,159);
    SDL_RenderFillRect(renderer,&(SDL_Rect){0,59,WIDTH,HEIGHT-59});
    SDL_SetRenderDrawColor(renderer,24,24,38,235);
    SDL_RenderFillRect(renderer,&rect);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
}

static void frame(SDL_Renderer *renderer,SDL_Rect rect,Uint8 r,Uint8 g,Uint8 b)
{
    SDL_SetRenderDrawColor(renderer,r,g,b,255);
    SDL_RenderDrawRect(renderer,&rect);
}

static void progress_bar(SDL_Renderer *renderer,SDL_Rect track,int percent,Uint32 elapsed,int animate)
{
    if(percent<0)return;
    if(percent>100)percent=100;
    fill(renderer,track.x,track.y,track.w,track.h,43,33,61);
    int width=track.w*percent/100;
    fill(renderer,track.x,track.y,width,track.h,158,103,238);
    if(animate && width>0){
        int sweep=(int)(elapsed%1400)*width/1400;
        int beam=width-sweep<20?width-sweep:20;
        fill(renderer,track.x+sweep,track.y,beam,track.h,222,195,255);
    }
}

static void text(SDL_Renderer *renderer,SDL_Texture *font,int x,int y,const char *value,int scale,
                 Uint8 r,Uint8 g,Uint8 b)
{
    SDL_SetTextureColorMod(font,r,g,b);
    label(renderer,font,x,y,tr(value),scale);
}

static SDL_Texture *load_art(SDL_Renderer *renderer,const char *name);
enum { PS5_COVER_W=234, PS5_COVER_H=312, PS5_COVER_STRIP_H=34, PS5_PAGE_SIZE=64 };
static SDL_Texture *ps5_strip;
static struct { int page; SDL_Texture *texture; } cover_cache[3];
static unsigned next_cover_cache;

static SDL_Texture *ps5_cover_page(SDL_Renderer *renderer,int page)
{
    for(unsigned i=0;i<SDL_arraysize(cover_cache);i++)
        if(cover_cache[i].texture && cover_cache[i].page==page)return cover_cache[i].texture;
    char filename[32];
    SDL_snprintf(filename,sizeof(filename),"ps5-cover-%d.bmp",page);
    SDL_Texture *texture=load_art(renderer,filename);
    if(!texture)return NULL;
    unsigned slot=next_cover_cache++%SDL_arraysize(cover_cache);
    if(cover_cache[slot].texture)SDL_DestroyTexture(cover_cache[slot].texture);
    cover_cache[slot].page=page;
    cover_cache[slot].texture=texture;
    return texture;
}

static void cover_art(SDL_Renderer *renderer,SDL_Texture *texture,SDL_Rect source,SDL_Rect target)
{
    enum { CORNER_STEPS=8, POINTS=4*(CORNER_STEPS+1) };
    SDL_Vertex vertices[POINTS+1];
    int indices[POINTS*3],width,height;
    if(SDL_QueryTexture(texture,NULL,NULL,&width,&height)!=0 || target.w<2 || target.h<2)return;
    const float radius=SDL_min(11.0f,SDL_min(target.w,target.h)/4.0f);
    const SDL_Color white={255,255,255,255};
    vertices[0]=(SDL_Vertex){{target.x+target.w/2.0f,target.y+target.h/2.0f},white,
                             {(source.x+source.w/2.0f)/width,(source.y+source.h/2.0f)/height}};
    for(int i=0;i<POINTS;i++){
        int corner=i/(CORNER_STEPS+1),step=i%(CORNER_STEPS+1);
        float angle=(corner+step/(float)CORNER_STEPS)*1.57079632679f;
        float x=(corner<1||corner>2?target.w-radius:radius)+radius*SDL_cosf(angle);
        float y=(corner<2?target.h-radius:radius)+radius*SDL_sinf(angle);
        vertices[i+1]=(SDL_Vertex){{target.x+x,target.y+y},white,
            {(source.x+x*source.w/target.w)/width,(source.y+y*source.h/target.h)/height}};
        indices[i*3]=0; indices[i*3+1]=i+1; indices[i*3+2]=(i+1)%POINTS+1;
    }
    SDL_RenderGeometry(renderer,texture,vertices,SDL_arraysize(vertices),indices,SDL_arraysize(indices));
}

enum { SCENE_W=960, SCENE_H=336, SCENE_COLS=2, SCENE_PAGE=12 };
static const int banner_slots[]={
#include "catalog-ps5-banners.inc"
};
static SDL_Texture *scene_for(SDL_Renderer *renderer,int index,SDL_Rect *source)
{
    static int loaded_page=-1;
    static SDL_Texture *scenes;
    const int first_ps5=count-(int)SDL_arraysize(ps5_game_art);
    if(index<first_ps5 || index>=count)return NULL;
    const int slot=banner_slots[index-first_ps5];
    if(slot<0)return NULL;
    const int page=slot/SCENE_PAGE;
    if(page!=loaded_page){
        char filename[32];
        SDL_snprintf(filename,sizeof(filename),"ps5-banner-%d.bmp",page);
        if(scenes)SDL_DestroyTexture(scenes);
        scenes=load_art(renderer,filename);
        loaded_page=page;
    }
    const int tile=slot%SCENE_PAGE;
    *source=(SDL_Rect){tile%SCENE_COLS*SCENE_W,tile/SCENE_COLS*SCENE_H,SCENE_W,SCENE_H};
    return scenes;
}

static void cover(SDL_Renderer *renderer,SDL_Texture *font,SDL_Texture *atlas,int index,SDL_Rect destination)
{
    const int firstPS5=(int)(sizeof(catalog)/sizeof(catalog[0])-sizeof(ps5_game_art)/sizeof(ps5_game_art[0]));
    int artIndex=index;
    if(index>=firstPS5){
        int slot=ps5_game_art[index-firstPS5];
        SDL_Texture *page=slot<0?NULL:ps5_cover_page(renderer,slot/PS5_PAGE_SIZE);
        int width=destination.h*PS5_COVER_W/PS5_COVER_H;
        if(width>destination.w)width=destination.w;
        int height=width*PS5_COVER_H/PS5_COVER_W;
        destination=(SDL_Rect){destination.x+(destination.w-width)/2,
            destination.y+(destination.h-height)/2,width,height};
        if(page){
            slot%=PS5_PAGE_SIZE;
            SDL_Rect clip={slot%8*PS5_COVER_W,slot/8*PS5_COVER_H,
                           PS5_COVER_W,PS5_COVER_H};
            cover_art(renderer,page,clip,destination);
            return;
        }
        SDL_Rect scene;
        SDL_Texture *photo=scene_for(renderer,index,&scene);
        if(photo){
            const int portrait=scene.h*PS5_COVER_W/PS5_COVER_H;
            scene.x+=(scene.w-portrait)/2;
            scene.w=portrait;
            cover_art(renderer,photo,scene,destination);
            if(ps5_strip){
                const int strip=destination.h*PS5_COVER_STRIP_H/PS5_COVER_H;
                cover_art(renderer,ps5_strip,(SDL_Rect){0,0,PS5_COVER_W,PS5_COVER_STRIP_H},
                    (SDL_Rect){destination.x,destination.y,destination.w,strip});
            }
            return;
        }
        artIndex=-1;
    }
    if(artIndex<0 || (index<firstPS5 && index>=(int)(sizeof(cover_sizes)/sizeof(cover_sizes[0])))){
        fill(renderer,destination.x,destination.y,destination.w,destination.h,22,18,32);
        if(index>=firstPS5 && ps5_strip){
            SDL_Rect strip={destination.x,destination.y,destination.w,
                            destination.h*PS5_COVER_STRIP_H/PS5_COVER_H};
            SDL_RenderCopy(renderer,ps5_strip,NULL,&strip);
        }
        const Entry *entry=&catalog[index];
        char mark[3]={entry->title[0],entry->title[1],0};
        SDL_Rect badge={destination.x+destination.w/2-29,destination.y+destination.h/2-29,58,58};
        fill(renderer,badge.x,badge.y,badge.w,badge.h,57,38,86);
        frame(renderer,badge,126,82,188);
        text(renderer,font,badge.x+14,badge.y+18,mark,2,224,204,255);
        return;
    }
    int width=TILE_W,height=TILE_H;
    if(index<(int)(sizeof(cover_sizes)/sizeof(cover_sizes[0]))){
        width=cover_sizes[index][0];
        height=cover_sizes[index][1];
    }
    SDL_Rect clip={artIndex%8*TILE_W+(TILE_W-width)/2,artIndex/8*TILE_H+(TILE_H-height)/2,width,height};
    if(!atlas)return;
    const char *type=catalog[index].type;
    if(!SDL_strcasecmp(type,"Apps") || !SDL_strcasecmp(type,"Ferramentas") ||
       !SDL_strcasecmp(type,"Emuladores")){
        int side=SDL_min(destination.w,destination.h);
        int crop=SDL_min(clip.w,clip.h);
        clip=(SDL_Rect){clip.x+(clip.w-crop)/2,clip.y+(clip.h-crop)/2,crop,crop};
        SDL_Rect square={destination.x+(destination.w-side)/2,
            destination.y+(destination.h-side)/2,side,side};
        cover_art(renderer,atlas,clip,square);
        return;
    }
    SDL_Rect fitted=destination;
    if(destination.w*clip.h>destination.h*clip.w){
        fitted.w=destination.h*clip.w/clip.h;
        fitted.x+=(destination.w-fitted.w)/2;
    }else{
        fitted.h=destination.w*clip.h/clip.w;
        fitted.y+=(destination.h-fitted.h)/2;
    }
    cover_art(renderer,atlas,clip,fitted);
}

enum { HINT_PULSE_MS=300 };
static char active_hint;
static Uint32 hint_started;

static void rounded(SDL_Renderer *renderer,float x,float y,float width,float height,SDL_Color color)
{
    enum { SEGMENTS=48 };
    SDL_Vertex vertices[SEGMENTS+1];
    int triangles[SEGMENTS*3];
    const float radius=height/2.0f;
    vertices[0]=(SDL_Vertex){{x+width/2.0f,y+radius},color,{0,0}};
    for(int i=0;i<SEGMENTS;i++){
        const float angle=i*6.28318530718f/SEGMENTS;
        const float cosine=SDL_cosf(angle);
        const float center=cosine<0?x+radius:x+width-radius;
        vertices[i+1]=(SDL_Vertex){{center+radius*cosine,y+radius+radius*SDL_sinf(angle)},color,{0,0}};
        triangles[i*3]=0;
        triangles[i*3+1]=i+1;
        triangles[i*3+2]=(i+1)%SEGMENTS+1;
    }
    SDL_RenderGeometry(renderer,NULL,vertices,SDL_arraysize(vertices),triangles,SDL_arraysize(triangles));
}

static void disk(SDL_Renderer *renderer,int cx,int cy,int radius,SDL_Color color)
{
    rounded(renderer,cx-radius,cy-radius,radius*2,radius*2,color);
}

static void stroke(SDL_Renderer *renderer,float x,float y,float end_x,float end_y,SDL_Color color)
{
    const float dx=end_x-x,dy=end_y-y;
    const float line=SDL_sqrtf(dx*dx+dy*dy);
    const float nx=-dy/line,ny=dx/line;
    const SDL_Vertex vertices[]={
        {{x+nx,y+ny},color,{0,0}},{{x-nx,y-ny},color,{0,0}},
        {{end_x+nx,end_y+ny},color,{0,0}},{{end_x-nx,end_y-ny},color,{0,0}}
    };
    const int triangles[]={0,1,2,1,3,2};
    SDL_RenderGeometry(renderer,NULL,vertices,4,triangles,6);
}

static void hint(SDL_Renderer *renderer,SDL_Texture *font,int x,int y,char symbol,const char *name)
{
    int cx=x+15,cy=y+12;
    SDL_Color ink={198,179,230,255};
    switch(symbol){
    case 'S': ink=(SDL_Color){201,148,199,255}; break;
    case 'X': ink=(SDL_Color){169,169,216,255}; break;
    case 'O': ink=(SDL_Color){232,100,141,255}; break;
    case 'T': ink=(SDL_Color){142,206,182,255}; break;
    }
    const Uint32 elapsed=SDL_GetTicks()-hint_started;
    const int glow=symbol==active_hint && elapsed<HINT_PULSE_MS?
        100-(int)(elapsed*100/HINT_PULSE_MS):0;
    SDL_Color surface={13,16,23,255};

    if(glow)disk(renderer,cx,cy,17,(SDL_Color){ink.r*glow/350,ink.g*glow/350,ink.b*glow/350,255});
    disk(renderer,cx,cy,15,(SDL_Color){41+ink.r*glow/170,43+ink.g*glow/170,56+ink.b*glow/170,255});
    disk(renderer,cx,cy,14,surface);
    SDL_SetRenderDrawColor(renderer,ink.r,ink.g,ink.b,255);
    if(symbol=='O'){
        disk(renderer,cx,cy,8,ink);
        disk(renderer,cx,cy,6,surface);
    }else if(symbol=='S'){
        fill(renderer,cx-7,cy-7,14,14,ink.r,ink.g,ink.b);
        fill(renderer,cx-5,cy-5,10,10,surface.r,surface.g,surface.b);
    }else if(symbol=='X'){
        stroke(renderer,cx-6,cy-6,cx+6,cy+6,ink);
        stroke(renderer,cx+6,cy-6,cx-6,cy+6,ink);
    }else if(symbol=='L'||symbol=='l'||symbol=='r'){
        const char *button=symbol=='L'?"L3":symbol=='l'?"L1":"R1";
        text(renderer,font,cx-text_width(button,1)/2,cy-8,button,1,ink.r,ink.g,ink.b);
    }else if(symbol=='T'){
        stroke(renderer,cx,cy-8,cx-8,cy+6,ink);
        stroke(renderer,cx-8,cy+6,cx+8,cy+6,ink);
        stroke(renderer,cx+8,cy+6,cx,cy-8,ink);
    }else{
        fill(renderer,cx-2,cy-7,5,15,ink.r,ink.g,ink.b);
        fill(renderer,cx-7,cy-2,15,5,ink.r,ink.g,ink.b);
    }
    text(renderer,font,x+37,cy-8,name,1,213,201,234);
}

static void paragraph(SDL_Renderer *renderer,SDL_Texture *font,const char *value,
                      int x,int y,size_t columns,int lines)
{
    char line[96];
    value=tr(value);
    size_t remaining=strlen(value);
    for(int row=0;row<lines&&remaining;row++){
        size_t length=remaining<columns?remaining:columns;
        if(length<remaining){
            while(length&&value[length]!=' ')--length;
            if(!length){
                length=columns;
                while(length && ((unsigned char)value[length]&0xC0)==0x80)--length;
                if(!length)length=columns;
            }
        }
        memcpy(line,value,length);
        line[length]=0;
        text(renderer,font,x,y+21*row,line,1,196,191,212);
        value+=length;remaining-=length;
        while(remaining&&*value==' '){++value;--remaining;}
    }
}

enum { PS5_SECTION=0, TORRENT_SECTION=5 };
static const char *sections[]={"Jogos PS5","Jogos","Emuladores","Apps","Ferramentas","Torrents"};
typedef struct {const char *source; int seeds; const char *checked,*metadata,*hash;} TorrentSource;
static const TorrentSource torrent_sources[]={
#include "torrent-catalog.inc"
};
static const TorrentSource *bundled_torrent(const Entry *entry)
{
    for(size_t i=0;torrent_sources[i].source;i++)
        if(!SDL_strcasecmp(entry->source,torrent_sources[i].source))return &torrent_sources[i];
    return NULL;
}
static const char *library_torrent(const Entry *entry)
{
    static const struct { const char *source,*url; } sources[]={
#include "catalog-ps5-downloads.inc"
        {NULL,NULL}
    };
    for(size_t i=0;sources[i].source;i++)
        if(!SDL_strcasecmp(entry->source,sources[i].source))return sources[i].url;
    return NULL;
}

static struct {
    int open, key, genre, draft_genre;
    char draft[40], query[40];
} search;
static struct {
    DeepStorePairing credentials;
    SDL_Thread *thread;
    SDL_atomic_t done;
    int open, operation, result, paired;
    Uint64 deadline, next_check;
    const char *message;
} pairing;

static int contains_query(const char *text)
{
    size_t length=strlen(search.query);
    if(!length)return 1;
    for(;*text;text++)if(!SDL_strncasecmp(text,search.query,length))return 1;
    return 0;
}

static const char *genres[]={
    "Todos os generos","Acao","Aventura","RPG","Corridas","Desporto","Tiros",
    "Terror","Estrategia","Luta","Puzzle","Simulacao","Plataformas"
};
static const Uint16 ps5_genres[]={
#include "catalog-ps5-genres.inc"
};

static int filter_catalog(int *visible,int section)
{
    int total=0;
    if(section==TORRENT_SECTION)return 0;
    const int first_ps5=count-(int)SDL_arraysize(ps5_genres);
    for(int i=0;i<count;i++){
        if(section==PS5_SECTION && search.genre &&
           (i<first_ps5 || !(ps5_genres[i-first_ps5]&(1u<<(search.genre-1)))))continue;
        if(SDL_strcasecmp(catalog[i].type,sections[section])==0
           && (contains_query(catalog[i].title)||contains_query(catalog[i].note)))visible[total++]=i;
    }
    return total;
}

enum { STORAGE_PATH=800, STORAGE_LIMIT=96, STORAGE_ROWS=8 };
static struct {
    int open, cursor, count;
    Uint32 checked;
    char folder[STORAGE_PATH], chosen[STORAGE_PATH], items[STORAGE_LIMIT][STORAGE_PATH];
    const char *status;
} storage;

static int folder_exists(const char *path)
{
#ifdef _WIN32
    DWORD flags=GetFileAttributesA(path);
    return flags!=INVALID_FILE_ATTRIBUTES && (flags&FILE_ATTRIBUTE_DIRECTORY)
        && !(flags&FILE_ATTRIBUTE_REPARSE_POINT);
#else
    struct stat info;
    return lstat(path,&info)==0 && S_ISDIR(info.st_mode);
#endif
}

static void storage_add(const char *path)
{
    if(storage.count<STORAGE_LIMIT && !strpbrk(path,"\r\n") && folder_exists(path))
        SDL_strlcpy(storage.items[storage.count++],path,STORAGE_PATH);
}

static void storage_refresh(void)
{
    char previous[STORAGE_PATH]="";
    if(storage.cursor<storage.count)SDL_strlcpy(previous,storage.items[storage.cursor],sizeof(previous));
    storage.count=0;
    storage.cursor=0;
    storage.checked=SDL_GetTicks();
    if(!storage.folder[0]){
#ifdef _WIN32
        DWORD drives=GetLogicalDrives();
        for(int i=0;i<26;i++){
            char root[]={(char)('A'+i),':','/',0};
            if(!(drives&(1UL<<i)))continue;
            UINT type=GetDriveTypeA(root);
            if(type==DRIVE_FIXED||type==DRIVE_REMOVABLE)storage_add(root);
        }
#elif defined(DEEPSTORE_PS5)
        storage_add("/data");
        for(int i=0;i<8;i++){
            char path[32];
            SDL_snprintf(path,sizeof(path),"/mnt/usb%d",i);
            struct stat mount, parent;
            if(stat(path,&mount)==0 && stat("/mnt",&parent)==0 && mount.st_dev!=parent.st_dev)
                storage_add(path);
        }
#else
        storage_add("/");
#endif
    }else{
        char path[STORAGE_PATH],pattern[STORAGE_PATH+4];
        const char *separator=storage.folder[strlen(storage.folder)-1]=='/'?"":"/";
#ifdef _WIN32
        WIN32_FIND_DATAA data;
        SDL_snprintf(pattern,sizeof(pattern),"%s%s*",storage.folder,separator);
        HANDLE find=FindFirstFileA(pattern,&data);
        if(find!=INVALID_HANDLE_VALUE){
            do{
                if(data.cFileName[0]=='.' || !(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))continue;
                int n=SDL_snprintf(path,sizeof(path),"%s%s%s",storage.folder,separator,data.cFileName);
                if(n>0 && n<(int)sizeof(path))storage_add(path);
            }while(storage.count<STORAGE_LIMIT && FindNextFileA(find,&data));
            FindClose(find);
        }
#else
        (void)pattern;
        DIR *directory=opendir(storage.folder);
        if(directory){
            struct dirent *entry;
            while(storage.count<STORAGE_LIMIT && (entry=readdir(directory))){
                if(entry->d_name[0]=='.')continue;
                int n=SDL_snprintf(path,sizeof(path),"%s%s%s",storage.folder,separator,entry->d_name);
                if(n>0 && n<(int)sizeof(path))storage_add(path);
            }
            closedir(directory);
        }
#endif
    }
    for(int i=0;i<storage.count;i++)
        if(!strcmp(previous,storage.items[i]))storage.cursor=i;
}

static SDL_RWops *preferences(const char *name,const char *mode)
{
    char path[1024];
    char *base=SDL_GetPrefPath("DeepStore","Settings");
    if(!base)return NULL;
    int n=SDL_snprintf(path,sizeof(path),"%s%s",base,name);
    SDL_free(base);
    return n>0 && n<(int)sizeof(path)?SDL_RWFromFile(path,mode):NULL;
}

static SDL_AudioDeviceID ambience_device;
static Uint8 *ambience_data;
static Uint32 ambience_size,ambience_position;
static int ambience_enabled=1;

static void language_restore(void)
{
    SDL_RWops *file=preferences("language.txt","rb");
    if(!file){language_open=1;return;}
    char value[3]={0};
    size_t size=SDL_RWread(file,value,1,2);
    SDL_RWclose(file);
    for(size_t i=0;i<SDL_arraysize(language_codes);i++){
        if(size==2 && !strcmp(language_codes[i],value)){language=(int)i;return;}
    }
    language_open=1;
}

static void language_choose(enum Action action)
{
    if(action==LEFT || action==RIGHT)language^=1;
    if(action==UP)language=(language+6)%8;
    if(action==DOWN)language=(language+2)%8;
    if(action!=SELECT)return;
    SDL_RWops *file=preferences("language.txt","wb");
    if(file){SDL_RWwrite(file,language_codes[language],1,2);SDL_RWclose(file);}
    language_open=0;
}

static void ambience_restore(void)
{
    SDL_RWops *file=preferences("ambience.txt","rb");
    if(!file)return;
    char value;
    if(SDL_RWread(file,&value,1,1)==1)ambience_enabled=value!='0';
    SDL_RWclose(file);
}

static void ambience_toggle(void)
{
    ambience_enabled=!ambience_enabled;
    if(ambience_device)SDL_PauseAudioDevice(ambience_device,!ambience_enabled);
    SDL_RWops *file=preferences("ambience.txt","wb");
    if(file){
        const char value=ambience_enabled?'1':'0';
        SDL_RWwrite(file,&value,1,1);
        SDL_RWclose(file);
    }
}

static void storage_apply(const char *path)
{
    SDL_setenv("DEEPSTORE_DOWNLOAD_DIR",path,1);
    SDL_setenv("DEEPSTORE_TORRENT_DIR",path,1);
}

static void storage_restore(void)
{
    SDL_RWops *file=preferences("storage.txt","rb");
    if(!file)return;
    const size_t size=SDL_RWread(file,storage.chosen,1,sizeof(storage.chosen)-1);
    SDL_RWclose(file);
    storage.chosen[size]=0;
#ifdef _WIN32
    int absolute=size>=3 && storage.chosen[1]==':' && storage.chosen[2]=='/';
#else
    int absolute=size>0 && storage.chosen[0]=='/';
#endif
    if(absolute && !strpbrk(storage.chosen,"\r\n"))storage_apply(storage.chosen);
    else storage.chosen[0]=0;
}

static void storage_event(enum Action action,const SDL_Event *event)
{
    if(action==PREVIOUS_PAGE){language_open=1;return;}
    if(action==FILTER || (event->type==SDL_KEYDOWN && event->key.keysym.sym==SDLK_F6)){
        if(event->type!=SDL_KEYDOWN || !event->key.repeat)ambience_toggle();
        return;
    }
    if(action==BACK){
        if(!storage.folder[0]){storage.open=0;return;}
        char *slash=strrchr(storage.folder,'/');
#ifdef DEEPSTORE_PS5
        int at_root=!strcmp(storage.folder,"/data") ||
            (!strncmp(storage.folder,"/mnt/usb",8) && !strchr(storage.folder+8,'/'));
#elif defined(_WIN32)
        int at_root=strlen(storage.folder)==3 && storage.folder[1]==':';
#else
        int at_root=!strcmp(storage.folder,"/");
#endif
        if(at_root || !slash)storage.folder[0]=0;
        else if(slash==storage.folder || (slash==storage.folder+2 && storage.folder[1]==':'))slash[1]=0;
        else *slash=0;
        storage_refresh();
    }else if(action==UP && storage.cursor>0)--storage.cursor;
    else if(action==DOWN && storage.cursor+1<storage.count)++storage.cursor;
    else if(action==SELECT && storage.count){
        SDL_strlcpy(storage.folder,storage.items[storage.cursor],sizeof(storage.folder));
        storage_refresh();
    }else if((event->type==SDL_CONTROLLERBUTTONDOWN && event->cbutton.button==SDL_CONTROLLER_BUTTON_X)
             || (event->type==SDL_KEYDOWN && event->key.keysym.sym==SDLK_s)){
        if(!storage.folder[0] || !folder_exists(storage.folder)){
            storage.status="Abre uma pasta disponivel primeiro.";
            return;
        }
        SDL_strlcpy(storage.chosen,storage.folder,sizeof(storage.chosen));
        storage_apply(storage.chosen);
        SDL_RWops *file=preferences("storage.txt","wb");
        size_t length=strlen(storage.chosen);
        size_t written=file?SDL_RWwrite(file,storage.chosen,1,length):0;
        int closed=file?SDL_RWclose(file):-1;
        storage.status=written==length && closed==0?"Destino guardado.":"Destino alterado para esta sessao.";
    }
}

static void storage_overlay(SDL_Renderer *renderer,SDL_Texture *font)
{
    int width=0,height=0;
    SDL_GetRendererOutputSize(renderer,&width,&height);
    char line[90];
    overlay_surface(renderer,(SDL_Rect){114,70,924,470});
    
    text(renderer,font,143,93,"Opcoes",2,239,236,255);
    SDL_snprintf(line,sizeof(line),"UI: %d x %d",width,height);
    text(renderer,font,785,100,line,1,161,175,199);
    SDL_snprintf(line,sizeof(line),tr("Pasta atual: %.72s"),storage.folder[0]?storage.folder:tr("Unidades detetadas"));
    text(renderer,font,143,144,line,1,204,192,241);
    SDL_snprintf(line,sizeof(line),tr("Destino: %.73s"),storage.chosen[0]?storage.chosen:tr("Predefinido"));
    text(renderer,font,143,169,line,1,161,175,199);
    const int first=storage.cursor/STORAGE_ROWS*STORAGE_ROWS;
    for(int i=first;i<storage.count && i<first+STORAGE_ROWS;i++){
        int y=201+(i-first)*30;
        if(i==storage.cursor)fill(renderer,140,y,874,27,42,45,68);
        SDL_snprintf(line,sizeof(line),"%.84s",storage.items[i]);
        text(renderer,font,150,y+4,line,1,229,224,246);
    }
    if(!storage.count)text(renderer,font,150,210,"Sem subpastas acessiveis.",1,175,183,203);
    if(storage.status)text(renderer,font,143,448,storage.status,1,182,214,199);
    hint(renderer,font,143,485,'X',"Abrir");
    hint(renderer,font,351,485,'S',"Usar esta pasta");
    hint(renderer,font,625,485,'T',ambience_enabled?"Som ligado":"Som desligado");
    hint(renderer,font,858,485,'O',"Voltar");
    hint(renderer,font,143,513,'l',"Idioma");
}

static float ease(float value);
static int reduced_motion;

static void draw_backdrop(SDL_Renderer *renderer,Uint32 now)
{
    fill(renderer,0,0,WIDTH,HEIGHT,11,14,20);
    const float phase=reduced_motion?0.35f:(float)(now%10000)/10000.0f;
    const float drift=phase<0.5f?ease(phase*2):ease((1-phase)*2);
    const float center=210+drift*720;
    const SDL_Vertex wash[]={
        {{0,59},{15,21,34,255},{0,0}},
        {{center,59},{38,29,60,255},{0,0}},
        {{WIDTH,59},{15,20,31,255},{0,0}},
        {{0,575},{11,14,20,255},{0,0}},
        {{center,575},{19,22,36,255},{0,0}},
        {{WIDTH,575},{11,14,20,255},{0,0}}
    };
    const int triangles[]={0,1,3,1,4,3,1,2,4,2,5,4};
    SDL_RenderGeometry(renderer,NULL,wash,SDL_arraysize(wash),triangles,SDL_arraysize(triangles));
}

static float card_focus(int index,int total,int cursor,int section,Uint32 now)
{
    static int from=-1,target=-1,previous_section=-1,previous_total=-1;
    static Uint32 started;
    if(section!=previous_section || total!=previous_total || cursor/PAGE_SIZE!=target/PAGE_SIZE){
        from=target=cursor;
        previous_section=section;
        previous_total=total;
    }else if(target!=cursor){
        from=target;
        target=cursor;
        started=now;
    }
    const float amount=reduced_motion || from==target?1.0f:ease((float)(now-started)/190.0f);
    if(index==target)return amount;
    return index==from?1.0f-amount:0.0f;
}

static const SDL_Rect banner_action={48,282,149,35};

static void headline(SDL_Renderer *renderer,SDL_Texture *font,int x,int y,const char *value,int scale)
{
    value=tr(value);
    while(scale>1 && text_width(value,scale)>520)--scale;
    SDL_SetTextureColorMod(font,249,247,251);
    label(renderer,font,x,y,value,scale);
}

static void pill_outline(SDL_Renderer *renderer,SDL_Rect rect,SDL_Color color)
{
    const float r=rect.h/2.0f;
    const float left=rect.x+r,right=rect.x+rect.w-r,y=rect.y+r;
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    stroke(renderer,left,rect.y,right,rect.y,color);
    stroke(renderer,left,rect.y+rect.h,right,rect.y+rect.h,color);
    for(int side=0;side<2;side++){
        const float cx=side?right:left;
        const float start=side?-1.57079632679f:1.57079632679f;
        for(int i=0;i<20;i++){
            const float a=start+i*0.15707963268f,b=a+0.15707963268f;
            stroke(renderer,cx+r*SDL_cosf(a),y+r*SDL_sinf(a),
                  cx+r*SDL_cosf(b),y+r*SDL_sinf(b),color);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
}

static void translucent_pill(SDL_Renderer *renderer,SDL_Rect rect,SDL_Color color)
{
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    rounded(renderer,rect.x,rect.y,rect.w,rect.h,color);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
}

static SDL_Rect catalog_card(int position)
{
    return (SDL_Rect){38+position*155,382,146,181};
}
static void selected_banner(SDL_Renderer *renderer,SDL_Texture *font,SDL_Texture *hero,
                            SDL_Texture *covers,int index,Uint32 now,int show_action)
{
    static int selected=-2;
    static Uint32 changed;
    if(index!=selected){
        selected=index;
        changed=now;
    }
    const float appear=reduced_motion?1.0f:ease((float)(now-changed)/240.0f);
    const int first_ps5=count-(int)SDL_arraysize(ps5_game_art);
    SDL_Rect scene;
    SDL_Texture *scenes=scene_for(renderer,index,&scene);
    fill(renderer,0,0,WIDTH,350,13,14,20);
    const int slide=(int)(18.0f*(1.0f-appear));
    SDL_Rect image={149+slide,0,WIDTH-149,350};
    SDL_Rect art_clip={149,0,WIDTH-149,350};
    SDL_RenderSetClipRect(renderer,&art_clip);
    if(scenes){
        const float phase=(float)(now%18000)/18000.0f;
        const float drift=reduced_motion?0.5f:ease(phase<0.5f?phase*2.0f:(1.0f-phase)*2.0f);
        const int pan=(int)(7.0f+22.0f*drift);
        SDL_Rect clip={scene.x+pan,scene.y+6,scene.w-36,scene.h-12};
        SDL_RenderCopy(renderer,scenes,&clip,&image);
    }else{
        if(hero)SDL_RenderCopy(renderer,hero,NULL,&image);
        if(index>=first_ps5){
            int art=ps5_game_art[index-first_ps5];
            SDL_Texture *page_art=art<0?NULL:ps5_cover_page(renderer,art/PS5_PAGE_SIZE);
            if(page_art){
                art%=PS5_PAGE_SIZE;
                const SDL_Rect crop={art%8*PS5_COVER_W,art/8*PS5_COVER_H+75,PS5_COVER_W,105};
                const SDL_Rect background={339+slide,0,WIDTH-339,350};
                SDL_RenderCopy(renderer,page_art,&crop,&background);
            }
        }
        if(index>=0 && index<first_ps5){
            const float phase=(float)(now%10000)/10000.0f;
            const float drift=reduced_motion?0.5f:ease(phase<0.5f?phase*2:(1-phase)*2);
            int x=812+slide+(int)(12*drift),y=76-(int)(9*drift);
            for(int ring=0;ring<4;ring++)
                disk(renderer,x+105,y+105,136-ring*10,
                     (SDL_Color){29+ring*4,21+ring*3,52+ring*7,255});
            cover(renderer,font,covers,index,(SDL_Rect){x,y,210,210});
        }else if(index>=0){
            cover(renderer,font,covers,index,(SDL_Rect){850,69,235,264});
        }
    }
    SDL_RenderSetClipRect(renderer,NULL);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    if(appear<1.0f){
        SDL_SetRenderDrawColor(renderer,13,14,20,(Uint8)(255*(1.0f-appear)));
        SDL_RenderFillRect(renderer,&art_clip);
    }
    const int indices[]={0,1,2,1,3,2};
    const SDL_Vertex fade_left[]={
        {{149,0},{13,14,20,255},{0,0}},{{629,0},{13,14,20,0},{0,0}},
        {{149,350},{13,14,20,255},{0,0}},{{629,350},{13,14,20,0},{0,0}}
    };
    const SDL_Vertex fade_bottom[]={
        {{0,234},{13,14,20,0},{0,0}},{{WIDTH,234},{13,14,20,0},{0,0}},
        {{0,350},{13,14,20,255},{0,0}},{{WIDTH,350},{13,14,20,255},{0,0}}
    };
    SDL_RenderGeometry(renderer,NULL,fade_left,4,indices,6);
    SDL_RenderGeometry(renderer,NULL,fade_bottom,4,indices,6);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
    fill(renderer,48,105,24,2,186,157,255);
    if(index<0){
        text(renderer,font,48,126,"Explorar o catalogo",2,244,246,251);
        return;
    }
    const Entry *entry=&catalog[index];
    text(renderer,font,83,98,entry->type,1,190,175,229);
    const size_t title_len=strlen(entry->title);
    if(title_len<=33)headline(renderer,font,48,122,entry->title,title_len<=23?4:3);
    else paragraph(renderer,font,entry->title,48,132,52,2);
    char metadata[68];
    SDL_snprintf(metadata,sizeof(metadata),"%.22s    %.24s",entry->version,entry->package);
    text(renderer,font,48,187,metadata,1,190,185,203);
    paragraph(renderer,font,entry->note,48,216,49,3);
    if(!show_action)return;
    pill_outline(renderer,banner_action,(SDL_Color){238,233,248,130});
    disk(renderer,67,299,8,(SDL_Color){231,224,246,255});
    text(renderer,font,63,291,"i",1,35,30,51);
    const Entry *selected_entry=&catalog[index];
    text(renderer,font,81,291,library_torrent(selected_entry)||bundled_torrent(selected_entry) ||
         download_available(selected_entry->source,selected_entry->version)?"Download":"Detalhes",1,251,247,255);

}

static void draw(SDL_Renderer *renderer,SDL_Texture *font,SDL_Texture *hero,SDL_Texture *atlas,SDL_Texture *brand,
                 int cursor,int detail,const int *visible,int total,int section)
{
    char line[160];
    const Uint32 now=SDL_GetTicks();
    draw_backdrop(renderer,now);
    if(section!=TORRENT_SECTION)
        selected_banner(renderer,font,hero,atlas,total?visible[cursor]:-1,now,!detail);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer,13,15,22,155);
    SDL_RenderFillRect(renderer,&(SDL_Rect){0,0,WIDTH,59});
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
    SDL_RenderCopy(renderer,brand,NULL,&(SDL_Rect){28,15,154,28});

    if(detail){
        int index=visible[cursor];
        const Entry *entry=&catalog[index];
        cover(renderer,font,atlas,index,(SDL_Rect){38,362,113,151});
        text(renderer,font,176,363,"Ficha do projeto",1,230,222,247);
        SDL_snprintf(line,sizeof(line),tr("Versao %s  /  %s"),entry->version,entry->package);
        text(renderer,font,176,396,line,1,243,237,252);
        SDL_snprintf(line,sizeof(line),tr("Firmware testado: %s"),*entry->tested?entry->tested:tr("consultar autor"));
        text(renderer,font,176,422,line,1,205,198,220);
        text(renderer,font,176,448,"Fonte do autor",1,180,167,217);
        text(renderer,font,176,470,entry->source,1,219,207,245);
        const TorrentSource *torrent=bundled_torrent(entry);
        if(torrent){
            if(torrent->seeds>=0)SDL_snprintf(line,sizeof(line),"Seeds: %d | %s",torrent->seeds,torrent->checked);
            else SDL_strlcpy(line,"Seeds: disponibilidade desconhecida",sizeof(line));
            text(renderer,font,633,396,line,1,205,198,220);
        }
        pill_outline(renderer,install_button,(SDL_Color){238,233,248,130});
        const char *torrent_url=library_torrent(entry);
        if(torrent || torrent_url){
            text(renderer,font,198,520,"Download",1,249,240,255);
#ifdef DEEPSTORE_BITTORRENT
            text(renderer,font,392,520,install_status?install_status:"Cruz para iniciar BitTorrent.",1,205,198,220);
#else
            text(renderer,font,392,520,install_status?install_status:"Motor BitTorrent indisponivel nesta versao.",1,205,198,220);
#endif
            return;
        }
        if(!SDL_strcasecmp(entry->type,"Jogos PS5")){
            text(renderer,font,198,520,"Ver ficha",1,249,240,255);
            text(renderer,font,392,520,install_status?install_status:"Abre a ficha na DeepStore.",1,205,198,220);
            return;
        }
#ifdef DEEPSTORE_DIRECT_DOWNLOAD
        int direct=download_available(entry->source,entry->version);
        text(renderer,font,198,520,direct?"Download":"Fonte oficial",1,249,240,255);
        text(renderer,font,392,520,direct?download_status():(install_status?install_status:"Abre a versao oficial do autor."),1,205,198,220);
        if(direct)progress_bar(renderer,(SDL_Rect){392,543,WIDTH-444,5},download_progress(entry->source,entry->version),
                               SDL_GetTicks(),!SDL_getenv("DEEPSTORE_REDUCED_MOTION"));
#else
        text(renderer,font,198,520,"Instalar",1,249,240,255);
        text(renderer,font,392,520,install_status?install_status:download_status(),1,205,198,220);
#endif
    }else{
        if(section==TORRENT_SECTION){
            fill(renderer,28,75,WIDTH-56,120,23,26,40);

            text(renderer,font,48,105,"Transferencias BitTorrent",2,239,231,255);
            text(renderer,font,48,156,"Ate 5 transferencias simultaneas",1,177,166,200);
        }
        for(int i=0,x=194;i<(int)(sizeof(sections)/sizeof(sections[0]));i++){
            const int width=text_width(tr(sections[i]),1)+22;
            if(i==section){
                pill_outline(renderer,(SDL_Rect){x,14,width,31},(SDL_Color){246,242,252,130});
            }
            text(renderer,font,x+11,21,sections[i],1,i==section?252:219,i==section?247:213,i==section?255:228);
            x+=width+5;
        }
        if(section==TORRENT_SECTION){
            int rows=0;
#ifdef DEEPSTORE_BITTORRENT
            for(int i=0;i<DEEPSTORE_TORRENT_LIMIT;i++){
                int entry,percent,seeds;
                const char *status;
                if(!torrent_snapshot(i,&entry,&percent,&seeds,&status))continue;
                const int y=247+rows++*62;
                const SDL_Rect row={28,y,WIDTH-56,58};
                fill(renderer,row.x,row.y,row.w,row.h,22,27,40);
                frame(renderer,row,50,59,80);
                cover(renderer,font,atlas,entry,(SDL_Rect){38,y+3,40,52});
                SDL_snprintf(line,sizeof(line),"%.50s",catalog[entry].title);
                text(renderer,font,95,y+10,line,1,236,230,251);
                SDL_snprintf(line,sizeof(line),"%s | %d%% | Seeds %d",tr(status),percent,seeds);
                text(renderer,font,660,y+10,line,1,196,181,223);
                progress_bar(renderer,(SDL_Rect){95,y+39,WIDTH-150,5},percent,now,0);
            }
#endif
            if(!rows)text(renderer,font,48,272,"Nenhuma transferencia. Escolhe Descarregar em Jogos PS5.",1,205,195,224);
        }else{
            text(renderer,font,38,355,sections[section],1,227,220,246);
            SDL_snprintf(line,sizeof(line),"%d / %d",total?cursor+1:0,total);
            text(renderer,font,WIDTH-132,355,line,1,177,168,198);
            const int first=cursor/PAGE_SIZE*PAGE_SIZE;
            for(int i=first;i<total&&i<first+PAGE_SIZE;i++){
                SDL_Rect card=catalog_card(i-first);
                const float focus=card_focus(i,total,cursor,section,now);
                const int lift=(int)(5.0f*focus);
                card.y-=lift;
                cover(renderer,font,atlas,visible[i],(SDL_Rect){card.x+4,card.y+1,card.w-8,172});
                if(focus>0)translucent_pill(renderer,(SDL_Rect){card.x+48,card.y+175,50,4},
                    (SDL_Color){186,157,255,(Uint8)(255*focus)});
            }
            if(!total)text(renderer,font,48,423,"Sem resultados. Abre a pesquisa para mudar o termo.",1,220,211,236);
        }
    }
    fill(renderer,0,575,WIDTH,HEIGHT-575,16,21,30);
    fill(renderer,28,575,WIDTH-56,1,42,52,69);
    if(detail){
        hint(renderer,font,28,588,'X',(library_torrent(&catalog[visible[cursor]])||bundled_torrent(&catalog[visible[cursor]]))?
             "Descarregar":
             !SDL_strcasecmp(catalog[visible[cursor]].type,"Jogos PS5")?"Abrir ficha":"Acao");
        hint(renderer,font,208,588,'O',"Voltar");
    }
    else if(section==TORRENT_SECTION){
        hint(renderer,font,28,588,'T',"Mudar separador");
        hint(renderer,font,260,588,'O',"Sair");
        hint(renderer,font,889,588,'L',"Opcoes");
    }else{
        hint(renderer,font,28,588,'+',"Navegar");
        hint(renderer,font,166,588,'T',"Separador");
        hint(renderer,font,284,588,'X',"Ficha");
        hint(renderer,font,399,588,'O',"Sair");
        hint(renderer,font,529,588,'S',"Pesquisar");
        hint(renderer,font,690,588,'l',"");
        hint(renderer,font,725,588,'r',"Pagina");
        hint(renderer,font,889,588,'L',"Opcoes");
    }
}

static float ease(float value)
{
    if(value<=0.0f)return 0.0f;
    if(value>=1.0f)return 1.0f;
    return value*value*(3.0f-2.0f*value);
}

static void lightning(SDL_Renderer *renderer,int left,int top,Uint32 elapsed)
{
    static const int bends[]={0,27,-12,24,-20,16,-28,11,-12,0};
    float intensity=ease((float)elapsed/500.0f)*(1.0f-ease(((float)elapsed-1250.0f)/1250.0f));
    if(intensity<=0.0f)return;
    SDL_Point path[10];
    for(int i=0;i<10;i++){
        path[i].x=left+23+i*63;
        path[i].y=top+147-i*8+bends[i]+(int)(4*SDL_sinf((float)elapsed/240.0f+i));
    }
    SDL_BlendMode previous;
    SDL_GetRenderDrawBlendMode(renderer,&previous);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    for(int width=3;width>=1;width--){
        SDL_SetRenderDrawColor(renderer,133,63,255,(Uint8)(intensity*16));
        for(int i=0;i<9;i++){
            SDL_RenderDrawLine(renderer,path[i].x,path[i].y-width,path[i+1].x,path[i+1].y-width);
            SDL_RenderDrawLine(renderer,path[i].x,path[i].y+width,path[i+1].x,path[i+1].y+width);
        }
    }
    SDL_SetRenderDrawColor(renderer,202,151,255,(Uint8)(intensity*155));
    SDL_RenderDrawLines(renderer,path,10);
    SDL_Point branch[]={path[7],{path[7].x+24,path[7].y-23},{path[7].x+52,path[7].y-29},{path[7].x+66,path[7].y-49}};
    SDL_SetRenderDrawColor(renderer,174,100,255,(Uint8)(intensity*110));
    SDL_RenderDrawLines(renderer,branch,4);
    SDL_SetRenderDrawBlendMode(renderer,previous);
}

typedef struct {
    char email[256],password[256];
    SDL_atomic_t done;
    AuthResult result;
} LoginWork;
typedef struct {
    int open,field,key,upper,symbols,signed_in;
    Uint32 signed_at;
    SDL_Thread *thread;
    LoginWork work;
    const char *message;
} Login;

static const char *keyboard[4]={"1234567890","qwertyuiop","asdfghjkl-","zxcvbnm@._"};
static const char *punctuation[4]={"!#$%&'*+/=","?^\x60{|}~@._","():;<>[],-","\\\" 0123456"};

static char login_letter(const Login *login,int position)
{
    char ch=(login->symbols?punctuation:keyboard)[position/10][position%10];
    if(login->upper&&ch>='a'&&ch<='z')ch=(char)(ch-'a'+'A');
    return ch;
}

static int login_thread(void *pointer)
{
    LoginWork *work=pointer;
    work->result=deepstore_login(work->email,work->password);
    auth_erase(work->password,sizeof(work->password));
    SDL_AtomicSet(&work->done,1);
    return 0;
}

static void login_start(Login *login)
{
    if(login->thread)return;
    if(!*login->work.email||!*login->work.password){
        login->message="Preenche o email e a palavra-passe.";
        return;
    }
    SDL_AtomicSet(&login->work.done,0);
    login->message="A ligar ao servidor da DeepStore...";
    login->thread=SDL_CreateThread(login_thread,"DeepStore login",&login->work);
    if(!login->thread)login->message="Nao foi possivel iniciar a ligacao.";
}

static void login_close(Login *login)
{
    if(!login->thread)auth_erase(login->work.password,sizeof(login->work.password));
    login->open=0;
    SDL_StopTextInput();
}

static int login_poll(Login *login)
{
    if(!login->thread||!SDL_AtomicGet(&login->work.done))return 0;
    SDL_WaitThread(login->thread,NULL);
    login->thread=NULL;
    switch(login->work.result){
        case AUTH_OK:
            login->signed_in=1;
            login->signed_at=SDL_GetTicks();
            login->message="Sessao iniciada.";
            break;
        case AUTH_BAD_CREDENTIALS: login->message="Verifica o email e a palavra-passe.";break;
        case AUTH_UNCONFIRMED: login->message="Confirma primeiro o email no site da DeepStore.";break;
        case AUTH_DISABLED: login->message="A conta nao tem acesso ativo.";break;
        case AUTH_LIMIT: login->message="Demasiadas tentativas. Aguarda e tenta novamente.";break;
        default: login->message="Sem ligacao segura. Confirma a rede e tenta novamente.";break;
    }
    return 1;
}

static void login_type(Login *login,const char *fragment)
{
    char *value=login->field?login->work.password:login->work.email;
    size_t current=strlen(value),length=strlen(fragment);
    if(length<sizeof(login->work.email)-current)memcpy(value+current,fragment,length+1);
}

static void login_delete(Login *login)
{
    char *value=login->field?login->work.password:login->work.email;
    size_t i=strlen(value);
    if(i){
        --i;
        while(i&&((unsigned char)value[i]&0xc0)==0x80)--i;
        value[i]=0;
    }
}

static void login_event(Login *login,const SDL_Event *event,enum Action action)
{
    Uint8 button=event->type==SDL_CONTROLLERBUTTONDOWN?event->cbutton.button:255;
    SDL_Keycode key=event->type==SDL_KEYDOWN?event->key.keysym.sym:0;
    if(action==BACK){login_close(login);return;}
    if(login->thread)return;
    if(login->signed_in){
        if(action==SELECT || button==SDL_CONTROLLER_BUTTON_START){
            login->signed_in=0;
            auth_erase(login->work.email,sizeof(login->work.email));
            login->message="Sessao terminada.";
        }
        return;
    }
    if(event->type==SDL_TEXTINPUT){login_type(login,event->text.text);return;}
    if(key==SDLK_TAB||button==SDL_CONTROLLER_BUTTON_Y){login->field=!login->field;return;}
    if(key==SDLK_BACKSPACE||button==SDL_CONTROLLER_BUTTON_X){login_delete(login);return;}
    if(button==SDL_CONTROLLER_BUTTON_RIGHTSHOULDER){login->upper=!login->upper;return;}
    if(button==SDL_CONTROLLER_BUTTON_LEFTSHOULDER){login->symbols=!login->symbols;return;}
    if(key==SDLK_RETURN||button==SDL_CONTROLLER_BUTTON_START){login_start(login);return;}
    if(action==LEFT)login->key=(login->key+39)%40;
    if(action==RIGHT)login->key=(login->key+1)%40;
    if(action==UP)login->key=(login->key+30)%40;
    if(action==DOWN)login->key=(login->key+10)%40;
    if(button==SDL_CONTROLLER_BUTTON_A){
        char c=login_letter(login,login->key);
        char fragment[2]={c,0};
        login_type(login,fragment);
    }
}

static void login_overlay(SDL_Renderer *renderer,SDL_Texture *font,const Login *login)
{
    overlay_surface(renderer,(SDL_Rect){162,73,828,500});
    
    text(renderer,font,190,93,"CONTA DEEPSTORE",2,237,222,255);
    if(login->signed_in){
        text(renderer,font,190,163,"Sessao iniciada",2,192,151,255);
        paragraph(renderer,font,login->work.email,190,212,73,2);
        hint(renderer,font,190,491,'X',"Terminar sessao");
        hint(renderer,font,410,491,'O',"Voltar");
    }else{
        text(renderer,font,190,151,"Email",1,200,176,233);
        text(renderer,font,190,211,"Palavra-passe",1,200,176,233);
        char masked[68];
        size_t length=login->thread?0:strlen(login->work.password);
        if(length>=sizeof(masked))length=sizeof(masked)-1;
        memset(masked,'*',length);masked[length]=0;
        const char *values[]={login->work.email,masked};
        for(int i=0;i<2;i++){
            int y=i?231:171;
            fill(renderer,190,y,770,34,24,18,37);
            frame(renderer,(SDL_Rect){190,y,770,34},login->field==i?193:68,login->field==i?152:54,login->field==i?250:92);
            size_t n=strlen(values[i]);
            text(renderer,font,200,y+7,n>73?values[i]+n-73:values[i],1,236,226,251);
        }
        for(int i=0;i<40;i++){
            int x=190+(i%10)*76,y=283+(i/10)*40;
            SDL_Rect key={x,y,68,34};
            fill(renderer,x,y,68,34,i==login->key?68:28,i==login->key?46:22,i==login->key?105:42);
            if(i==login->key)frame(renderer,key,195,152,249);
            char ch=login_letter(login,i);
            char letter[2]={ch,0};
            text(renderer,font,x+(ch==' '?9:29),y+7,ch==' '?"Espaco":letter,1,234,221,255);
        }
        text(renderer,font,190,453,"X  Letra   TRIANGULO  Campo   QUADRADO  Apagar   R1  SHIFT",1,207,187,237);
        text(renderer,font,190,478,"OPTIONS / ENTER  Entrar   L1  Simbolos   CIRCULO / ESC  Voltar",1,207,187,237);
    }
    if(login->message)text(renderer,font,190,532,login->message,1,208,180,255);
}

static int pairing_worker(void *context)
{
    (void)context;
    if(pairing.operation==0)pairing.result=deepstore_pair_begin(&pairing.credentials);
    else if(pairing.operation==1)pairing.result=deepstore_pair_confirm(&pairing.credentials);
    else pairing.result=deepstore_pair_end(&pairing.credentials);
    SDL_AtomicSet(&pairing.done,1);
    return 0;
}

static int pairing_expire(Uint64 now)
{
    if(pairing.thread || !pairing.deadline || now<pairing.deadline)return 0;
    pairing.message=pairing.paired?"Sessao expirada. Gera um novo codigo.":"Codigo expirado. Gera um novo codigo.";
    auth_erase(&pairing.credentials,sizeof(pairing.credentials));
    pairing.deadline=0;
    pairing.next_check=0;
    pairing.paired=0;
    return 1;
}

static void pairing_start(void)
{
    if(pairing.thread)return;
    pairing_expire(SDL_GetTicks64());
    pairing.operation=pairing.paired?2:pairing.credentials.code[0]?1:0;
    if(pairing.operation!=1)pairing.message="A contactar a DeepStore...";
    SDL_AtomicSet(&pairing.done,0);
    pairing.thread=SDL_CreateThread(pairing_worker,"DeepStore pairing",NULL);
    if(!pairing.thread){
        pairing.next_check=SDL_GetTicks64()+12000;
        pairing.message="Nao foi possivel iniciar a ligacao.";
    }
}

static int pairing_poll(void)
{
    Uint64 now=SDL_GetTicks64();
    if(!pairing.thread){
        if(pairing_expire(now))return 1;
        if(pairing.open && !pairing.paired && pairing.credentials.code[0] && now>=pairing.next_check){
            pairing_start();
            return 1;
        }
        return 0;
    }
    if(!SDL_AtomicGet(&pairing.done))return 0;
    SDL_WaitThread(pairing.thread,NULL);
    pairing.thread=NULL;
    if(pairing.operation==0 && pairing.result){
        pairing.deadline=now+600000;
        pairing.next_check=now+4000;
        pairing.message="Autoriza o codigo no site. A app confirma automaticamente.";
    }else if(pairing.operation==1 && pairing.result==1){
        pairing.paired=1;
        pairing.deadline=now+86400000;
        pairing.next_check=0;
        pairing.message="Sessao da app ativa. Cruz para terminar.";
    }else if(pairing.operation==1){
        pairing.next_check=now+(pairing.result==0?4000:12000);
        pairing.message=pairing.result==0?"A aguardar autorizacao. Confirma o codigo no site."
                                        :"Ligacao indisponivel. A app vai tentar novamente.";
    }else if(pairing.operation==2 && pairing.result==1){
        pairing.paired=0;
        pairing.deadline=0;
        pairing.message="Sessao terminada. Cruz para gerar um novo codigo.";
    }else pairing.message="Nao foi possivel ligar ao servico. Tenta novamente.";
    return 1;
}

static int begin_frame(SDL_Renderer *renderer)
{
    if(SDL_SetRenderTarget(renderer,ui_frame)!=0)return 0;
    return SDL_RenderSetLogicalSize(renderer,WIDTH,HEIGHT)==0;
}

static void present_frame(SDL_Renderer *renderer)
{
    SDL_SetRenderTarget(renderer,NULL);
    SDL_SetRenderDrawColor(renderer,0,0,0,255);
    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer,ui_frame,NULL,NULL);
    SDL_RenderPresent(renderer);
}

static void language_overlay(SDL_Renderer *renderer,SDL_Texture *font)
{
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer,10,12,19,221);
    SDL_RenderFillRect(renderer,&(SDL_Rect){0,59,WIDTH,HEIGHT-59});
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
    text(renderer,font,282,150,"Escolhe o idioma",2,249,245,255);
    for(int i=0;i<8;i++){
        int x=282+(i%2)*304,y=218+(i/2)*58;
        if(i==language)pill_outline(renderer,(SDL_Rect){x-12,y-2,260,36},(SDL_Color){195,169,245,145});
        text(renderer,font,x+8,y+7,language_names[i],1,240,234,252);
    }
    hint(renderer,font,282,482,'X',"Confirmar");
}

static void present_store(SDL_Renderer *renderer,SDL_Texture *font,SDL_Texture *hero,SDL_Texture *atlas,
                          SDL_Texture *brand,int cursor,int detail,const int *visible,int total,int section,
                          const Login *login)
{
    if(!begin_frame(renderer))return;
    draw(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section);
    translucent_pill(renderer,(SDL_Rect){WIDTH-324,11,182,35},(SDL_Color){34,27,48,175});
    text(renderer,font,WIDTH-315,19,login->signed_in?"OPTIONS  Perfil":"OPTIONS  Entrar",1,221,201,251);
    if(login->open)login_overlay(renderer,font,login);
    if(storage.open)storage_overlay(renderer,font);
    if(pairing.open){
        overlay_surface(renderer,(SDL_Rect){162,100,828,388});
        
        text(renderer,font,190,126,"Emparelhar DeepStore",2,237,222,255);
        text(renderer,font,190,191,"deepstore-ps5.pages.dev/conta?emparelhar=1",1,194,163,255);
        if((!pairing.thread || pairing.operation==1) && !pairing.paired && pairing.credentials.code[0])
            text(renderer,font,190,240,pairing.credentials.code,3,242,230,255);
        paragraph(renderer,font,pairing.message?pairing.message:"Prime Cruz para gerar um codigo.",190,320,68,2);
        if(!pairing.thread && (pairing.paired || !pairing.credentials.code[0]))
            hint(renderer,font,190,421,'X',pairing.paired?"Terminar sessao":"Gerar codigo");
        hint(renderer,font,420,421,'O',"Voltar");
    }
    if(search.open){
        overlay_surface(renderer,(SDL_Rect){162,73,828,500});
        
        text(renderer,font,190,96,section==TORRENT_SECTION?"Pesquisar torrents":"Pesquisar no catalogo",2,237,222,255);
        fill(renderer,190,145,770,36,34,25,49);
        text(renderer,font,201,153,*search.draft?search.draft:"Nome do jogo",1,248,241,255);
        if(section==PS5_SECTION)hint(renderer,font,190,410,'T',genres[search.draft_genre]);
        for(int i=0;i<40;i++){
            SDL_Rect tile={190+(i%10)*76,207+(i/10)*53,68,45};
            fill(renderer,tile.x,tile.y,tile.w,tile.h,i==search.key?115:39,38,64);
            char glyph[2]={i==39?'_':keyboard[i/10][i%10],0};
            text(renderer,font,tile.x+27,tile.y+13,glyph,1,237,222,255);
        }
        hint(renderer,font,190,460,'X',"Inserir");
        hint(renderer,font,370,460,'S',"Apagar");
        hint(renderer,font,550,460,'O',"Cancelar");
        text(renderer,font,190,510,"OPTIONS / ENTER  Aplicar pesquisa e filtro",1,218,202,240);
    }
    if(language_open)language_overlay(renderer,font);
    present_frame(renderer);
}

static void opening(SDL_Renderer *renderer,SDL_Texture *font,SDL_Texture *mark,
                    SDL_Texture *brand,Uint32 elapsed,Uint32 duration)
{
    if(!begin_frame(renderer))return;
    fill(renderer,0,0,WIDTH,HEIGHT,0,0,0);
    int left=WIDTH/2-310;
    int top=HEIGHT/2-112;
    lightning(renderer,left,top,elapsed);
    float reveal=ease(((float)elapsed-510.0f)/610.0f);
    float mark_in=ease((float)elapsed/280.0f)*(1.0f-reveal);
    if(mark_in>0.0f){
        SDL_SetTextureAlphaMod(mark,(Uint8)(255*mark_in));
        SDL_RenderCopy(renderer,mark,NULL,&(SDL_Rect){WIDTH/2-52,top+52,104,104});
        SDL_SetTextureAlphaMod(mark,255);
    }
    if(reveal>0.0f){
        int offset=(int)((1.0f-reveal)*13.0f);
        SDL_SetTextureAlphaMod(brand,(Uint8)(255*reveal));
        SDL_RenderCopy(renderer,brand,NULL,&(SDL_Rect){WIDTH/2-235,top+62+offset,470,85});
        SDL_SetTextureAlphaMod(brand,255);
    }
    text(renderer,font,WIDTH/2-90,top+166,"HOMEBREW PARA PS5",1,195,178,224);
    int percent=(int)((Uint64)(elapsed>duration?duration:elapsed)*100/duration);
    progress_bar(renderer,(SDL_Rect){left+52,top+203,516,8},percent,elapsed,1);
    present_frame(renderer);
}

static enum Action action_for(const SDL_Event *event)
{
    if (event->type == SDL_KEYDOWN) {
        SDL_Keycode key = event->key.keysym.sym;
        if (key == SDLK_UP) return UP;
        if (key == SDLK_DOWN) return DOWN;
        if (key == SDLK_LEFT) return LEFT;
        if (key == SDLK_RIGHT) return RIGHT;
        if (key == SDLK_TAB) return FILTER;
        if (key == SDLK_PAGEUP) return PREVIOUS_PAGE;
        if (key == SDLK_PAGEDOWN) return NEXT_PAGE;
        if (key == SDLK_RETURN) return SELECT;
        if (key == SDLK_ESCAPE) return BACK;
    }
    if (event->type == SDL_CONTROLLERBUTTONDOWN) {
        Uint8 button = event->cbutton.button;
        if (button == SDL_CONTROLLER_BUTTON_DPAD_UP) return UP;
        if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) return DOWN;
        if (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT) return LEFT;
        if (button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) return RIGHT;
        if (button == SDL_CONTROLLER_BUTTON_Y) return FILTER;
        if (button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) return PREVIOUS_PAGE;
        if (button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) return NEXT_PAGE;
        if (button == SDL_CONTROLLER_BUTTON_A) return SELECT;
        if (button == SDL_CONTROLLER_BUTTON_B) return BACK;
    }
    return NONE;
}

static int search_event(const SDL_Event *event,enum Action action,int section)
{
    Uint8 button=event->type==SDL_CONTROLLERBUTTONDOWN?event->cbutton.button:255;
    SDL_Keycode key=event->type==SDL_KEYDOWN?event->key.keysym.sym:0;
    if(action==BACK || key==SDLK_RETURN || button==SDL_CONTROLLER_BUTTON_START){
        search.open=0;
        SDL_StopTextInput();
        if(action==BACK)return 0;
        SDL_strlcpy(search.query,search.draft,sizeof(search.query));
        if(section==PS5_SECTION)search.genre=search.draft_genre;
        return 1;
    }
    if(section==PS5_SECTION && action==FILTER){
        search.draft_genre=(search.draft_genre+1)%SDL_arraysize(genres);
        return 0;
    }
    size_t length=strlen(search.draft);
    if(key==SDLK_BACKSPACE || button==SDL_CONTROLLER_BUTTON_X){
        if(length)search.draft[length-1]=0;
    }else if(event->type==SDL_TEXTINPUT){
        for(const unsigned char *c=(const unsigned char *)event->text.text;*c && length+1<sizeof(search.draft);c++)
            if(*c>=32 && *c<127)search.draft[length++]=(char)*c;
        search.draft[length]=0;
    }else if(action==LEFT)search.key=(search.key+39)%40;
    else if(action==RIGHT)search.key=(search.key+1)%40;
    else if(action==UP)search.key=(search.key+30)%40;
    else if(action==DOWN)search.key=(search.key+10)%40;
    else if(button==SDL_CONTROLLER_BUTTON_A && length+1<sizeof(search.draft)){
        search.draft[length]=search.key==39?' ':keyboard[search.key/10][search.key%10];
        search.draft[length+1]=0;
    }
    return 0;
}

static int clicked(const SDL_Event *event,SDL_Rect rect)
{
    if(event->type!=SDL_MOUSEBUTTONUP||event->button.button!=SDL_BUTTON_LEFT)return 0;
    const int x=event->button.x,y=event->button.y;
    return x>=rect.x&&x<rect.x+rect.w&&y>=rect.y&&y<rect.y+rect.h;
}

static void open_release(const Entry *entry)
{
    if(!SDL_strcasecmp(entry->type,"Jogos PS5")){
        install_status=SDL_OpenURL(entry->release)==0?"Ficha da DeepStore aberta.":"Consulta a ficha no site DeepStore.";
        return;
    }
#ifdef DEEPSTORE_DIRECT_DOWNLOAD
    if(download_available(entry->source,entry->version)){
        download_start(entry->source,entry->version);
        return;
    }
#endif
    if(SDL_OpenURL(entry->release)==0)
        install_status="Fonte aberta. Segue as instrucoes do autor.";
    else
        install_status="Abre a fonte do autor no navegador para obter esta versao.";
}

static SDL_GameController *open_controller(void)
{
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (!SDL_IsGameController(i)) continue;
        SDL_GameController *controller = SDL_GameControllerOpen(i);
        if (controller) return controller;
    }
    return NULL;
}

static SDL_Texture *load_art(SDL_Renderer *renderer,const char *name)
{
    char path[4096];
    char *base=SDL_GetBasePath();
    int length=SDL_snprintf(path,sizeof(path),"%s%s",base?base:"",name);
    SDL_free(base);
    if(length<0 || length>=(int)sizeof(path))return NULL;
    SDL_Surface *image=SDL_LoadBMP(path);
#ifdef DEEPSTORE_PS5
    if(!image){
        SDL_snprintf(path,sizeof(path),"/app0/assets/%s",name);
        image=SDL_LoadBMP(path);
    }
#endif
    if(!image)return NULL;
    SDL_Texture *texture=SDL_CreateTextureFromSurface(renderer,image);
    SDL_FreeSurface(image);
    return texture;
}

static SDL_Texture *smooth_font(SDL_Renderer *renderer,SDL_Surface *bitmap)
{
    SDL_Surface *grey=SDL_ConvertSurfaceFormat(bitmap,SDL_PIXELFORMAT_RGB24,0);
    if(!grey)return NULL;
    SDL_Surface *rgba=SDL_CreateRGBSurfaceWithFormat(0,grey->w,grey->h,32,SDL_PIXELFORMAT_RGBA32);
    if(!rgba){
        SDL_FreeSurface(grey);
        return NULL;
    }
    for(int y=0;y<grey->h;y++){
        const Uint8 *source=(const Uint8 *)grey->pixels+y*grey->pitch;
        Uint8 *target=(Uint8 *)rgba->pixels+y*rgba->pitch;
        for(int x=0;x<grey->w;x++){
            target[x*4]=255;
            target[x*4+1]=255;
            target[x*4+2]=255;
            target[x*4+3]=source[x*3];
        }
    }
    SDL_Texture *texture=SDL_CreateTextureFromSurface(renderer,rgba);
    if(texture)SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
    SDL_FreeSurface(rgba);
    SDL_FreeSurface(grey);
    return texture;
}

static int load_sound(const char *name,SDL_AudioSpec *format,Uint8 **data,Uint32 *bytes)
{
    if(!(SDL_WasInit(SDL_INIT_AUDIO)&SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO)!=0)return 0;
    char path[4096];
    char *base=SDL_GetBasePath();
    int length=SDL_snprintf(path,sizeof(path),"%s%s",base?base:"",name);
    SDL_free(base);
    if(length<0 || length>=(int)sizeof(path))return 0;
    if(SDL_LoadWAV(path,format,data,bytes))return 1;
#ifdef DEEPSTORE_PS5
    SDL_snprintf(path,sizeof(path),"/app0/assets/%s",name);
    return SDL_LoadWAV(path,format,data,bytes)!=NULL;
#else
    return 0;
#endif
}

static void play_ambience(void)
{
    if(!ambience_device || !ambience_enabled)return;
    Uint32 queued=SDL_GetQueuedAudioSize(ambience_device);
    while(queued<24000){
        Uint32 bytes=ambience_size-ambience_position;
        if(bytes>12000)bytes=12000;
        if(SDL_QueueAudio(ambience_device,ambience_data+ambience_position,bytes)!=0)break;
        ambience_position=(ambience_position+bytes)%ambience_size;
        queued+=bytes;
    }
    SDL_PauseAudioDevice(ambience_device,0);
}

static void open_ambience(void)
{
    if(ambience_device)return;
    SDL_AudioSpec format;
    if(!load_sound("ambience.wav",&format,&ambience_data,&ambience_size) || !ambience_size)return;
    format.samples=1024;
    ambience_device=SDL_OpenAudioDevice(NULL,0,&format,NULL,0);
    if(ambience_device)play_ambience();
}

static SDL_AudioDeviceID prepare_startup_audio(Uint32 *duration)
{
    SDL_AudioSpec format;
    Uint8 *data=NULL;
    Uint32 bytes=0;
    if(!load_sound("startup.wav",&format,&data,&bytes))return 0;
    Uint32 bytes_per_second=(Uint32)format.freq*format.channels*(SDL_AUDIO_BITSIZE(format.format)/8);
    SDL_AudioDeviceID device=0;
    if(bytes&&bytes_per_second){
        format.samples=1024;
        device=SDL_OpenAudioDevice(NULL,0,&format,NULL,0);
        if(device){
            if(SDL_QueueAudio(device,data,bytes)==0){
                Uint32 milliseconds=(Uint32)(((Uint64)bytes*1000+bytes_per_second-1)/bytes_per_second);
                if(milliseconds>*duration)*duration=milliseconds;
            }else{
                SDL_CloseAudioDevice(device);
                device=0;
            }
        }
    }
    SDL_FreeWAV(data);
    return device;
}

int main(int argc, char **argv)
{
    int result = 1;
    int cursor = 0, detail = 0, running = 1;
    Login login={0};
    int section = PS5_SECTION;
    int visible[sizeof(catalog)/sizeof(catalog[0])];
    int total = filter_catalog(visible,section);
    int smoke=0, ultra_hd=0, login_seen=0;
    for(int i=1;i<argc;i++){
        smoke|=strcmp(argv[i],"--smoke-test")==0;
        ultra_hd|=strcmp(argv[i],"--4k")==0;
    }
    reduced_motion=SDL_getenv("DEEPSTORE_REDUCED_MOTION")!=NULL;
    int intro=!smoke && !reduced_motion;
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    SDL_Texture *font = NULL;
    SDL_Texture *hero = NULL;
    SDL_Texture *atlas = NULL;
    SDL_Texture *brand = NULL;
    SDL_Texture *mark = NULL;
    SDL_GameController *controller = NULL;
    SDL_AudioDeviceID startup_audio=0;

    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"linear");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) goto cleanup;
    if(!smoke){storage_restore();ambience_restore();language_restore();}
    Uint32 window_flags=SDL_WINDOW_ALLOW_HIGHDPI | (smoke ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE);
#ifdef DEEPSTORE_PS5
    if(!smoke)window_flags|=SDL_WINDOW_FULLSCREEN_DESKTOP;
#endif
    window = SDL_CreateWindow("DeepStore", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              ultra_hd?RENDER_W:WIDTH,ultra_hd?RENDER_H:HEIGHT,window_flags);
    if (!window) goto cleanup;
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer || SDL_RenderSetLogicalSize(renderer, WIDTH, HEIGHT) != 0) goto cleanup;
    ui_frame=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,RENDER_W,RENDER_H);
    if(!ui_frame || SDL_SetTextureScaleMode(ui_frame,SDL_ScaleModeLinear)!=0 ||
       SDL_SetRenderTarget(renderer,ui_frame)!=0 ||
       SDL_RenderSetLogicalSize(renderer,WIDTH,HEIGHT)!=0 ||
       SDL_SetRenderTarget(renderer,NULL)!=0)goto cleanup;

    char path[4096];
    char *base = SDL_GetBasePath();
    int length = SDL_snprintf(path, sizeof(path), "%sfont.bmp", base ? base : "");
    SDL_free(base);
    if (length < 0 || length >= (int)sizeof(path)) goto cleanup;
    SDL_Surface *bitmap = SDL_LoadBMP(path);
#ifdef DEEPSTORE_PS5
    if (!bitmap) bitmap = SDL_LoadBMP("/app0/assets/font.bmp");
#endif
    if (!bitmap) goto cleanup;
    font = smooth_font(renderer,bitmap);
    SDL_FreeSurface(bitmap);
    if (!font) goto cleanup;
    hero=load_art(renderer,"hero.bmp");
    atlas=load_art(renderer,"covers.bmp");
ps5_strip=load_art(renderer,"ps5-cover-strip.bmp");
    brand=load_art(renderer,"brand.bmp");
    mark=load_art(renderer,"mark.bmp");
    if(!hero||!atlas||!brand||!mark)goto cleanup;
    SDL_SetTextureBlendMode(brand,SDL_BLENDMODE_BLEND);
    SDL_SetTextureBlendMode(mark,SDL_BLENDMODE_BLEND);
    controller = open_controller();
    Uint32 intro_duration=1600;
    if(intro||smoke)startup_audio=prepare_startup_audio(&intro_duration);
    if(smoke && (!startup_audio || !SDL_GetQueuedAudioSize(startup_audio)))goto cleanup;
    if(intro)opening(renderer,font,mark,brand,0,intro_duration);
    else present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
    Uint32 start=SDL_GetTicks();
    if(intro && startup_audio)SDL_PauseAudioDevice(startup_audio,0);
    else if(!smoke)open_ambience();

    if (smoke) {
        if(total<2 || filter_catalog(visible,TORRENT_SECTION)!=0)goto cleanup;
        if(!ps5_strip || !ps5_cover_page(renderer,0) ||
           !ps5_cover_page(renderer,(int)SDL_arraysize(ps5_game_art)/PS5_PAGE_SIZE))goto cleanup;
        SDL_Event event = {0};
        event.type = SDL_KEYDOWN;
        event.key.keysym.sym = SDLK_F2;
        if (SDL_PushEvent(&event) != 1) goto cleanup;
        event.key.keysym.sym = SDLK_ESCAPE;
        if (SDL_PushEvent(&event) != 1) goto cleanup;
        event.type = SDL_CONTROLLERBUTTONDOWN;
        event.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
        if (SDL_PushEvent(&event) != 1) goto cleanup;
        event.type = SDL_KEYDOWN;
        event.key.keysym.sym = SDLK_RETURN;
        if (SDL_PushEvent(&event) != 1) goto cleanup;
    }

    while (running) {
        SDL_Event event;
        int pulsing=active_hint!=0;
        int received=SDL_WaitEventTimeout(&event,intro||pulsing?16:!smoke&&(!reduced_motion||detail)?33:120);
        if(pulsing && SDL_GetTicks()-hint_started>=HINT_PULSE_MS)active_hint=0;
        if(received && event.type==SDL_QUIT)break;
        if(intro){
            Uint32 elapsed=SDL_GetTicks()-start;
            int skip=received && ((event.type==SDL_KEYDOWN && !event.key.repeat) || event.type==SDL_CONTROLLERBUTTONDOWN);
            if(elapsed<intro_duration && !skip){
                opening(renderer,font,mark,brand,elapsed,intro_duration);
                continue;
            }
            intro=0;
            if(startup_audio){
                SDL_ClearQueuedAudio(startup_audio);
                SDL_CloseAudioDevice(startup_audio);
                startup_audio=0;
            }
            open_ambience();
            present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
            continue;
        }
        play_ambience();
        if(storage.open && SDL_GetTicks()-storage.checked>=1400){
            if(storage.folder[0] && !folder_exists(storage.folder)){
                storage.folder[0]=0;
                storage.status="A unidade deixou de estar disponivel.";
            }
            storage_refresh();
            present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
        }
        if(login.signed_in && SDL_GetTicks()-login.signed_at>=3600000){
            login.signed_in=0;
            auth_erase(login.work.email,sizeof(login.work.email));
            login.message="Sessao expirada. Volta a entrar.";
            present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
        }
        if(login_poll(&login)|pairing_poll())present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
        else if(!received && (!reduced_motion||detail||pulsing||section==TORRENT_SECTION) && !smoke)
            present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
        if (received) {
            if (event.type == SDL_QUIT) break;
            if(event.type==SDL_KEYDOWN && event.key.keysym.sym==SDLK_F11 && !event.key.repeat){
                Uint32 flags=SDL_GetWindowFlags(window);
                SDL_SetWindowFullscreen(window,(flags&SDL_WINDOW_FULLSCREEN_DESKTOP)?0:SDL_WINDOW_FULLSCREEN_DESKTOP);
            }
            if (event.type == SDL_CONTROLLERDEVICEREMOVED && controller &&
                !SDL_GameControllerGetAttached(controller)) {
                SDL_GameControllerClose(controller);
                controller = NULL;
            }
            if ((event.type == SDL_CONTROLLERDEVICEADDED || event.type == SDL_CONTROLLERDEVICEREMOVED) &&
                !controller) controller = open_controller();
            enum Action action = action_for(&event);
            if(language_open){
                language_choose(action);
                present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
                continue;
            }
            char pressed=action==SELECT?'X':action==BACK?'O':action==FILTER?'T':0;
            if((event.type==SDL_CONTROLLERBUTTONDOWN && event.cbutton.button==SDL_CONTROLLER_BUTTON_X)
               || (event.type==SDL_KEYDOWN && event.key.keysym.sym==SDLK_F3 && !event.key.repeat))pressed='S';
            if(pressed && !SDL_getenv("DEEPSTORE_REDUCED_MOTION")){
                active_hint=pressed;
                hint_started=SDL_GetTicks();
            }
            if(storage.open){
                storage_event(action,&event);
                present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
                continue;
            }
            if(!login.open && !pairing.open && !search.open &&
               ((event.type==SDL_KEYDOWN && event.key.keysym.sym==SDLK_F5 && !event.key.repeat) ||
                (event.type==SDL_CONTROLLERBUTTONDOWN && event.cbutton.button==SDL_CONTROLLER_BUTTON_LEFTSTICK))){
                storage.open=1;
                storage_refresh();
                present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
                continue;
            }
            if(pairing.open){
                if(action==BACK)pairing.open=0;
                else if(action==SELECT)pairing_start();
                present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
                continue;
            }
            if(!login.open && !search.open && ((event.type==SDL_KEYDOWN && event.key.keysym.sym==SDLK_F4) ||
               (event.type==SDL_CONTROLLERBUTTONDOWN && event.cbutton.button==SDL_CONTROLLER_BUTTON_BACK))){
                pairing.open=1;
                present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
                continue;
            }
            if(search.open){
                if(search_event(&event,action,section)){
                    total=filter_catalog(visible,section);
                    cursor=0;
                }
                present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
                continue;
            }
            if(!login.open && !detail && section!=TORRENT_SECTION &&
               ((event.type==SDL_KEYDOWN && event.key.keysym.sym==SDLK_F3 && !event.key.repeat) ||
                (event.type==SDL_CONTROLLERBUTTONDOWN && event.cbutton.button==SDL_CONTROLLER_BUTTON_X))){
                SDL_strlcpy(search.draft,search.query,sizeof(search.draft));
                search.draft_genre=search.genre;
                search.open=1;
                SDL_StartTextInput();
                present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
                continue;
            }
            if(login.open){
                login_event(&login,&event,action);
                present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
                continue;
            }
            if((event.type==SDL_KEYDOWN && event.key.keysym.sym==SDLK_F2 && !event.key.repeat)||
               (event.type==SDL_CONTROLLERBUTTONDOWN && event.cbutton.button==SDL_CONTROLLER_BUTTON_START)){
                login.open=1;
                login_seen=1;
                if(!login.signed_in)SDL_StartTextInput();
                present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
                continue;
            }
            if (action == BACK) {
                if (detail) {detail = 0; install_status=NULL;}
                else running = 0;
            } else if (detail && (action == SELECT || clicked(&event,install_button))) {
                const int index=visible[cursor];
                const Entry *entry=&catalog[index];
                const TorrentSource *torrent=bundled_torrent(entry);
                const char *url=library_torrent(entry);
                if(torrent||url){
#ifdef DEEPSTORE_BITTORRENT
                    int started=0;
                    install_status=torrent_start(index,torrent?torrent->metadata:NULL,
                                                 torrent?torrent->hash:NULL,
                                                 torrent?NULL:url,&started);
                    if(started){
                        section=TORRENT_SECTION;
                        total=0;
                        detail=0;
                        cursor=0;
                    }
#else
                    install_status="Motor BitTorrent indisponivel nesta versao.";
#endif
                }else open_release(entry);
            } else if (!detail && total && (action == SELECT || clicked(&event,banner_action))) {
                detail = 1;
                install_status=NULL;
            } else if (!detail && total && (event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION)){
                const int first=cursor/PAGE_SIZE*PAGE_SIZE;
                for(int i=first;i<total && i<first+PAGE_SIZE;i++){
                    const SDL_Rect card=catalog_card(i-first);
                    if(event.type==SDL_MOUSEMOTION){
                        int x=event.motion.x,y=event.motion.y;
                        if(x<card.x||x>=card.x+card.w||y<card.y-5||y>=card.y+card.h)continue;
                    }else if(!clicked(&event,card))continue;
                    cursor=i;
                    break;
                }
            } else if (!detail && action == FILTER) {
                section=(section+1)%(int)(sizeof(sections)/sizeof(sections[0]));
                total=filter_catalog(visible,section);
                cursor=0;
            } else if (!detail && action == LEFT && cursor>0) {
                --cursor;
            } else if (!detail && action == RIGHT && cursor+1<total) {
                ++cursor;
            } else if (!detail && action == UP && cursor>=PAGE_SIZE) {
                cursor-=PAGE_SIZE;
            } else if (!detail && action == DOWN && cursor+PAGE_SIZE<total) {
                cursor+=PAGE_SIZE;
            } else if (!detail && action == PREVIOUS_PAGE) {
                cursor = cursor >= PAGE_SIZE ? cursor-PAGE_SIZE : 0;
            } else if (!detail && action == NEXT_PAGE && total) {
                cursor = cursor+PAGE_SIZE < total ? cursor+PAGE_SIZE : total-1;
            }
            present_store(renderer,font,hero,atlas,brand,cursor,detail,visible,total,section,&login);
            if (smoke && detail) break;
        } else if (smoke) {
            break;
        }
    }

    result = smoke && (cursor != 1 || !detail || !login_seen || login.open) ? 1 : 0;

cleanup:
#ifdef DEEPSTORE_BITTORRENT
    torrent_stop();
#endif
    if(pairing.thread)SDL_WaitThread(pairing.thread,NULL);
    auth_erase(&pairing.credentials,sizeof(pairing.credentials));
    download_stop();
    if (result) fprintf(stderr, "DeepStore: %s\n", SDL_GetError());
    if(login.thread)SDL_WaitThread(login.thread,NULL);
    auth_erase(&login.work,sizeof(login.work));
    if (startup_audio) SDL_CloseAudioDevice(startup_audio);
    if(ambience_device)SDL_CloseAudioDevice(ambience_device);
    if(ambience_data)SDL_FreeWAV(ambience_data);
    if (controller) SDL_GameControllerClose(controller);
    if (mark) SDL_DestroyTexture(mark);
    if (brand) SDL_DestroyTexture(brand);
    for(unsigned i=0;i<SDL_arraysize(cover_cache);i++)
        if(cover_cache[i].texture)SDL_DestroyTexture(cover_cache[i].texture);
    if(ps5_strip) SDL_DestroyTexture(ps5_strip);
    if (atlas) SDL_DestroyTexture(atlas);
    if (hero) SDL_DestroyTexture(hero);
    if (font) SDL_DestroyTexture(font);
    if(ui_frame)SDL_DestroyTexture(ui_frame);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
