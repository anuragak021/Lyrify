### Lyrify - Synced Lyrics for Spotify
Lyrify is a command-line tool that fetches and displays real-time, synchronized lyrics for the currently playing song on Spotify.
It uses the official Spotify API to determine the song and LRCLIB as its source for synced lyrics.

***
### Prerequisites
To build and run Lyrify, you will need a C compiler and several development libraries. Please follow the instructions for your operating system.

**For Windows (using MSYS2/MinGW)
It is highly recommended to use the MSYS2 terminal with the MinGW 64-bit toolchain.
1. Install MSYS2 and open the "MSYS2 MINGW64" terminal.
2. Update the package database:
```
pacman -Syu
```
3. Install the required development tools and libraries:
```
pacman -S --needed base-devel mingw-w64-x86_64-toolchain \
mingw-w64-x86_64-pkg-config \
mingw-w64-x86_64-curl \
mingw-w64-x86_64-jansson \
mingw-w64-x86_64-openssl
```
  
  
**For Linux (Debian/Ubuntu)
1. Open your terminal.
2. Install the required development tools and libraries:

```
sudo apt-get update
sudo apt-get install build-essential libcurl4-openssl-dev libjansson-dev openssl
```
  
***
### Setup Instructions
There are two steps to set up the application.

**Step 1: Configure Your Spotify App**
You need to tell Spotify about your application so it can get permission to see what you're listening to.
1. Go to the Spotify Developer Dashboard and log in.
2. Click "Create App". Give it any name and description.
3. Once created, you will see your Client ID. Copy it.
4. Open the config.h file in this project and paste your Client ID into the CLIENT_ID macro.
```
#define CLIENT_ID "YOUR_CLIENT_ID_HERE" // <-- PASTE IT HERE
```
5. Now, back in the Spotify Dashboard, click "Edit Settings".
6. In the "Redirect URIs" field, add the following URL exactly: http://localhost:8888/callback
7. Click "Save" at the bottom of the form.

  
**Step 2: Compile the Project**
Navigate to the project directory in your terminal (MSYS2 MINGW64 on Windows) and run the make command.
```
make
```
This will create two executable files: lyrify-auth and lyrify (or .exe versions on Windows).

***
### Usage
Using Lyrify is a two-step process the first time.

**Step 1: Authorize the Application (First time only)**
You need to log in to Spotify to grant permission to Lyrify.
1. Run the authentication program:
* On Linux: `./lyrify-auth`
* On Windows: `.\lyrify-auth.exe`
2. Your web browser will open to a Spotify login page. Log in and agree to the permissions.
3. You will be redirected to a "success" page, and the program will create a tokens.json file. This file stores your credentials securely.

**Step 2: Run Lyrify**
Now you can run the main program to see your lyrics!
1. Play a song on Spotify.
2. Run the Lyrify program:
* On Linux: ./lyrify
* On Windows: .\lyrify.exe

Lyrify will now display the synced lyrics for your currently playing song.

***
