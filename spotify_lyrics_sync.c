// spotify_lyrics_sync.c
// Displays synced lyrics from LRCLIB based on Spotify's currently playing song.
// Build with: `make lyrify`

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <curl/curl.h>
#include <jansson.h>
#include <math.h>

#include "spotify_token_manager.h" // Our new token handler

typedef struct {
    int start_ms;
    char *text;
} lyric_line_t;

struct curl_string {
    char *ptr;
    size_t len;
};

//--------------------- CURL WRITE HANDLER ---------------------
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

//--------------------- SPOTIFY API CALLS ----------------------

// Fetches the raw JSON for the currently playing track from Spotify
char* get_spotify_current_raw(long long *rtt_ms) {
    CURL *curl = curl_easy_init();
    if (!curl) return NULL;

    char *access_token = get_access_token();
    if (!access_token) {
        curl_easy_cleanup(curl);
        return NULL;
    }

    struct curl_string s;
    init_string(&s);

    struct curl_slist *headers = NULL;
    char auth_header[256];
    snprintf(auth_header, sizeof(auth_header), "Authorization: Bearer %s", access_token);
    headers = curl_slist_append(headers, auth_header);

    curl_easy_setopt(curl, CURLOPT_URL, "https://api.spotify.com/v1/me/player/currently-playing");
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writefunc);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);
    
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    CURLcode res = curl_easy_perform(curl);
    clock_gettime(CLOCK_MONOTONIC, &end);
    *rtt_ms = (end.tv_sec - start.tv_sec) * 1000 + (end.tv_nsec - start.tv_nsec) / 1000000;

    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

    free(access_token);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        fprintf(stderr, "curl_easy_perform() failed: %s\n", curl_easy_strerror(res));
        free(s.ptr);
        return NULL;
    }
    
    if (http_code == 204) { // 204 No Content - nothing is playing
        free(s.ptr);
        return NULL;
    }
    
    if (http_code != 200) {
        fprintf(stderr, "Spotify API returned HTTP %ld\n", http_code);
        fprintf(stderr, "Response: %s\n", s.ptr);
        free(s.ptr);
        // An expired token often results in 401, the token manager will handle it on the next call.
        return NULL;
    }

    return s.ptr;
}

// Parses the playback JSON to extract key information
int parse_spotify_playback(const char *raw, char *id, char *title, char *artist, int *dur, int *prog) {
    if (!raw) return 0;
    json_error_t error;
    json_t *root = json_loads(raw, 0, &error);
    if (!root) return 0;

    int success = 0;
    json_t *item = json_object_get(root, "item");
    if (item && json_is_object(item)) {
        json_t *progress = json_object_get(root, "progress_ms");
        if (prog && progress) *prog = json_integer_value(progress);

        json_t *track_id = json_object_get(item, "id");
        if (id && track_id) strncpy(id, json_string_value(track_id), 127);
        
        json_t *duration = json_object_get(item, "duration_ms");
        if (dur && duration) *dur = json_integer_value(duration);

        json_t *name = json_object_get(item, "name");
        if (title && name) strncpy(title, json_string_value(name), 255);

        json_t *artists = json_object_get(item, "artists");
        if (artist && json_is_array(artists) && json_array_size(artists) > 0) {
            json_t *first_artist = json_array_get(artists, 0);
            json_t *artist_name = json_object_get(first_artist, "name");
            if (artist_name) strncpy(artist, json_string_value(artist_name), 255);
        }
        success = 1;
    }

    json_decref(root);
    return success;
}

//--------------------- LRCLIB API CALLS -----------------------
char* fetch_lrclib_raw(const char *artist, const char *title, int duration_s) {
    CURL *curl = curl_easy_init();
    if (!curl) return NULL;

    struct curl_string s;
    init_string(&s);

    char url[1024];
    char *escaped_artist = curl_easy_escape(curl, artist, 0);
    char *escaped_title = curl_easy_escape(curl, title, 0);
    snprintf(url, sizeof(url), "https://lrclib.net/api/get?artist_name=%s&track_name=%s&album_name=&duration=%d",
             escaped_artist, escaped_title, duration_s);
    curl_free(escaped_artist);
    curl_free(escaped_title);

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writefunc);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);
    
    CURLcode res = curl_easy_perform(curl);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        free(s.ptr);
        return NULL;
    }
    return s.ptr;
}

int parse_lrc_time_ms(const char *timestr) {
    int min, sec, cs;
    if (sscanf(timestr, "[%d:%d.%d]", &min, &sec, &cs) == 3) {
        return min * 60000 + sec * 1000 + cs * 10;
    }
    return -1;
}

// Parses raw LRC text into a structured array of lyric lines
int parse_lrc_to_lines(const char *lrc_text, lyric_line_t **lines_ptr, int *nlines_ptr) {
    int capacity = 20;
    *lines_ptr = malloc(sizeof(lyric_line_t) * capacity);
    *nlines_ptr = 0;
    
    char *lrc_copy = strdup(lrc_text);
    char *line = strtok(lrc_copy, "\n\r");
    while (line) {
        if (line[0] == '[' && (line[3] == ':' || line[4] == ':')) {
            int time_ms = parse_lrc_time_ms(line);
            char *text_start = strchr(line, ']');
            if (time_ms != -1 && text_start && *(text_start + 1) != '\0') {
                if (*nlines_ptr >= capacity) {
                    capacity *= 2;
                    *lines_ptr = realloc(*lines_ptr, sizeof(lyric_line_t) * capacity);
                }
                (*lines_ptr)[*nlines_ptr].start_ms = time_ms;
                (*lines_ptr)[*nlines_ptr].text = strdup(text_start + 1);
                (*nlines_ptr)++;
            }
        }
        line = strtok(NULL, "\n\r");
    }
    free(lrc_copy);
    return *nlines_ptr > 0;
}


int fetch_lrclib_lyrics(const char *artist, const char *title, int duration_ms, lyric_line_t **lines, int *nlines) {
    char *raw = fetch_lrclib_raw(artist, title, duration_ms / 1000);
    if (!raw) return 0;
    
    json_error_t error;
    json_t *root = json_loads(raw, 0, &error);
    free(raw);
    if (!root) return 0;

    const char *lrc_text = json_string_value(json_object_get(root, "syncedLyrics"));
    int success = 0;
    if (lrc_text) {
        success = parse_lrc_to_lines(lrc_text, lines, nlines);
    }
    json_decref(root);
    return success;
}

//--------------------- LYRIC DISPLAY LOGIC --------------------

int find_line_index(lyric_line_t *lines, int n, int progress_ms) {
    if (n == 0 || progress_ms < lines[0].start_ms) return -1;
    for (int i = 0; i < n - 1; i++) {
        if (progress_ms >= lines[i].start_ms && progress_ms < lines[i+1].start_ms) {
            return i;
        }
    }
    return n - 1; // Last line
}

void display_line(int idx, lyric_line_t *lines, int nlines) {
    printf("\r\033[K"); // Erase line
    if (idx >= 0 && idx < nlines) {
        // ANSI escape codes for bold and green text
        printf("\033[1;32m%s\033[0m", lines[idx].text);
    }
    fflush(stdout);
}


//--------------------- MAIN LOOP ------------------------------

int main(void) {
    char last_id[128] = "";
    lyric_line_t *lines = NULL;
    int nlines = 0;

    printf("Lyrify - Synced Lyrics for Spotify\n");
    printf("------------------------------------\n");

    while (1) {
        long long rtt=0;
        char *raw = get_spotify_current_raw(&rtt);
        if (!raw) {
            printf("\rNo song playing or failed to connect. Retrying...");
            fflush(stdout);
            sleep(2);
            continue;
        }

        char id[128]="", title[256]="", artist[256]="";
        int dur=-1, prog=-1;
        if (!parse_spotify_playback(raw, id, title, artist, &dur, &prog)) {
            free(raw);
            sleep(1);
            continue;
        }
        free(raw);

        if (strcmp(id, last_id) != 0) {
            if (lines) {
                for (int i = 0; i < nlines; i++) free(lines[i].text);
                free(lines);
                lines = NULL;
                nlines = 0;
            }
            strcpy(last_id, id);
            printf("\r\033[K\n"); // Clear line and add newline
            printf("Now Playing: \033[1;34m%s\033[0m — \033[1;36m%s\033[0m\n", title, artist);
            if (!fetch_lrclib_lyrics(artist, title, dur, &lines, &nlines)) {
                printf("No synced lyrics found for this track.\n\n");
                sleep(3);
                continue;
            }
            printf("Synced lyrics found.\n\n");
        }

        if (!lines) {
            sleep(1);
            continue;
        }

        int last_idx = -1;
        while (1) {
            long long rtt2=0;
            char *raw2 = get_spotify_current_raw(&rtt2);
            if (!raw2) {
                struct timespec ts = {0, 200000000};
                nanosleep(&ts, NULL);
                continue;
            }

            char id2[128]="";
            int dur2=-1, prog2=-1;
            parse_spotify_playback(raw2, id2, NULL, NULL, &dur2, &prog2);
            free(raw2);
            if (strcmp(id2, id) != 0) break;

            int adj = prog2 + (int)(rtt2 / 2.0); // Adjust for network latency
            int current_idx = find_line_index(lines, nlines, adj);
            
            if (current_idx != last_idx) {
                display_line(current_idx, lines, nlines);
                last_idx = current_idx;
            }
            
            struct timespec ts = {0, 100000000}; // Sleep 100ms
            nanosleep(&ts, NULL);
        }
    }
    return 0;
}
