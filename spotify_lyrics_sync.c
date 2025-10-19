// spotify_lyrics_sync.c
// Displays synced lyrics from LRCLIB based on Spotify's currently playing song.
// Build with:
//   gcc -D_POSIX_C_SOURCE=200809L -std=gnu11 spotify_lyrics_sync.c -o spotify_lyrics_sync -lcurl -ljansson -lm

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <curl/curl.h>
#include <jansson.h>
#include <math.h>
#include "config.h" // contains #define ACCESS_TOKEN "YOUR_ACCESS_TOKEN"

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
    memcpy(s->ptr + s->len, ptr, add);
    s->len += add;
    s->ptr[s->len] = '\0';
    return add;
}

//--------------------- TIME HELPERS ---------------------
static long long time_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

//--------------------- COMPARATOR ---------------------
static int cmp_lines_portable(const void *a, const void *b) {
    const lyric_line_t *A = a;
    const lyric_line_t *B = b;
    return (A->start_ms - B->start_ms);
}

//--------------------- SPOTIFY FETCH ---------------------
static char *get_spotify_current_raw(long long *out_rtt_ms) {
    CURL *curl = curl_easy_init();
    if (!curl) return NULL;

    struct curl_string s;
    init_string(&s);
    struct curl_slist *headers = NULL;
    char auth[512];
    snprintf(auth, sizeof(auth), "Authorization: Bearer %s", ACCESS_TOKEN);
    headers = curl_slist_append(headers, auth);

    curl_easy_setopt(curl, CURLOPT_URL, "https://api.spotify.com/v1/me/player/currently-playing");
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writefunc);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);

    long long t0 = time_now_ms();
    CURLcode res = curl_easy_perform(curl);
    long long t1 = time_now_ms();
    *out_rtt_ms = t1 - t0;

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        free(s.ptr);
        return NULL;
    }
    return s.ptr;
}

//--------------------- PARSE SPOTIFY JSON ---------------------
// safe parse_spotify_playback: only writes to output buffers if they are non-NULL
static int parse_spotify_playback(const char *json_text, char *out_track_id,
                                  char *out_title, char *out_artist,
                                  int *out_duration_ms, int *out_progress_ms) {
    if (!json_text) return 0;
    json_error_t err;
    json_t *root = json_loads(json_text, 0, &err);
    if (!root) return 0;

    // Initialize outputs conservatively
    if (out_track_id && out_track_id[0]) out_track_id[0] = '\0';
    if (out_title && out_title[0]) out_title[0] = '\0';
    if (out_artist && out_artist[0]) out_artist[0] = '\0';
    if (out_duration_ms) *out_duration_ms = -1;
    if (out_progress_ms) *out_progress_ms = -1;

    json_t *item = json_object_get(root, "item");
    if (!item) { json_decref(root); return 0; }

    json_t *tid = json_object_get(item, "id");
    json_t *tname = json_object_get(item, "name");
    json_t *artists = json_object_get(item, "artists");
    json_t *dms = json_object_get(item, "duration_ms");
    json_t *pms = json_object_get(root, "progress_ms");

    if (tid && json_is_string(tid) && out_track_id) {
        strncpy(out_track_id, json_string_value(tid), 127);
        out_track_id[127] = '\0';
    }
    if (tname && json_is_string(tname) && out_title) {
        strncpy(out_title, json_string_value(tname), 255);
        out_title[255] = '\0';
    }
    if (artists && json_is_array(artists) && out_artist) {
        json_t *a0 = json_array_get(artists, 0);
        json_t *an = json_object_get(a0, "name");
        if (an && json_is_string(an)) {
            strncpy(out_artist, json_string_value(an), 255);
            out_artist[255] = '\0';
        }
    }
    if (dms && json_is_integer(dms) && out_duration_ms) *out_duration_ms = (int)json_integer_value(dms);
    if (pms && json_is_integer(pms) && out_progress_ms) *out_progress_ms = (int)json_integer_value(pms);

    json_decref(root);
    return 1;
}

//--------------------- LRC TIME PARSER ---------------------
static int parse_lrc_time_ms(const char *ts) {
    int mm=0, ss=0, frac=0;
    int n = sscanf(ts, "%d:%d.%d", &mm, &ss, &frac);
    if (n < 2) return -1;
    int ms = (mm * 60 + ss) * 1000;
    if (n == 3) {
        if (frac < 10) ms += frac * 100;
        else if (frac < 100) ms += frac * 10;
        else ms += frac;
    }
    return ms;
}

//--------------------- LRC PARSER ---------------------
static void parse_lrc_to_lines(char *text, lyric_line_t **out, int *out_n) {
    *out = NULL; *out_n = 0;
    int cap = 128;
    lyric_line_t *arr = calloc(cap, sizeof(lyric_line_t));
    int idx = 0;
    char *line = strtok(text, "\n");
    while (line) {
        int t = -1;
        if (line[0] == '[') {
            char *end = strchr(line, ']');
            if (end) {
                *end = '\0';
                t = parse_lrc_time_ms(line+1);
                line = end + 1;
            }
        }
        if (t >= 0 && *line) {
            if (idx >= cap) {
                cap *= 2;
                arr = realloc(arr, cap * sizeof(lyric_line_t));
            }
            arr[idx].start_ms = t;
            arr[idx].text = strdup(line);
            idx++;
        }
        line = strtok(NULL, "\n");
    }
    qsort(arr, idx, sizeof(lyric_line_t), cmp_lines_portable);
    *out = arr;
    *out_n = idx;
}

//--------------------- LRCLIB FETCH ---------------------
static int fetch_lrclib_lyrics(const char *artist, const char *title, int duration_ms,
                               lyric_line_t **out, int *out_n) {
    CURL *curl = curl_easy_init();
    if (!curl) return 0;
    struct curl_string s; init_string(&s);
    struct curl_slist *headers = NULL;
    headers = curl_slist_append(headers, "User-Agent: spotify-lyrics-sync/1.0");

    char *ea = curl_easy_escape(curl, artist, 0);
    char *et = curl_easy_escape(curl, title, 0);
    int dur = duration_ms / 1000;
    char url[512];
    snprintf(url, sizeof(url),
             "https://lrclib.net/api/get?artist_name=%s&track_name=%s&duration=%d",
             ea, et, dur);
    curl_free(ea); curl_free(et);

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writefunc);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);
    curl_easy_perform(curl);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    json_error_t err;
    json_t *root = json_loads(s.ptr, 0, &err);
    free(s.ptr);
    if (!root) return 0;

    json_t *synced = json_object_get(root, "syncedLyrics");
    int ok = 0;
    if (synced && json_is_string(synced)) {
        char *copy = strdup(json_string_value(synced));
        parse_lrc_to_lines(copy, out, out_n);
        free(copy);
        ok = (*out_n > 0);
    }
    json_decref(root);
    return ok;
}

//--------------------- FIND CURRENT LINE ---------------------
static int find_line_index(lyric_line_t *arr, int n, int ms) {
    int i;
    for (i = n - 1; i >= 0; i--) if (arr[i].start_ms <= ms) return i;
    return 0;
}

//--------------------- DISPLAY ---------------------
static void display_line(lyric_line_t *arr, int n, int idx) {
    printf("\033[H\033[J"); // clear screen
    for (int i = (idx > 2 ? idx - 2 : 0); i < n && i < idx + 3; i++) {
        if (i == idx) printf("\033[1;32m%s\033[0m\n", arr[i].text);
        else printf("%s\n", arr[i].text);
    }
    fflush(stdout);
}

//--------------------- MAIN ---------------------
int main() {
    printf("Spotify Lyrics Sync using LRCLIB\n");
    curl_global_init(CURL_GLOBAL_DEFAULT);

    char last_id[128] = "";
    lyric_line_t *lines = NULL;
    int nlines = 0;

    while (1) {
        long long rtt = 0;
        char *raw = get_spotify_current_raw(&rtt);
        if (!raw) { sleep(2); continue; }

        char id[128]="", title[256]="", artist[256]="";
        int dur=-1, prog=-1;
        if (!parse_spotify_playback(raw, id, title, artist, &dur, &prog)) {
            free(raw); sleep(1); continue;
        }
        free(raw);

        if (strcmp(id, last_id) != 0) {
            if (lines) { for (int i=0;i<nlines;i++) free(lines[i].text); free(lines); }
            lines=NULL; nlines=0;
            strcpy(last_id, id);
            printf("\nNow Playing: %s — %s\n", title, artist);
            if (!fetch_lrclib_lyrics(artist, title, dur, &lines, &nlines)) {
                printf("No synced lyrics found.\n");
                sleep(3);
                continue;
            }
            printf("Fetched %d lyric lines.\n", nlines);
        }

        if (!lines) { sleep(1); continue; }

        int last_idx = -1;
        while (1) {
            long long rtt2=0;
            char *raw2 = get_spotify_current_raw(&rtt2);
            if (!raw2) { struct timespec ts={0,200000000}; nanosleep(&ts,NULL); continue; }

            char id2[128]=""; int dur2=-1, prog2=-1;
            parse_spotify_playback(raw2, id2, NULL, NULL, &dur2, &prog2);
            free(raw2);
            if (strcmp(id2, id) != 0) break;

            int adj = prog2 + (int)(rtt2/2);
            int idx = find_line_index(lines, nlines, adj);
            if (idx != last_idx) {
                last_idx = idx;
                display_line(lines, nlines, idx);
            }
            struct timespec ts={0,100000000};
            nanosleep(&ts,NULL);
        }
    }

    curl_global_cleanup();
    return 0;
}

