#include "native-auth.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

#define HOST "example.invalid"
#define PUBLIC_KEY ""
#define AUTH_REPLY_SIZE 12288

void auth_erase(void *buffer,unsigned int size)
{
    volatile unsigned char *p=buffer;
    while(size--)*p++=0;
}

#if defined(_WIN32) && !defined(DEEPSTORE_AUTH_HTTPS_TEST)
#include <windows.h>
#include <winhttp.h>
static int request(const char *route,const char *body,const char *token,char *reply,unsigned int capacity)
{
    if(!PUBLIC_KEY[0])return 0;
    WCHAR path[128],headers[9000];
    int status=0;
    HINTERNET session=WinHttpOpen(L"DeepStore Native/1.0",WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,NULL,NULL,0);
    if(!session)return 0;
    WinHttpSetTimeouts(session,4000,4000,7000,7000);
    HINTERNET connection=WinHttpConnect(session,L"example.invalid",443,0);
    HINTERNET req=NULL;
    if(!connection)goto cleanup;
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,route,-1,path,128))goto cleanup;
    req=WinHttpOpenRequest(connection,L"POST",path,NULL,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE);
    if(!req)goto cleanup;
    DWORD redirects=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if(!WinHttpSetOption(req,WINHTTP_OPTION_REDIRECT_POLICY,&redirects,sizeof(redirects)))goto cleanup;
    char header_utf8[4500];
    int count=snprintf(header_utf8,sizeof(header_utf8),"Content-Type: application/json\r\napikey: " PUBLIC_KEY "\r\n%s%s%s",
        token?"Authorization: Bearer ":"",token?token:"",token?"\r\n":"");
    if(count<0||count>=(int)sizeof(header_utf8)||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,header_utf8,-1,headers,9000)){
        auth_erase(header_utf8,sizeof(header_utf8));goto cleanup;
    }
    auth_erase(header_utf8,sizeof(header_utf8));
    DWORD size=(DWORD)strlen(body);
    BOOL sent=WinHttpSendRequest(req,headers,(DWORD)-1L,(LPVOID)body,size,size,0);
    auth_erase(headers,sizeof(headers));
    if(!sent||!WinHttpReceiveResponse(req,NULL))goto cleanup;
    DWORD code=0,length=sizeof(code);
    if(!WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&code,&length,NULL))goto cleanup;
    unsigned int used=0;
    while(used+1<capacity){
        DWORD got=0;
        if(!WinHttpReadData(req,reply+used,capacity-used-1,&got))goto cleanup;
        if(!got){reply[used]=0;status=(int)code;break;}
        used+=got;
    }
cleanup:
    if(req)WinHttpCloseHandle(req);
    if(connection)WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return status;
}
#elif (defined(DEEPSTORE_PS5) && defined(DEEPSTORE_PS5_HTTPS_AUTH)) || defined(DEEPSTORE_AUTH_HTTPS_TEST)
#include <curl/curl.h>
#include <stdlib.h>
typedef struct {char *data;unsigned int used,capacity;} Response;
static size_t collect(char *data,size_t size,size_t count,void *context)
{
    Response *response=context;
    size_t n=size*count;
    if(n>=response->capacity-response->used)return 0;
    memcpy(response->data+response->used,data,n);
    response->used+=(unsigned int)n;
    response->data[response->used]=0;
    return n;
}
static int request(const char *route,const char *body,const char *token,char *reply,unsigned int capacity)
{
    if(!PUBLIC_KEY[0])return 0;
    if(curl_global_init(CURL_GLOBAL_DEFAULT)!=CURLE_OK)return 0;
    CURL *curl=curl_easy_init();
    long status=0;
    if(!curl){curl_global_cleanup();return 0;}
    char url[256],authorization[4200];
    struct curl_slist *headers=NULL,*next;
#ifdef DEEPSTORE_AUTH_HTTPS_TEST
    const char *port_text=getenv("DEEPSTORE_AUTH_TEST_PORT");
    int port=port_text?atoi(port_text):0;
    if(port<1||port>65535)goto cleanup;
    snprintf(url,sizeof(url),"https://localhost:%d%s",port,route);
#else
    snprintf(url,sizeof(url),"https://" HOST "%s",route);
#endif
    const char *attributes[]={"Content-Type: application/json","apikey: " PUBLIC_KEY,authorization};
    if(token)snprintf(authorization,sizeof(authorization),"Authorization: Bearer %s",token);
    for(int i=0;i<(token?3:2);i++){
        next=curl_slist_append(headers,attributes[i]);
        if(!next)goto cleanup;
        headers=next;
    }
    Response response={reply,0,capacity};
    curl_easy_setopt(curl,CURLOPT_URL,url);
    curl_easy_setopt(curl,CURLOPT_HTTPHEADER,headers);
    curl_easy_setopt(curl,CURLOPT_POSTFIELDS,body);
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,collect);
    curl_easy_setopt(curl,CURLOPT_WRITEDATA,&response);
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT_MS,4000L);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT_MS,11000L);
    curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYPEER,1L);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYHOST,2L);
#ifdef DEEPSTORE_AUTH_HTTPS_TEST
    curl_easy_setopt(curl,CURLOPT_CAINFO,"work/deepstore-backoffice-qa/tls-cert.pem");
#else
    curl_easy_setopt(curl,CURLOPT_CAINFO,"/app0/assets/ca-bundle.pem");
#endif
    if(curl_easy_perform(curl)==CURLE_OK)curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);
cleanup:
    auth_erase(authorization,sizeof(authorization));
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    curl_global_cleanup();
    return (int)status;
}
#else
static int request(const char *route,const char *body,const char *token,char *reply,unsigned int capacity)
{
    if(!PUBLIC_KEY[0])return 0;
    (void)route;(void)body;(void)token;(void)reply;(void)capacity;
    return 0;
}
#endif

static int json_escape(const char *source,char *dest,unsigned int size)
{
    unsigned int i=0;
    for(;*source;source++){
        unsigned char c=(unsigned char)*source;
        if(c<32||i+2>=size)return 0;
        if(c=='"'||c=='\\')dest[i++]='\\';
        dest[i++]=(char)c;
    }
    dest[i]=0;
    return 1;
}

static int json_token(const char *reply,const char *field,char *token,unsigned int size)
{
    const char *p=strstr(reply,field);
    if(!p)return 0;
    p+=strlen(field);
    while(isspace((unsigned char)*p))p++;
    if(*p++!=':')return 0;
    while(isspace((unsigned char)*p))p++;
    if(*p++!='"')return 0;
    unsigned int i=0;
    for(;*p&&*p!='"';p++){
        if(i+1>=size||(!(isalnum((unsigned char)*p))&&*p!='.'&&*p!='-'&&*p!='_'))return 0;
        token[i++]=*p;
    }
    token[i]=0;
    return i>0&&*p=='"';
}

AuthResult deepstore_login(const char *email,const char *password)
{
    char email_json[512]={0},password_json[512]={0},body[1060]={0},reply[AUTH_REPLY_SIZE]={0},token[4096]={0};
    AuthResult outcome=AUTH_NETWORK;
    if(!json_escape(email,email_json,sizeof(email_json))||!json_escape(password,password_json,sizeof(password_json))){
        outcome=AUTH_BAD_CREDENTIALS;goto cleanup;
    }
    snprintf(body,sizeof(body),"{\"email\":\"%s\",\"password\":\"%s\"}",email_json,password_json);
    int status=request("/auth/v1/token?grant_type=password",body,NULL,reply,sizeof(reply));
    if(status==429)outcome=AUTH_LIMIT;
    else if(status==400||status==401||status==403)outcome=strstr(reply,"\"email_not_confirmed\"")?AUTH_UNCONFIRMED:AUTH_BAD_CREDENTIALS;
    else if(status==200&&json_token(reply,"\"access_token\"",token,sizeof(token))){
        auth_erase(reply,sizeof(reply));
        status=request("/rest/v1/rpc/is_store_member","{}",token,reply,sizeof(reply));
        if(status==200)outcome=strncmp(reply,"true",4)==0?AUTH_OK:AUTH_DISABLED;
    }
cleanup:
    auth_erase(email_json,sizeof(email_json));
    auth_erase(password_json,sizeof(password_json));
    auth_erase(body,sizeof(body));
    auth_erase(reply,sizeof(reply));
    auth_erase(token,sizeof(token));
    return outcome;
}

int deepstore_pair_begin(DeepStorePairing *pairing)
{
    char reply[1024]={0};
    DeepStorePairing issued={0};
    int status=request("/rest/v1/rpc/begin_store_pairing","{}",NULL,reply,sizeof(reply));
    int ready=status==200
        && json_token(reply,"\"id\"",issued.id,sizeof(issued.id)) && strlen(issued.id)==36
        && json_token(reply,"\"code\"",issued.code,sizeof(issued.code)) && strlen(issued.code)==12
        && json_token(reply,"\"device_secret\"",issued.secret,sizeof(issued.secret)) && strlen(issued.secret)==72;
    if(ready)*pairing=issued;
    auth_erase(&issued,sizeof(issued));
    auth_erase(reply,sizeof(reply));
    return ready;
}

int deepstore_pair_confirm(DeepStorePairing *pairing)
{
    if(!pairing->secret[0])return -1;
    char body[160],reply[1024]={0};
    snprintf(body,sizeof(body),"{\"device_id\":\"%s\",\"device_secret\":\"%s\"}",pairing->id,pairing->secret);
    int status=request("/rest/v1/rpc/redeem_store_pairing",body,NULL,reply,sizeof(reply));
    int result=-1;
    if(status==200){
        result=json_token(reply,"\"session_token\"",pairing->session,sizeof(pairing->session))
            && strlen(pairing->session)==72;
        if(result)auth_erase(pairing->secret,sizeof(pairing->secret));
        else auth_erase(pairing->session,sizeof(pairing->session));
    }
    auth_erase(body,sizeof(body));
    auth_erase(reply,sizeof(reply));
    return result;
}

int deepstore_pair_end(DeepStorePairing *pairing)
{
    char body[110],reply[64]={0};
    snprintf(body,sizeof(body),"{\"session_token\":\"%s\"}",pairing->session);
    int status=request("/rest/v1/rpc/end_store_device_session",body,NULL,reply,sizeof(reply));
    auth_erase(body,sizeof(body));
    if(status==200)auth_erase(pairing,sizeof(*pairing));
    return status==200;
}
