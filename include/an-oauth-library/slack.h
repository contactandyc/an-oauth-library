// SPDX-FileCopyrightText: 2026 Andy Curtis <contactandyc@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#ifndef AN_OAUTH_SLACK_H
#define AN_OAUTH_SLACK_H

#include "core.h"
#include "a-curl-library/curl_event_loop.h"

#ifdef __cplusplus
extern "C" {
#endif

an_oauth_credentials_t *an_oauth_slack_localhost_flow(
    curl_event_loop_t *loop,
    const an_oauth_app_t *app,
    const char *user_scopes,
    int port
);

#ifdef __cplusplus
}
#endif
#endif // AN_OAUTH_SLACK_H