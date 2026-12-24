/*
 * The Direct3D 9 part of graphics.c
 *
 * usage: windows.exe KIND [seconds]    opens the window, prints its measures and messages, ends after the seconds or on close
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 3 of the License, or (at your option) any later version.
 *
 * An attribution must be kept, under section 7(b) of the GNU General
 * Public License 3 (see NOTICE in wine-pogue): "Based on wine-pogue by
 * Geoff Woollams, https://github.com/geoffwoollams/wine-pogue"
 */

#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <d3d9.h>

static IDirect3DDevice9 *device;

void init_d3d9( HWND hwnd, int width, int height, BOOL exclusive )
{
    IDirect3D9 *(WINAPI *create)( UINT ) = (void *)GetProcAddress( LoadLibraryA( "d3d9.dll" ), "Direct3DCreate9" );
    D3DPRESENT_PARAMETERS pp = { width, height, D3DFMT_X8R8G8B8, 1, D3DMULTISAMPLE_NONE, 0, D3DSWAPEFFECT_DISCARD, hwnd, !exclusive };
    HRESULT hr;

    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    hr = IDirect3D9_CreateDevice( create( D3D_SDK_VERSION ), 0, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &device );
    if (FAILED(hr))
    {
        printf( "failed: CreateDevice %08lx\n", (long)hr );
        exit( 1 );
    }
}

void draw_d3d9( DWORD color )
{
    IDirect3DDevice9_Clear( device, 0, NULL, D3DCLEAR_TARGET, color, 1.0f, 0 );
    IDirect3DDevice9_Present( device, NULL, NULL, 0, NULL );
}
