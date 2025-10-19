// main.c
// Minimal: GET /v1/me/player/currently-playing, parse JSON, print title/artist/progress/duration
// Compile: gcc main.c -o parse_current -lcurl -ljansson

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <curl/curl.h>
#include <jansson.h>
#include "config.h"

struct curl_string {
    char *ptr;
    size_t len;
};

static void init_string(struct curl_string *s) {
    s->len = 0;
    s->ptr = malloc(1);
    if (!s->ptr) { fprintf(stderr, "malloc failed\n"); exit(1); }
    s->ptr[0] = '\0';
}

static size_t writefunc(void *ptr, size_t size, size_t nmemb, void *userdata) {
    struct curl_string *s = (struct curl_string*)userdata;
    size_t new_len = s->len + size * nmemb;
    char *tmp = realloc(s->ptr, new_len + 1);
    if (!tmp) { fprintf(stderr, "realloc failed\n"); return 0; }
    s->ptr = tmp;
    memcpy(s->ptr + s->len, ptr, size * nmemb);
    s->ptr[new_len] = '\0';
    s->len = new_len;
    return size * nmemb;
}

int main(void) {
    CURL *curl = NULL;
    CURLcode res;
    struct curl_string s;
    char auth_header[4096];

    init_string(&s);

    curl_global_init(CURL_GLOBAL_DEFAULT);
    curl = curl_easy_init();
    if (!curl) { fprintf(stderr, "curl init failed\n"); return 1; }

    snprintf(auth_header, sizeof(auth_header), "Authorization: Bearer %s", ACCESS_TOKEN);

    struct curl_slist *headers = NULL;
    headers = curl_slist_append(headers, auth_header);
    headers = curl_slist_append(headers, "User-Agent: spotify-lyrics-c/0.1");

    curl_easy_setopt(curl, CURLOPT_URL, "https://api.spotify.com/v1/me/player/currently-playing");
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writefunc);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);

    printf("Requesting currently-playing...\n");
    res = curl_easy_perform(curl);

    if (res != CURLE_OK) {
        fprintf(stderr, "curl error: %s\n", curl_easy_strerror(res));
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        free(s.ptr);
        curl_global_cleanup();
        return 1;
    }

    if (s.len == 0) {
        printf("No response body (204) or empty response. Is something playing?\n");
    } else {
        // parse JSON
        json_error_t err;
        json_t *root = json_loads(s.ptr, 0, &err);
        if (!root) {
            fprintf(stderr, "JSON parse error: %s (line %d, col %d)\n", err.text, err.line, err.column);
        } else {
            // progress_ms
            json_t *progress = json_object_get(root, "progress_ms");
            int prog = progress && json_is_integer(progress) ? (int)json_integer_value(progress) : -1;

            // duration_ms: inside item.duration_ms
            json_t *item = json_object_get(root, "item");
            int duration = -1;
            const char *title = NULL;
            const char *artist = NULL;
            if (item && json_is_object(item)) {
                json_t *d = json_object_get(item, "duration_ms");
                if (d && json_is_integer(d)) duration = (int)json_integer_value(d);

                json_t *t = json_object_get(item, "name");
                if (t && json_is_string(t)) title = json_string_value(t);

                json_t *artists = json_object_get(item, "artists");
                if (artists && json_is_array(artists) && json_array_size(artists) > 0) {
                    json_t *a0 = json_array_get(artists, 0);
                    json_t *an = json_object_get(a0, "name");
                    if (an && json_is_string(an)) artist = json_string_value(an);
                }
            }

            printf("\n--- Parsed Playback Info ---\n");
            printf("Title   : %s\n", title ? title : "[unknown]");
            printf("Artist  : %s\n", artist ? artist : "[unknown]");
            if (prog >= 0) printf("Progress: %d ms (%.1f s)\n", prog, prog/1000.0);
            else printf("Progress: [not available]\n");
            if (duration >= 0) printf("Duration: %d ms (%.1f s)\n", duration, duration/1000.0);
            else printf("Duration: [not available]\n");

            json_decref(root);
        }
    }

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    free(s.ptr);
    curl_global_cleanup();
    return 0;
}

