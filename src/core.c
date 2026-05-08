// SPDX-FileCopyrightText: 2026 Andy Curtis <contactandyc@gmail.com>
// SPDX-License-Identifier: Apache-2.0
//
// Maintainer: Andy Curtis <contactandyc@gmail.com>

#include "an-oauth-library/core.h"
#include "h2o-c-library/h2o_c.h"
#include "the-io-library/io.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// --- Macro Map Generation ---
static int kv_cmp(const an_oauth_kv_t *a, const an_oauth_kv_t *b) {
    return strcmp(a->key, b->key);
}
static int kv_cmp_str(const char *k, const an_oauth_kv_t *n) {
    return strcmp(k, n->key);
}
macro_map_insert(an_oauth_kv_insert, an_oauth_kv_t, kv_cmp)
macro_map_find_kv(an_oauth_kv_find_internal, char, an_oauth_kv_t, kv_cmp_str)

const char *an_oauth_kv_get(const an_oauth_credentials_t *creds, const char *key) {
    if (!creds || !creds->variables) return NULL;
    an_oauth_kv_t *node = an_oauth_kv_find_internal(creds->variables, (char *)key);
    return node ? node->value : NULL;
}

// --- Pool-Backed Architecture ---
void an_oauth_credentials_free(an_oauth_credentials_t *creds) {
    if (creds && creds->pool) {
        aml_pool_destroy(creds->pool); // Wipes everything in O(1)
    }
}

bool an_oauth_save_credentials(const char *filepath, const an_oauth_credentials_t *creds) {
    if (!creds || !filepath) return false;
    FILE *f = fopen(filepath, "w");
    if (!f) return false;

    fprintf(f, "{\n");
    fprintf(f, "  \"type\": \"authorized_user\",\n");
    if (creds->client_id) fprintf(f, "  \"client_id\": \"%s\",\n", creds->client_id);
    if (creds->client_secret) fprintf(f, "  \"client_secret\": \"%s\",\n", creds->client_secret);
    if (creds->refresh_token) fprintf(f, "  \"refresh_token\": \"%s\",\n", creds->refresh_token);
    if (creds->access_token) fprintf(f, "  \"access_token\": \"%s\",\n", creds->access_token);
    if (creds->scope) fprintf(f, "  \"scope\": \"%s\",\n", creds->scope);
    fprintf(f, "  \"expires_in\": %llu\n", creds->expires_in);
    fprintf(f, "}\n");

    fclose(f);
    return true;
}

an_oauth_app_t *an_oauth_load_app_credentials(aml_pool_t *pool, const char *filepath) {
    size_t len = 0;
    char *data = io_pool_read_file(pool, &len, filepath);
    if (!data) return NULL;

    ajson_t *json = ajson_parse_string(pool, data);
    if (!json || ajson_is_error(json)) return NULL;

    // Google nests credentials under "installed" (Desktop) or "web" (Web Apps)
    ajson_t *creds = ajsono_scan(json, "installed");
    if (!creds) creds = ajsono_scan(json, "web");
    if (!creds) creds = json; // Fallback to root for Slack/GitHub styles

    const char *cid = ajsono_scan_str(creds, "client_id", NULL);
    const char *csec = ajsono_scan_str(creds, "client_secret", NULL);

    if (!cid || !csec) return NULL;

    an_oauth_app_t *app = aml_pool_zalloc(pool, sizeof(*app));
    app->client_id = aml_pool_strdup(pool, cid);
    app->client_secret = aml_pool_strdup(pool, csec);

    return app;
}

an_oauth_credentials_t *an_oauth_build_credentials_from_json(ajson_t *json, const an_oauth_app_t *app, const char *requested_scopes) {
    if (!json || ajson_is_error(json)) return NULL;

    aml_pool_t *pool = aml_pool_init(4096);
    an_oauth_credentials_t *creds = aml_pool_zalloc(pool, sizeof(*creds));
    creds->pool = pool;

    if (app) {
        if (app->client_id) creds->client_id = aml_pool_strdup(pool, app->client_id);
        if (app->client_secret) creds->client_secret = aml_pool_strdup(pool, app->client_secret);
    }

    creds->access_token = aml_pool_strdup(pool, ajson_to_strd(pool, ajsono_scan(json, "access_token"), ""));

    const char *rt = ajson_to_strd(pool, ajsono_scan(json, "refresh_token"), "");
    if (rt && *rt) creds->refresh_token = aml_pool_strdup(pool, rt);

    creds->token_type = aml_pool_strdup(pool, ajson_to_strd(pool, ajsono_scan(json, "token_type"), ""));

    // Prefer explicitly requested scopes over server-returned scopes (as servers sometimes omit them if matched)
    if (requested_scopes && *requested_scopes) {
        creds->scope = aml_pool_strdup(pool, requested_scopes);
    } else {
        const char *sc = ajson_to_strd(pool, ajsono_scan(json, "scope"), "");
        if (sc && *sc) creds->scope = aml_pool_strdup(pool, sc);
    }

    creds->expires_in = (uint64_t)ajsono_scan_int(json, "expires_in", 0);

    // Extract any additional provider-specific variables (e.g., team_id) into the embedded map
    for (ajsono_t *kv = ajsono_first(json); kv; kv = ajsono_next(kv)) {
        const char *val_str = ajson_to_strd(pool, kv->value, NULL);
        if (val_str) {
            an_oauth_kv_t *node = aml_pool_calloc(pool, 1, sizeof(*node));
            node->key = aml_pool_strdup(pool, kv->key);
            node->value = aml_pool_strdup(pool, val_str);
            an_oauth_kv_insert(&creds->variables, node);
        }
    }

    return creds;
}

// --- Scope Validation ---
bool an_oauth_needs_reauth(const char *filepath, const char *required_scopes, const an_oauth_app_t *app) {
    if (access(filepath, F_OK) != 0) return true;

    aml_pool_t *pool = aml_pool_init(4096);
    size_t len = 0;
    char *data = io_pool_read_file(pool, &len, filepath);

    if (!data) {
        aml_pool_destroy(pool);
        return true;
    }

    ajson_t *json = ajson_parse_string(pool, data);
    if (!json || ajson_is_error(json)) {
        aml_pool_destroy(pool);
        return true;
    }

    // 1. App Validation: Ensure the config wasn't generated for a different Client ID
    if (app && app->client_id) {
        const char *saved_cid = ajsono_scan_str(json, "client_id", "");
        if (strcmp(saved_cid, app->client_id) != 0) {
            printf("[OAuth] Client ID mismatch. Re-auth required.\n");
            aml_pool_destroy(pool);
            return true;
        }
    }

    // 2. Scope Validation: Ensure all requested scopes exist in the saved scope string
    if (required_scopes && strlen(required_scopes) > 0) {
        const char *saved_scopes = ajson_to_strd(pool, ajsono_scan(json, "scope"), "");
        char *req_copy = aml_pool_strdup(pool, required_scopes);
        char *token = strtok(req_copy, " ,");

        while (token != NULL) {
            if (strstr(saved_scopes, token) == NULL) {
                printf("[OAuth] Missing required scope: %s\n", token);
                aml_pool_destroy(pool);
                return true;
            }
            token = strtok(NULL, " ,");
        }
    }

    aml_pool_destroy(pool);
    return false;
}

// --- H2O Webserver Capture Flow ---
typedef struct { char *out_code; size_t max_len; } oauth_h2o_state_t;

static h2o_c_response_t *oauth_callback_handler(void *arg, const char *method, const char *path, h2o_c_header_t *in_headers, const char *body, size_t body_len) {
    oauth_h2o_state_t *state = arg;

    const char *code_start = strstr(path, "code=");
    if (!code_start) {
        // Ignore stray browser requests like /favicon.ico
        // Using our new helper here too!
        return h2o_c_make_response_and_close(404, "Not Found", "Not Found", 9, "text/plain");
    }

    code_start += 5; // skip "code="
    const char *code_end = strchr(code_start, '&');
    size_t len = code_end ? (size_t)(code_end - code_start) : strlen(code_start);

    if (len < state->max_len) {
        strncpy(state->out_code, code_start, len);
        state->out_code[len] = '\0';
    }

    // Signal the background libuv async to gracefully close all active listeners and exit
    h2o_c_stop();

    const char *html = "<html><body style=\"font-family: sans-serif; text-align: center; margin-top: 50px;\">"
                       "<h1>Authentication Successful!</h1><p>You may close this tab and return to the terminal.</p></body></html>";

    // SO CLEAN! No manual h_conn struct, no linked-list prepend. Just one perfect function.
    return h2o_c_make_response_and_close(200, "OK", html, strlen(html), "text/html");
}

bool an_oauth_capture_auth_code(const char *auth_url, int port, char *out_code, size_t max_code_len) {
    oauth_h2o_state_t state = { .out_code = out_code, .max_len = max_code_len };
    out_code[0] = '\0';

    h2o_c_options_t h2o_opts = {0};
    h2o_opts.port = port;
    h2o_opts.address = "127.0.0.1";
    h2o_opts.thread_pool_size = 1;

    h2o_c_init(&h2o_opts);
    h2o_c_use("GET", "/", oauth_callback_handler, &state);

    char cmd[2048];
#ifdef __APPLE__
    snprintf(cmd, sizeof(cmd), "open \"%s\"", auth_url);
#else
    snprintf(cmd, sizeof(cmd), "xdg-open \"%s\"", auth_url);
#endif
    system(cmd);

    h2o_c_run(); // Blocks until h2o_c_stop is called in the callback
    h2o_c_destroy();

    return strlen(out_code) > 0;
}
