#include <stddef.h>

/* PacBrew libiconv queries the codeset; DeepStore uses a fixed UTF-8 locale. */
char *nl_langinfo(int item)
{
    static char utf8[] = "UTF-8";
    (void)item;
    return utf8;
}

extern size_t __mb_cur_max(void);

size_t ___mb_cur_max(void)
{
    return __mb_cur_max();
}
