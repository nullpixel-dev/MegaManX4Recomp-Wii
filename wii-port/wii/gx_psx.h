// SPDX-License-Identifier: GPL-3.0-only
// The Wii's GX drawing Mega Man X4's picture (wii/gx_psx.cpp)
#pragma once
#include "../machine/psx_scene.h"
// The EFB is the game's two frame buffers, one above the other: 640 x 480, two pixels to each of its 320 across
PsxScene *GxPsxInit(Psx &m);      // set as m.painter; nullptr: no memory
void GxPsxBegin();                // the state its drawing starts from: once, and after anything else has drawn
bool GxPsxMovie(const Psx &m);    // a picture of 24-bit colours (a movie) drawn where it is shown; false: there is none
void GxPsxDrawn();                // all is drawn
