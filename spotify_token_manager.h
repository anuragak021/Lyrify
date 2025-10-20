// spotify_token_manager.h
#ifndef TOKEN_MANAGER_H
#define TOKEN_MANAGER_H

// Gets the current valid access token.
// Reads from tokens.json and handles refreshing if necessary.
// Returns a dynamically allocated string with the token, or NULL on failure.
// The caller is responsible for freeing the returned string.
char* get_access_token();

#endif // TOKEN_MANAGER_H
