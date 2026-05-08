// SPDX-FileCopyrightText: 2026 Andy Curtis <contactandyc@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#ifndef AN_OAUTH_CORE_H
#define AN_OAUTH_CORE_H

#include <stdint.h>
#include <stdbool.h>
#include "the-macro-library/macro_map.h"
#include "a-memory-library/aml_pool.h"
#include "a-json-library/ajson.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct an_oauth_kv_s {
    macro_map_t link;
    char *key;
    char *value;
} an_oauth_kv_t;

typedef struct an_oauth_app_s {
    char *client_id;
    char *client_secret;
} an_oauth_app_t;

typedef struct an_oauth_credentials_s {
    aml_pool_t *pool;
    char *client_id;
    char *client_secret;
    char *access_token;
    char *refresh_token;
    char *token_type;
    char *scope;
    uint64_t expires_in;
    macro_map_t *variables;
} an_oauth_credentials_t;

void an_oauth_credentials_free(an_oauth_credentials_t *creds);
bool an_oauth_save_credentials(const char *filepath, const an_oauth_credentials_t *creds);
const char *an_oauth_kv_get(const an_oauth_credentials_t *creds, const char *key);

an_oauth_app_t *an_oauth_load_app_credentials(aml_pool_t *pool, const char *filepath);
bool an_oauth_needs_reauth(const char *filepath, const char *required_scopes, const an_oauth_app_t *app);

bool an_oauth_capture_auth_code(const char *auth_url, int port, char *out_code, size_t max_code_len);
an_oauth_credentials_t *an_oauth_build_credentials_from_json(ajson_t *json, const an_oauth_app_t *app, const char *requested_scopes);

#ifdef __cplusplus
}
#endif
#endif // AN_OAUTH_CORE_H