// spotify_auth.c
// Handles the Spotify OAuth 2.0 PKCE Authorization Flow.
// Compile with: `make lyrify-auth`

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <curl/curl.h>

#include "config.h"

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

// Generates a URL-safe random string for the code verifier
int generate_code_verifier(char *buffer, size_t buffer_size) {
    FILE *fp = fopen("/dev/urandom", "r");
    if (!fp) {
        perror("Could not open /dev/urandom");
        return 0;
    }
    // Read 96 bytes to ensure the base64 output is long enough
    unsigned char random_bytes[96];
    if (fread(random_bytes, 1, sizeof(random_bytes), fp) != sizeof(random_bytes)) {
        fprintf(stderr, "Could not read enough random bytes.\n");
        fclose(fp);
        return 0;
    }
    fclose(fp);

    // Use openssl for robust base64 encoding
    char command[512];
    snprintf(command, sizeof(command), "openssl base64 -e | tr '/+' '_-' | tr -d '='");
    
    FILE *pipe = popen(command, "w+");
    if (!pipe) {
        perror("Could not execute openssl base64 command");
        return 0;
    }
    fwrite(random_bytes, 1, sizeof(random_bytes), pipe);
    pclose(pipe); // Close write pipe to signal EOF

    pipe = popen(command, "r"); // Reopen for reading
     if (!pipe) {
        perror("Could not execute openssl base64 command for reading");
        return 0;
    }

    if (fgets(buffer, buffer_size, pipe) == NULL) {
        fprintf(stderr, "Failed to read base64 output from pipe.\n");
        pclose(pipe);
        return 0;
    }
    buffer[strcspn(buffer, "\n")] = 0; // Remove newline
    pclose(pipe);

    return 1;
}

// Generates the code challenge from the verifier
int generate_code_challenge(const char *verifier, char *challenge_buffer, size_t buffer_size) {
    char command[512];
    snprintf(command, sizeof(command), 
             "echo -n '%s' | openssl dgst -sha256 -binary | openssl base64 -e | tr '/+' '_-' | tr -d '='", verifier);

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

// Opens the user's browser to the Spotify authorization URL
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
    #if defined(__APPLE__)
        snprintf(command, sizeof(command), "open \"%s\"", auth_url);
    #else
        snprintf(command, sizeof(command), "xdg-open \"%s\"", auth_url);
    #endif

    printf("Please log in to Spotify in your browser.\nIf it doesn't open automatically, please visit:\n%s\n", auth_url);
    fflush(stdout);
    system(command);
}

// Starts a simple server to listen for the callback
char* wait_for_callback() {
    int server_fd, new_socket;
    struct sockaddr_in address;
    int opt = 1;
    socklen_t addrlen = sizeof(address);
    char buffer[2048] = {0};

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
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

    read(new_socket, buffer, sizeof(buffer) - 1);
    
    const char *response = "HTTP/1.1 200 OK\nContent-Type: text/html\n\n<html><body style='font-family: sans-serif; background-color: #121212; color: white; text-align: center; padding-top: 5em;'><h1>Authentication successful!</h1><p>You can close this window now.</p></body></html>";
    write(new_socket, response, strlen(response));
    
    close(new_socket);
    shutdown(server_fd, SHUT_RDWR);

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

// Exchange the authorization code for an access token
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

    return 0;
}

