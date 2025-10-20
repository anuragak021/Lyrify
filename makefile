# Makefile for the Lyrify Project

# Compiler and flags
CC = gcc
# Enable all warnings, use GNU11 standard, and include POSIX source
CFLAGS = -Wall -Wextra -std=gnu11 -D_POSIX_C_SOURCE=200809L
# Linker flags for libraries
LDFLAGS = -lcurl -ljansson -lm

# --- Source Files ---
# Group source files needed for each target
AUTH_SOURCES = spotify_auth.c
TOKEN_MANAGER_SOURCES = spotify_token_manager.c
LYRIFY_SOURCES = spotify_lyrics_sync.c $(TOKEN_MANAGER_SOURCES)

# --- Object Files ---
# Convert source file lists to object file lists
AUTH_OBJS = $(AUTH_SOURCES:.c=.o)
LYRIFY_OBJS = $(LYRIFY_SOURCES:.c=.o)

# --- Executable Names ---
TARGET_AUTH = lyrify-auth
TARGET_LYRIFY = lyrify

# Default target, executed when you just run `make`
all: $(TARGET_LYRIFY) $(TARGET_AUTH)

# --- Build Rules ---

# Rule to build the main Lyrify application
$(TARGET_LYRIFY): $(LYRIFY_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

# Rule to build the authentication helper
$(TARGET_AUTH): $(AUTH_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

# Generic rule to compile .c files into .o files
%.o: %.c config.h spotify_token_manager.h
	$(CC) $(CFLAGS) -c $< -o $@

# --- Cleanup ---

# Clean up build artifacts and user data
clean:
	rm -f $(TARGET_LYRIFY) $(TARGET_AUTH) *.o tokens.json

# Phony targets don't represent actual files
.PHONY: all clean

