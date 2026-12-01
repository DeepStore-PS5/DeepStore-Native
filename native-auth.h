#ifndef DEEPSTORE_AUTH_H
#define DEEPSTORE_AUTH_H
typedef enum { AUTH_OK, AUTH_BAD_CREDENTIALS, AUTH_UNCONFIRMED, AUTH_DISABLED, AUTH_NETWORK, AUTH_LIMIT } AuthResult;
AuthResult deepstore_login(const char *email,const char *password);
void auth_erase(void *buffer,unsigned int size);
typedef struct {
    char id[37], code[13], secret[73], session[73];
} DeepStorePairing;
int deepstore_pair_begin(DeepStorePairing *pairing);
int deepstore_pair_confirm(DeepStorePairing *pairing);
int deepstore_pair_end(DeepStorePairing *pairing);
#endif
