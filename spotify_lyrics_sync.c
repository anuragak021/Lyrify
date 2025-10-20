// spotify_lyrics_sync.c (Lyrify Main Application)
#define _POSIX_C_SOURCE 200809L

#ifdef _WIN32
    #define _WIN32_WINNT 0x0600
    #include <windows.h>
    // Define strdup for MSVC compatibility, although MinGW provides it
    #ifndef strdup
        #define strdup _strdup
    #endif
    // Define the POSIX sleep function in terms of the Windows Sleep function
    #define sleep(seconds) Sleep((seconds) * 1000)
#else
    #include <unistd.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <curl/curl.h>
#include <jansson.h>
#include <math.h>

#include "spotify_token_manager.h"

// Define ANSI color codes for output highlighting
#define ANSI_COLOR_RESET   "\x1b[0m"
#define ANSI_COLOR_YELLOW  "\x1b[33m"
#define ANSI_COLOR_CYAN    "\x1b[36m"
#define ANSI_COLOR_GREEN   "\x1b[92m"
#define ANSI_COLOR_GRAY    "\x1b[90m"

// Structure to hold a single line of LRC lyrics
typedef struct {
    int start_ms;
    char *text;
} lyric_line_t;

// Structure for libcurl to write response into a string
struct curl_string {
    char *ptr;
    size_t len;
};

#ifdef _WIN32
// Function to enable ANSI escape codes in the Windows 10+ console
void enable_ansi_colors() {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == INVALID_HANDLE_VALUE) return;
    DWORD dwMode = 0;
    if (!GetConsoleMode(hOut, &dwMode)) return;
    dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    SetConsoleMode(hOut, dwMode);
}
#endif

// Initialize a curl_string
static void init_string(struct curl_string *s) {
    s->len = 0;
    s->ptr = malloc(1);
    s->ptr[0] = '\0';
}

// Callback function for libcurl to write data into our struct
static size_t writefunc(void *ptr, size_t size, size_t nmemb, void *userdata) {
    struct curl_string *s = (struct curl_string*)userdata;
    size_t add = size * nmemb;
    char* new_ptr = realloc(s->ptr, s->len + add + 1);
    if (new_ptr == NULL) {
        fprintf(stderr, "realloc() failed\n");
        return 0;
    }
    s->ptr = new_ptr;
    memcpy(s->ptr + s->len, ptr, add);
    s->len += add;
    s->ptr[s->len] = '\0';
    return add;
}

// Gets the current playback state from Spotify
char* get_spotify_current_raw(long long *rtt_ms) {
    CURL *curl;
    CURLcode res;
    char *access_token = get_access_token();
    if (!access_token) return NULL;

    struct curl_string s;
    init_string(&s);

    curl = curl_easy_init();
    if (curl) {
        struct curl_slist *headers = NULL;
        char auth_header[256];
        snprintf(auth_header, sizeof(auth_header), "Authorization: Bearer %s", access_token);
        headers = curl_slist_append(headers, auth_header);

        curl_easy_setopt(curl, CURLOPT_URL, "https://api.spotify.com/v1/me/player/currently-playing");
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writefunc);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);

        clock_t start = clock();
        res = curl_easy_perform(curl);
        clock_t end = clock();
        *rtt_ms = (long long)((double)(end - start) / CLOCKS_PER_SEC * 1000);
        
        if (res != CURLE_OK) {
            fprintf(stderr, "curl_easy_perform() failed: %s\n", curl_easy_strerror(res));
            free(s.ptr);
            s.ptr = NULL;
        }

        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
    }
    free(access_token);
    return s.ptr;
}

// Parses the JSON response from Spotify
int parse_spotify_playback(const char *raw, char *id, char *title, char *artist, int *duration_ms, int *progress_ms) {
    json_error_t error;
    json_t *root = json_loads(raw, 0, &error);
    if (!root) return 0;

    int is_playing = 0;
    json_t *is_playing_json = json_object_get(root, "is_playing");
    if (json_is_boolean(is_playing_json) && json_is_true(is_playing_json)) {
        is_playing = 1;
    }

    if (!is_playing) {
        json_decref(root);
        return 0;
    }

    json_t *item = json_object_get(root, "item");
    if (!item || !json_is_object(item)) {
        json_decref(root);
        return 0;
    }

    // Extract data...
    json_t *id_json = json_object_get(item, "id");
    if (id && json_is_string(id_json)) strncpy(id, json_string_value(id_json), 127);

    json_t *name_json = json_object_get(item, "name");
    if (title && json_is_string(name_json)) strncpy(title, json_string_value(name_json), 255);

    json_t *artists_arr = json_object_get(item, "artists");
    if (artist && json_is_array(artists_arr) && json_array_size(artists_arr) > 0) {
        json_t *first_artist = json_array_get(artists_arr, 0);
        json_t *artist_name_json = json_object_get(first_artist, "name");
        if (json_is_string(artist_name_json)) strncpy(artist, json_string_value(artist_name_json), 255);
    }

    json_t *dur_json = json_object_get(item, "duration_ms");
    if (duration_ms && json_is_integer(dur_json)) *duration_ms = (int)json_integer_value(dur_json);

    json_t *prog_json = json_object_get(root, "progress_ms");
    if (progress_ms && json_is_integer(prog_json)) *progress_ms = (int)json_integer_value(prog_json);

    json_decref(root);
    return 1;
}

// Helper to compare lyric lines for sorting
static int cmp_lines(const void *a, const void *b) {
    return ((lyric_line_t*)a)->start_ms - ((lyric_line_t*)b)->start_ms;
}

// Fetch and parse lyrics from LRCLIB
int fetch_lrclib_lyrics(const char *artist, const char *title, int duration_s, lyric_line_t **lines, int *nlines) {
    CURL *curl = curl_easy_init();
    if (!curl) return 0;

    char url[1024];
    char *artist_esc = curl_easy_escape(curl, artist, 0);
    char *title_esc = curl_easy_escape(curl, title, 0);
    snprintf(url, sizeof(url), "https://lrclib.net/api/get?artist_name=%s&track_name=%s&album_name=&duration=%d", artist_esc, title_esc, duration_s);
    curl_free(artist_esc);
    curl_free(title_esc);

    struct curl_string s;
    init_string(&s);

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writefunc);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);
    curl_easy_perform(curl);
    curl_easy_cleanup(curl);

    if (s.len == 0) { free(s.ptr); return 0; }

    json_error_t error;
    json_t *root = json_loads(s.ptr, 0, &error);
    free(s.ptr);
    if (!root) return 0;

    json_t *synced_lyrics_json = json_object_get(root, "syncedLyrics");
    if (!json_is_string(synced_lyrics_json)) {
        json_decref(root);
        return 0;
    }

    const char *lrc_text = json_string_value(synced_lyrics_json);
    char *lrc_copy = strdup(lrc_text);
    char *line = strtok(lrc_copy, "\n");
    int count = 0;

    while (line) {
        if (line[0] == '[' && isdigit(line[1])) count++;
        line = strtok(NULL, "\n");
    }
    free(lrc_copy);

    if (count == 0) { json_decref(root); return 0; }

    *lines = malloc(sizeof(lyric_line_t) * count);
    *nlines = 0;
    
    lrc_copy = strdup(lrc_text);
    line = strtok(lrc_copy, "\n");
    
    while(line) {
        int m, ss, cs;
        if (sscanf(line, "[%d:%d.%d]", &m, &ss, &cs) == 3) {
            char *text_start = strchr(line, ']');
            if (text_start && text_start[1] != '\0') {
                (*lines)[*nlines].start_ms = m * 60000 + ss * 1000 + cs * 10;
                (*lines)[*nlines].text = strdup(text_start + 2); // Skip "] "
                (*nlines)++;
            }
        }
        line = strtok(NULL, "\n");
    }
    free(lrc_copy);
    json_decref(root);
    
    qsort(*lines, *nlines, sizeof(lyric_line_t), cmp_lines);
    
    return *nlines > 0;
}


// Main application loop
int main(void) {
#ifdef _WIN32
    enable_ansi_colors();
#endif

    lyric_line_t *lines = NULL;
    int nlines = 0;
    char last_id[128] = "";

    while (1) {
        long long rtt1 = 0;
        char *raw1 = get_spotify_current_raw(&rtt1);
        if (!raw1) {
            printf("Could not get Spotify status. Is Spotify running? Retrying...\n");
            sleep(5);
            continue;
        }

        char id[128] = "", title[256] = "", artist[256] = "";
        int dur = -1, prog = -1;

        if (!parse_spotify_playback(raw1, id, title, artist, &dur, &prog)) {
            printf(ANSI_COLOR_GRAY "No song is currently playing on Spotify..." ANSI_COLOR_RESET "\r");
            fflush(stdout);
            free(raw1);
            sleep(3);
            continue;
        }
        free(raw1);

        if (strcmp(id, last_id) != 0) {
            if (lines) {
                for (int i = 0; i < nlines; i++) free(lines[i].text);
                free(lines);
                lines = NULL;
            }
            strcpy(last_id, id);
            printf("\033[2J\033[H"); // Clear screen
            printf(ANSI_COLOR_YELLOW "Now Playing: %s — %s\n\n" ANSI_COLOR_RESET, title, artist);
            
            if (!fetch_lrclib_lyrics(artist, title, dur / 1000, &lines, &nlines)) {
                printf(ANSI_COLOR_GRAY "No synced lyrics found for this track.\n" ANSI_COLOR_RESET);
                sleep(5);
                continue;
            }
        }

        if (!lines) { sleep(2); continue; }

        int current_line_idx = -1;
        for (int i = 0; i < nlines; i++) {
            if (prog >= lines[i].start_ms) {
                current_line_idx = i;
            } else {
                break;
            }
        }

        printf("\r\033[K"); // Clear current line
        
        // Print previous, current, and next lines
        if (current_line_idx > 0) {
             printf(ANSI_COLOR_GRAY "%s\n" ANSI_COLOR_RESET, lines[current_line_idx - 1].text);
        }
        
        if (current_line_idx != -1) {
             printf(ANSI_COLOR_CYAN "▶ %s\n" ANSI_COLOR_RESET, lines[current_line_idx].text);
        }

        if (current_line_idx + 1 < nlines) {
            printf(ANSI_COLOR_GRAY "%s\n" ANSI_COLOR_RESET, lines[current_line_idx + 1].text);
        }

        // Move cursor back up to overwrite
        int lines_printed = (current_line_idx > 0) + (current_line_idx != -1) + (current_line_idx + 1 < nlines);
        printf("\033[%dA", lines_printed);

        fflush(stdout);
        struct timespec ts = {0, 200000000}; // 200ms
        nanosleep(&ts, NULL);
    }

    if (lines) {
        for (int i = 0; i < nlines; i++) free(lines[i].text);
        free(lines);
    }
    return 0;
}

