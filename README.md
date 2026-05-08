# an-oauth-library

A robust, asynchronous, and pool-backed C library for executing OAuth 2.0 localhost flows.

Designed for CLI tools, local daemons, and desktop applications, this library automates the entire OAuth dance: opening the user's browser, spinning up a temporary local web server to capture the redirect code, and exchanging it for access credentials.

## Features

* **Provider Support:** Native localhost flows for **Google**, **GitHub**, and **Slack**.
* **Zero-Friction Capture:** Automatically opens the user's default browser (via `open` on macOS or `xdg-open` on Linux) and spins up an embedded `h2o-c` web server to capture the callback.
* **Intelligent Scope Validation:** Automatically checks existing credential files to verify if the client ID matches and all required scopes are present, preventing unnecessary re-authentications.
* **Pool-Backed Memory:** Utilizes `a-memory-library` (`aml_pool_t`) for fast, leak-free, O(1) teardown of credential payloads.
* **Extensible Storage:** Automatically extracts and maps arbitrary key-value pairs returned by providers (e.g., team IDs, enterprise domains) into the credential struct.

---

## Dependencies

This library heavily integrates with the following ecosystem libraries:
* `a-curl-library`: For asynchronous token exchange requests.
* `h2o-c-library`: For the temporary localhost callback server.
* `a-json-library`: For parsing OAuth token payloads.
* `a-memory-library`: For memory pooling (`aml_pool_t`).
* `the-io-library`: For credential file management.

---

## Quick Start

### 1. The Application Credentials (`credentials.json`)
Before starting, ensure you have your provider's app credentials saved locally (e.g., downloaded from the Google Cloud Console).

```json
{
  "installed": {
    "client_id": "YOUR_CLIENT_ID",
    "client_secret": "YOUR_CLIENT_SECRET"
  }
}
```

### 2. Executing the Flow
Here is a standard integration using the Google OAuth flow. The library will check if the user is already authenticated with the correct scopes, and if not, execute the browser flow and save the resulting tokens.

```c
#include <stdio.h>
#include "a-curl-library/curl_event_loop.h"
#include "an-oauth-library/google.h"
#include "an-oauth-library/core.h"

int main() {
    const char *config_file = "config.json";
    const char *creds_file = "credentials.json";
    const char *scopes = "https://mail.google.com/";
    const int auth_port = 8080;

    // 1. Initialize a memory pool and load the App Credentials
    aml_pool_t *boot_pool = aml_pool_init(1024);
    an_oauth_app_t *app_creds = an_oauth_load_app_credentials(boot_pool, creds_file);

    if (!app_creds) {
        fprintf(stderr, "Failed to read %s\n", creds_file);
        aml_pool_destroy(boot_pool);
        return 1;
    }

    // 2. Check if we need to authorize (missing file, wrong client_id, or missing scopes)
    if (an_oauth_needs_reauth(config_file, scopes, app_creds)) {
        printf("Authorization required for scopes: %s\n", scopes);

        curl_global_init(CURL_GLOBAL_DEFAULT);
        curl_event_loop_t *temp_loop = curl_event_loop_init(NULL, NULL);

        // 3. Execute the localhost flow (opens browser, spins up server, exchanges token)
        an_oauth_credentials_t *creds = an_oauth_google_localhost_flow(
            temp_loop, app_creds, scopes, auth_port
        );

        curl_event_loop_destroy(temp_loop);

        if (!creds) {
            fprintf(stderr, "OAuth flow failed or was cancelled.\n");
            aml_pool_destroy(boot_pool);
            curl_global_cleanup();
            return 1;
        }

        // 4. Save the new tokens and free the credentials
        an_oauth_save_credentials(config_file, creds);
        an_oauth_credentials_free(creds);
        printf("Credentials saved to %s\n", config_file);
    } else {
        printf("Already authenticated with necessary scopes.\n");
    }

    aml_pool_destroy(boot_pool);
    return 0;
}
```

---

## API Reference

### Core Types

```c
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
    macro_map_t *variables; // Additional provider-specific data
} an_oauth_credentials_t;
```

### Core Functions (`core.h`)

* `an_oauth_load_app_credentials(pool, filepath)`: Parses your app's Client ID and Secret from a JSON file.
* `an_oauth_needs_reauth(filepath, required_scopes, app)`: Validates an existing `config.json` against your requested scopes and Client ID to determine if a new flow is necessary.
* `an_oauth_save_credentials(filepath, creds)`: Serializes authorized credentials into a standardized `authorized_user` JSON format.
* `an_oauth_kv_get(creds, key)`: Retrieves custom variables returned by the OAuth provider during token exchange.
* `an_oauth_credentials_free(creds)`: Destroys the underlying memory pool, freeing all associated strings and maps instantly.

### Provider Flows

All provider functions share a unified signature and cleanly block the calling thread until the user completes or cancels the browser authentication.

* **Google:** `an_oauth_google_localhost_flow(loop, app, scopes, port)`
* **GitHub:** `an_oauth_github_localhost_flow(loop, app, scopes, port)`
* **Slack:** `an_oauth_slack_localhost_flow(loop, app, scopes, port)`

---

## License

Apache-2.0 © 2026 Andy Curtis
