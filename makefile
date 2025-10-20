# Makefile for the Lyrify Project
# This version uses pkg-config for robust library detection on all platforms.

# Compiler
CC = gcc

# --- Use pkg-config to automatically find library flags ---
# This is the most reliable way to find headers (-I) and libs (-L, -l)
PKG_CONFIG_CFLAGS = $(shell pkg-config --cflags libcurl jansson)
PKG_CONFIG_LIBS = $(shell pkg-config --libs libcurl jansson)

# C flags: -Wall (all warnings), -Wextra (more warnings), -std=gnu11 (C standard)
# We add the flags from pkg-config here.
CFLAGS = -Wall -Wextra -std=gnu11 $(PKG_CONFIG_CFLAGS)

# --- OS-Specific Settings ---
ifeq ($(OS),Windows_NT)
    # On Windows, add the Winsock library for networking
    # and set executable names to .exe
    LDFLAGS = $(PKG_CONFIG_LIBS) -lws2_32
    TARGET_AUTH = lyrify-auth.exe
    TARGET_LYRIFY = lyrify.exe
    CLEAN_CMD = del /Q /F *.exe *.o tokens.json 2>nul
else
    # On Linux/macOS, add the math library
    LDFLAGS = $(PKG_CONFIG_LIBS) -lm
    TARGET_AUTH = lyrify-auth
    TARGET_LYRIFY = lyrify
    CLEAN_CMD = rm -f
endif


# --- Source & Object Files ---
AUTH_SOURCES = spotify_auth.c
TOKEN_MANAGER_SOURCES = spotify_token_manager.c
LYRIFY_SOURCES = spotify_lyrics_sync.c $(TOKEN_MANAGER_SOURCES)

AUTH_OBJS = $(AUTH_SOURCES:.c=.o)
LYRIFY_OBJS = $(LYRIFY_SOURCES:.c=.o)

# Default target, executed when you just run `make`
all: $(TARGET_LYRIFY) $(TARGET_AUTH)

# --- Build Rules ---

$(TARGET_LYRIFY): $(LYRIFY_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TARGET_AUTH): $(AUTH_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

%.o: %.c config.h spotify_token_manager.h
	$(CC) $(CFLAGS) -c $< -o $@

# --- Cleanup ---

clean:
	$(CLEAN_CMD) $(TARGET_LYRIFY) $(TARGET_AUTH) *.o tokens.json

# Phony targets don't represent actual files
.PHONY: all clean

