// spotify_auth.c
// Handles the Spotify OAuth 2.0 PKCE Authorization Flow.
// This version is now cross-platform for Windows and Linux.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <curl/curl.h>

// --- Platform-Specific Includes ---
#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #include <windows.h>
    // Link with the Winsock library on Windows
    #pragma comment(lib, "ws2_32.lib")
    // Use the Windows-specific underscore-prefixed versions of popen/pclose
    #define popen _popen
    #define pclose _pclose
#else
    #include <sys/types.hh>
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <unistd.h>
#endif

#include "config.h"

struct curl_string {
    char *ptr;
    size_t len;
};

static void init_string(struct curl_string *s) {
    s->len = 0;
    s->ptr = malloc(1);
    if (!s->ptr) {
        fprintf(stderr, "malloc() failed\n");
        exit(EXIT_FAILURE);
    }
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

int generate_code_verifier(char *buffer, size_t buffer_size) {
    char command[256];
    snprintf(command, sizeof(command),
             "openssl rand -base64 96 | tr '/+' '_-' | tr -d '='");
    
    FILE *pipe = popen(command, "r");
    if (!pipe) {
        perror("Could not execute command to generate verifier");
        return 0;
    }

    if (fgets(buffer, buffer_size, pipe) == NULL) {
        fprintf(stderr, "Failed to read verifier from pipe.\n");
        pclose(pipe);
        return 0;
    }
    
    buffer[strcspn(buffer, "\n")] = 0;
    pclose(pipe);
    return 1;
}

int generate_code_challenge(const char *verifier, char *challenge_buffer, size_t buffer_size) {
    char command[512];
    snprintf(command, sizeof(command), 
             "echo -n \"%s\" | openssl dgst -sha256 -binary | openssl base64 -e | tr '/+' '_-' | tr -d '='", verifier);

    FILE *pipe = popen(command, "r");
    if (!pipe) {
        perror("Could not execute openssl dgst command");
        return 0;
    }

    if (fgets(challenge_buffer, buffer_size, pipe) == NULL) {
        fprintf(stderr, "Failed to read challenge from pipe.\n");
        pclose(pipe);
        return 0;
    }
    challenge_buffer[strcspn(challenge_buffer, "\n")] = 0;
    pclose(pipe);
    return 1;
}

void open_browser_for_auth(const char *code_challenge) {
    char auth_url[1024];
    CURL *curl = curl_easy_init();
    char *escaped_scope = curl_easy_escape(curl, SCOPE, 0);
    char *escaped_uri = curl_easy_escape(curl, REDIRECT_URI, 0);

    snprintf(auth_url, sizeof(auth_url),
             "https://accounts.spotify.com/authorize?response_type=code&client_id=%s&scope=%s&redirect_uri=%s&code_challenge_method=S256&code_challenge=%s",
             CLIENT_ID, escaped_scope, escaped_uri, code_challenge);
    
    curl_free(escaped_scope);
    curl_free(escaped_uri);
    curl_easy_cleanup(curl);

    char command[1200];
    #ifdef _WIN32
        snprintf(command, sizeof(command), "start \"\" \"%s\"", auth_url);
    #elif __APPLE__
        snprintf(command, sizeof(command), "open \"%s\"", auth_url);
    #else
        snprintf(command, sizeof(command), "xdg-open \"%s\"", auth_url);
    #endif

    printf("Please log in to Spotify in your browser.\nIf it doesn't open automatically, please visit:\n%s\n", auth_url);
    fflush(stdout);
    system(command);
}

char* wait_for_callback() {
    struct sockaddr_in address;
    int opt = 1;
    char buffer[2048] = {0};
    
    #ifdef _WIN32
        SOCKET server_fd, new_socket;
        int addrlen = sizeof(address);
    #else
        int server_fd, new_socket;
        socklen_t addrlen = sizeof(address);
    #endif

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, (char*)&opt, sizeof(opt));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(PORT);

    if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        perror("bind failed"); return NULL;
    }
    if (listen(server_fd, 3) < 0) {
        perror("listen"); return NULL;
    }
    
    printf("\nWaiting for authentication callback on port %d...\n", PORT);

    new_socket = accept(server_fd, (struct sockaddr *)&address, &addrlen);
    if (new_socket < 0) {
        perror("accept"); return NULL;
    }
    
    const char *response = "HTTP/1.1 200 OK\nContent-Type: text/html\n\n<html><body style='font-family: sans-serif; background-color: #121212; color: white; text-align: center; padding-top: 5em;'><h1>Authentication successful!</h1><p>You can close this window now.</p></body></html>";

    #ifdef _WIN32
        recv(new_socket, buffer, sizeof(buffer) - 1, 0);
        send(new_socket, response, strlen(response), 0);
        closesocket(new_socket);
        closesocket(server_fd);
    #else
        read(new_socket, buffer, sizeof(buffer) - 1);
        write(new_socket, response, strlen(response));
        close(new_socket);
        shutdown(server_fd, SHUT_RDWR);
    #endif

    char *code_start = strstr(buffer, "code=");
    if (code_start) {
        char *code_end = strstr(code_start, " ");
        if (code_end) {
            size_t code_len = code_end - (code_start + 5);
            char *code = malloc(code_len + 1);
            strncpy(code, code_start + 5, code_len);
            code[code_len] = '\0';
            return code;
        }
    }
    return NULL;
}

int exchange_code_for_tokens(const char *code, const char *verifier) {
    CURL *curl = curl_easy_init();
    if(!curl) return 0;

    struct curl_string s;
    init_string(&s);

    char *escaped_uri = curl_easy_escape(curl, REDIRECT_URI, 0);
    char post_fields[1024];
    snprintf(post_fields, sizeof(post_fields), 
             "grant_type=authorization_code&code=%s&redirect_uri=%s&client_id=%s&code_verifier=%s",
             code, escaped_uri, CLIENT_ID, verifier);
    curl_free(escaped_uri);

    curl_easy_setopt(curl, CURLOPT_URL, "https://accounts.spotify.com/api/token");
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_fields);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writefunc);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);

    CURLcode res = curl_easy_perform(curl);
    if(res != CURLE_OK) {
        fprintf(stderr, "curl_easy_perform() failed: %s\n", curl_easy_strerror(res));
        free(s.ptr);
        curl_easy_cleanup(curl);
        return 0;
    }

    FILE *token_file = fopen("tokens.json", "w");
    if (token_file) {
        fprintf(token_file, "%s", s.ptr);
        fclose(token_file);
        printf("Success! Tokens saved to tokens.json\n");
    } else {
        perror("Could not open tokens.json for writing");
    }

    free(s.ptr);
    curl_easy_cleanup(curl);
    return 1;
}

int main() {
    #ifdef _WIN32
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            fprintf(stderr, "WSAStartup failed.\n");
            return 1;
        }
    #endif

    if (strcmp(CLIENT_ID, "YOUR_CLIENT_ID") == 0) {
        fprintf(stderr, "\nERROR: Please set your CLIENT_ID in config.h before running!\n");
        return 1;
    }
    
    char verifier[129];
    char challenge[129];

    printf("Starting Spotify authentication...\n");

    if (!generate_code_verifier(verifier, sizeof(verifier))) return 1;
    if (!generate_code_challenge(verifier, challenge, sizeof(challenge))) return 1;

    open_browser_for_auth(challenge);

    char* auth_code = wait_for_callback();
    if (!auth_code) {
        fprintf(stderr, "Failed to retrieve authorization code.\n");
        return 1;
    }
    
    printf("Authorization code received! Exchanging for tokens...\n");
    
    int success = exchange_code_for_tokens(auth_code, verifier);
    free(auth_code);
    
    if (!success) {
        fprintf(stderr, "Authentication failed.\n");
        return 1;
    }
    
    #ifdef _WIN32
        WSACleanup();
    #endif
    return 0;
}

