#pragma once

#include "DllAsmHacks.hpp"


namespace DllHacks
{

extern void *windowHandle;

// mystic-eyes: true when the D3D9 overlay hook was installed under Wine (MYSTIC_WINE_D3D=1, needs DXVK)
extern bool wineD3DHooked;

// Hacks to apply before entry into the main game loop
void initializePreLoad();

// Hacks to apply after entry into the main game loop
void initializePostLoad();

// Disable all hacks
void deinitialize();

}
