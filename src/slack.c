// SPDX-FileCopyrightText: 2026 Andy Curtis <contactandyc@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "an-oauth-library/slack.h"
#include "a-curl-library/sinks/memory.h"
#include <stdio.h>

typedef struct {
    curl_event_loop_t *loop;
    ajson_t *json_resp;
} exchange_ctx_t;

static void exchange_cb(char *data, size_t length, bool success, CURLcode result, long http_code, const char *error_msg, void *arg, curl_event_request_t *req) {
    exchange_ctx_t *ctx = (exchange_ctx_t *)arg;
    if (success && http_code == 200) {
        ctx->json_resp = ajson_parse_string(req->pool, data);
        bool ok_flag = ajsono_scan_bool(ctx->json_resp, "ok", false);
        if (!ok_flag) {
            fprintf(stderr, "[OAuth] Slack returned error: %s\n", ajsono_scan_str(ctx->json_resp, "error", "unknown"));
            ctx->json_resp = NULL;
        }
    } else {
        fprintf(stderr, "[OAuth] Slack token exchange failed. HTTP %ld\n%s\n", http_code, data);
    }
    curl_event_loop_stop(ctx->loop);
}

an_oauth_credentials_t *an_oauth_slack_localhost_flow(
    curl_event_loop_t *loop, const an_oauth_app_t *app, const char *user_scopes, int port)
{
    char redirect_uri[256];
    snprintf(redirect_uri, sizeof(redirect_uri), "http://localhost:%d", port);

    char auth_url[2048];
    snprintf(auth_url, sizeof(auth_url),
        "https://slack.com/oauth/v2/authorize"
        "?client_id=%s&redirect_uri=%s&user_scope=%s",
        app->client_id, redirect_uri, user_scopes);

    char code[1024];
    if (!an_oauth_capture_auth_code(auth_url, port, code, sizeof(code))) {
        return NULL;
    }

    char post_body[2048];
    snprintf(post_body, sizeof(post_body),
        "code=%s&client_id=%s&client_secret=%s&redirect_uri=%s",
        code, app->client_id, app->client_secret, redirect_uri);

    curl_event_request_t *req = curl_event_request_build_post(
        "https://slack.com/api/oauth.v2.access", post_body, "application/x-www-form-urlencoded", NULL, NULL);

    exchange_ctx_t ctx = { .loop = loop, .json_resp = NULL };
    memory_sink(req, exchange_cb, &ctx);

    curl_event_loop_submit(loop, req, 0);
    curl_event_loop_run(loop);

    return an_oauth_build_credentials_from_json(ctx.json_resp, app, user_scopes);
}