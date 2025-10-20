// spotify_token_manager.c
// Handles reading, writing, and refreshing Spotify API tokens.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <jansson.h>
#include <curl/curl.h>

#include "config.h"
#include "spotify_token_manager.h"

#define TOKEN_FILE "tokens.json"

// Struct for storing curl response data
struct curl_string {
    char *ptr;
    size_t len;
};

static void init_string(struct curl_string *s) {
    s->len = 0;
    s->ptr = malloc(1);
    s->ptr[0] = '\0';
}

static size_t writefunc(void *ptr, size_t size, size_t nmemb, void *userdata) {
    struct curl_string *s = (struct curl_string*)userdata;
    size_t add = size * nmemb;
    s->ptr = realloc(s->ptr, s->len + add + 1);
    if (!s->ptr) {
        fprintf(stderr, "realloc() failed\n");
        exit(EXIT_FAILURE);
    }
    memcpy(s->ptr + s->len, ptr, add);
    s->len += add;
    s->ptr[s->len] = '\0';
    return add;
}

// Refresh the access token using the refresh token
static int refresh_access_token(const char* refresh_token) {
    CURL *curl = curl_easy_init();
    if (!curl) {
        fprintf(stderr, "Failed to initialize curl for token refresh.\n");
        return 0;
    }

    printf("Access token expired. Refreshing...\n");

    struct curl_string s;
    init_string(&s);

    char post_fields[512];
    snprintf(post_fields, sizeof(post_fields),
             "grant_type=refresh_token&refresh_token=%s&client_id=%s",
             refresh_token, CLIENT_ID);

    curl_easy_setopt(curl, CURLOPT_URL, "https://accounts.spotify.com/api/token");
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_fields);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writefunc);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);

    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        fprintf(stderr, "curl_easy_perform() failed during token refresh: %s\n", curl_easy_strerror(res));
        free(s.ptr);
        curl_easy_cleanup(curl);
        return 0;
    }

    // Parse the new token response
    json_error_t error;
    json_t *root = json_loads(s.ptr, 0, &error);
    free(s.ptr);
    curl_easy_cleanup(curl);

    if (!root) {
        fprintf(stderr, "Error parsing new token JSON: %s\n", error.text);
        return 0;
    }

    json_t *new_access_token_json = json_object_get(root, "access_token");
    json_t *expires_in_json = json_object_get(root, "expires_in");

    if (!json_is_string(new_access_token_json) || !json_is_integer(expires_in_json)) {
        fprintf(stderr, "New token response is missing required fields.\n");
        json_decref(root);
        return 0;
    }

    // Now, we need to update the original tokens.json file
    // First, load the old file
    json_t *old_tokens_root = json_load_file(TOKEN_FILE, 0, &error);
    if (!old_tokens_root) {
        fprintf(stderr, "Could not load old token file to update it.\n");
        json_decref(root);
        return 0;
    }

    // Update the values in the old JSON object
    json_object_set(old_tokens_root, "access_token", new_access_token_json);
    long expires_at = time(NULL) + json_integer_value(expires_in_json);
    json_object_set_new(old_tokens_root, "expires_at", json_integer(expires_at));
    
    // A new refresh token might be returned, update it if so
    json_t *new_refresh_token_json = json_object_get(root, "refresh_token");
    if (json_is_string(new_refresh_token_json)) {
        json_object_set(old_tokens_root, "refresh_token", new_refresh_token_json);
    }
    
    // Save the updated JSON back to the file
    if (json_dump_file(old_tokens_root, TOKEN_FILE, JSON_INDENT(2)) != 0) {
        fprintf(stderr, "Failed to save updated tokens to %s\n", TOKEN_FILE);
        json_decref(root);
        json_decref(old_tokens_root);
        return 0;
    }
    
    printf("Token refreshed successfully.\n");

    json_decref(root);
    json_decref(old_tokens_root);
    return 1;
}

// Main public function to get a valid access token
char* get_access_token() {
    FILE *f = fopen(TOKEN_FILE, "r");
    if (!f) {
        fprintf(stderr, "Token file not found. Please run './lyrify-auth' first.\n");
        return NULL;
    }
    fclose(f);

    json_error_t error;
    json_t *root = json_load_file(TOKEN_FILE, 0, &error);
    if (!root) {
        fprintf(stderr, "Error parsing %s: %s\nRun './lyrify-auth' again.\n", TOKEN_FILE, error.text);
        return NULL;
    }

    json_t *access_token_json = json_object_get(root, "access_token");
    json_t *refresh_token_json = json_object_get(root, "refresh_token");
    json_t *expires_at_json = json_object_get(root, "expires_at");

    // Check if the 'expires_at' field exists. If not, add it.
    if (!expires_at_json) {
        json_t *expires_in_json = json_object_get(root, "expires_in");
        if (json_is_integer(expires_in_json)) {
            long expires_at = time(NULL) + json_integer_value(expires_in_json) - 60; // Add buffer
            json_object_set_new(root, "expires_at", json_integer(expires_at));
            json_dump_file(root, TOKEN_FILE, JSON_INDENT(2));
            expires_at_json = json_object_get(root, "expires_at");
        } else {
            fprintf(stderr, "Token file is corrupted (missing expires_in). Please run './lyrify-auth' again.\n");
            json_decref(root);
            return NULL;
        }
    }

    long expires_at = json_integer_value(expires_at_json);

    // If token is expiring in the next 60 seconds, refresh it.
    if (time(NULL) >= expires_at - 60) {
        const char *refresh_token = json_string_value(refresh_token_json);
        if (!refresh_access_token(refresh_token)) {
            json_decref(root);
            return NULL;
        }
        // Reload the file to get the new token
        json_decref(root);
        root = json_load_file(TOKEN_FILE, 0, &error);
        if (!root) {
            fprintf(stderr, "Failed to reload token file after refresh.\n");
            return NULL;
        }
    }

    const char *token_str = json_string_value(json_object_get(root, "access_token"));
    char *token_copy = strdup(token_str);
    
    json_decref(root);
    return token_copy;
}
