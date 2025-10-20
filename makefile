# Makefile for the Lyrify Project
#
# This is a simplified, manual version for Windows/MSYS2 that does NOT use pkg-config.
# It specifies library paths directly to bypass environment issues.

# Compiler
CC = gcc

# --- Manual Flags for MSYS2/MinGW ---
# We specify the standard MSYS2 paths directly.
# CFLAGS: -I tells the compiler where to find header files (.h)
# LDFLAGS: -L tells the linker where to find library files (.a, .so)
#          -l tells the linker which libraries to link (lcurl -> libcurl.a)
CFLAGS = -Wall -Wextra -std=gnu11 -I/mingw64/include
LDFLAGS = -L/mingw64/lib -lcurl -ljansson -lws2_32

# --- Executable Names ---
# On Windows, executables should end in .exe
TARGET_AUTH = lyrify-auth.exe
TARGET_LYRIFY = lyrify.exe

# Use rm -f for cleaning, which works in the MSYS2 shell
CLEAN_CMD = rm -f


# --- Source & Object Files ---
AUTH_SOURCES = spotify_auth.c
TOKEN_MANAGER_SOURCES = spotify_token_manager.c
LYRIFY_SOURCES = spotify_lyrics_sync.c $(TOKEN_MANAGER_SOURCES)

AUTH_OBJS = $(AUTH_SOURCES:.c=.o)
LYRIFY_OBJS = $(LYRIFY_SOURCES:.c=.o)

# Default target, executed when you just run `make`
all: $(TARGET_LYRIFY) $(TARGET_AUTH)

# --- Build Rules ---

# Rule to link the final lyrify executable
$(TARGET_LYRIFY): $(LYRIFY_OBJS)
	$(CC) $^ -o $@ $(LDFLAGS)

# Rule to link the final lyrify-auth executable
$(TARGET_AUTH): $(AUTH_OBJS)
	$(CC) $^ -o $@ $(LDFLAGS)

# Rule to compile any .c file into a .o object file
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# --- Cleanup ---

clean:
	$(CLEAN_CMD) $(TARGET_LYRIFY) $(TARGET_AUTH) *.o tokens.json

# Phony targets don't represent actual files
.PHONY: all clean

