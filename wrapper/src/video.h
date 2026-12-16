#pragma once
#include <windows.h>
/* video.c: the game's MCI "AVIVideo" device (the movies of the CD), shown in our picture */
void video_install(HMODULE game, BOOL mute); /* after cdaudio_install: it passes the other devices on */
