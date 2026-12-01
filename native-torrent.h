#ifndef DEEPSTORE_NATIVE_TORRENT_H
#define DEEPSTORE_NATIVE_TORRENT_H
#ifdef __cplusplus
extern "C" {
#endif
enum { DEEPSTORE_TORRENT_LIMIT=5 };
const char *torrent_start(int entry,const char *metadata,const char *hash,const char *url,int *started);
int torrent_snapshot(int slot,int *entry,int *percent,int *seeds,const char **status);
void torrent_stop(void);
#ifdef __cplusplus
}
#endif
#endif
