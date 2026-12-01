#ifndef DEEPSTORE_NATIVE_DOWNLOAD_H
#define DEEPSTORE_NATIVE_DOWNLOAD_H
#include <SDL.h>

const char *download_status(void);
int download_progress(const char *source, const char *version);
int download_available(const char *source, const char *version);
void download_start(const char *source, const char *version);
void download_stop(void);

#endif
