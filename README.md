Lyrify - Synced Lyrics for Spotify in your Terminal

Lyrify is a command-line tool that fetches and displays real-time synchronized lyrics for the currently playing song on Spotify.

It uses the Spotify Web API to get track information and fetches timestamped lyrics from LRCLIB.

Features

Detects the currently playing song on your Spotify account.

Fetches and displays synchronized .lrc format lyrics.

Highlights the current lyric line in sync with the song's progress.

Automatically handles authentication and token refreshes.

Prerequisites

To build and run Lyrify, you will need:

A C compiler (like gcc)

The make build tool

cURL development libraries (libcurl)

Jansson development libraries (libjansson)

OpenSSL command-line tool (for authentication)

On a Debian/Ubuntu system, you can install the dependencies with:

sudo apt-get update
sudo apt-get install build-essential libcurl4-openssl-dev libjansson-dev openssl


Setup & Installation

Step 1: Create a Spotify Developer Application

You must have a Spotify application to use its API. This is a one-time setup.

Go to the Spotify Developer Dashboard and log in.

Click CREATE APP.

Give your app any name (e.g., "Lyrify Terminal") and description.

After creating it, you will see your Client ID. Copy this value.

Now, click EDIT SETTINGS. In the "Redirect URIs" section, add this exact URL: http://localhost:8888/callback

Click SAVE at the bottom.

Step 2: Configure and Compile the Project

Open the config.h file in a text editor.

Paste the Client ID you copied from the Spotify Dashboard into the CLIENT_ID macro.

#define CLIENT_ID "YOUR_CLIENT_ID_HERE" 


Save the config.h file.

Open your terminal in the project directory and run make:

make


This will compile two programs: lyrify-auth and lyrify.

How to Use

Step 1: First-Time Authentication

Before you can see any lyrics, you need to authorize the application with your Spotify account.

Run the authentication program:

./lyrify-auth


Your web browser will open automatically to a Spotify login and authorization page.

Log in and click AGREE.

Your browser will be redirected to a localhost page showing "Authentication successful!". You can close the browser tab.

The terminal will confirm that your tokens have been saved to a tokens.json file.

You only need to do this once. The application will handle refreshing your session automatically in the future.

Step 2: Run Lyrify

Now you're ready to see the lyrics!

Play a song on any of your Spotify devices (desktop, phone, etc.).

Run the main Lyrify application:

./lyrify


The terminal will display the currently playing song and show the lyrics, highlighting the current line in real-time.

To stop the program, press Ctrl+C.

Cleaning Up

To remove the compiled programs and the tokens.json file, you can run:

make clean
