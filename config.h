// config.h
#ifndef CONFIG_H
#define CONFIG_H

// 1. Paste your Spotify Application Client ID here.
//    You can get this from your Spotify Developer Dashboard:
//    https://developer.spotify.com/dashboard
#define CLIENT_ID "YOUR_CLIENT_ID" // <-- IMPORTANT: REPLACE THIS

// 2. This is the Redirect URI you must add to your Spotify App settings.
//    It must be exactly: http://localhost:8888/callback
#define REDIRECT_URI "http://localhost:8888/callback"
#define PORT 8888

// 3. Define the permissions your app needs.
//    "user-read-playback-state" is for getting the current song.
#define SCOPE "user-read-playback-state"

#endif // CONFIG_H

