/*
 * Windows of every kind the title bar has to tell apart, and what a program sees of them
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

#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <stdio.h>
#include <string.h>

static const char *kind;
static HWND main_hwnd, popup_hwnd;
static BOOL fullscreen;
static int scrolled, clicks;

static void measures( const char *when, HWND hwnd )
{
    TITLEBARINFO bar = { sizeof(bar) };
    RECT window, client;
    POINT origin = { 0, 0 };

    GetWindowRect( hwnd, &window );
    GetClientRect( hwnd, &client );
    ClientToScreen( hwnd, &origin );
    GetTitleBarInfo( hwnd, &bar );
    printf( "%s: window %ldx%ld client %ldx%ld offset %ld,%ld style %08lx %08lx title %ldx%ld zoomed %d\n", when,
            window.right - window.left, window.bottom - window.top, client.right, client.bottom,
            origin.x - window.left, origin.y - window.top, GetWindowLongA( hwnd, GWL_STYLE ),
            GetWindowLongA( hwnd, GWL_EXSTYLE ), bar.rcTitleBar.right - bar.rcTitleBar.left,
            bar.rcTitleBar.bottom - bar.rcTitleBar.top, IsZoomed( hwnd ) );
    fflush( stdout );
}

static void borderless( HWND hwnd, BOOL on )
{
    static RECT before;
    MONITORINFO info = { sizeof(info) };

    if (on)
    {
        GetWindowRect( hwnd, &before );
        GetMonitorInfoA( MonitorFromWindow( hwnd, MONITOR_DEFAULTTOPRIMARY ), &info );
        SetWindowLongA( hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE );
        SetWindowPos( hwnd, HWND_TOP, info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right - info.rcMonitor.left,
                      info.rcMonitor.bottom - info.rcMonitor.top, SWP_FRAMECHANGED );
    }
    else
    {
        SetWindowLongA( hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE );
        SetWindowPos( hwnd, 0, before.left, before.top, before.right - before.left, before.bottom - before.top, SWP_FRAMECHANGED );
    }
    measures( on ? "borderless" : "windowed", hwnd );
}

static LRESULT CALLBACK proc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    switch (msg)
    {
    case WM_NCCALCSIZE:
        if (!strcmp( kind, "own" ) && wparam) return 0;   /* the caption is ours, as Electron's */
        break;
    case WM_NCHITTEST:
        if (!strcmp( kind, "own" ))
        {
            POINT pt = { (short)LOWORD(lparam), (short)HIWORD(lparam) };
            ScreenToClient( hwnd, &pt );
            return pt.y < 40 ? HTCAPTION : HTCLIENT;
        }
        break;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        RECT rect;
        HBRUSH brush = CreateSolidBrush( RGB(40, 90, 160) ), edge = CreateSolidBrush( RGB(255, 220, 0) );
        HDC hdc = BeginPaint( hwnd, &ps );

        GetClientRect( hwnd, &rect );
        FillRect( hdc, &rect, brush );
        FrameRect( hdc, &rect, edge );   /* every edge pixel of the client area is to be seen */
        if (scrolled)
        {
            rect.bottom = (rect.top = scrolled * 4 % max( rect.bottom, 1 )) + 40;
            FillRect( hdc, &rect, edge );
        }
        SetBkMode( hdc, TRANSPARENT );
        SetTextColor( hdc, RGB(255, 255, 255) );
        TextOutA( hdc, 10, 10, kind, strlen( kind ) );
        EndPaint( hwnd, &ps );
        DeleteObject( brush );
        DeleteObject( edge );
        return 0;
    }
    case WM_LBUTTONDOWN:
        printf( "click %d,%d\n", (short)LOWORD(lparam), (short)HIWORD(lparam) );
        clicks++;
        fflush( stdout );
        if (!strcmp( kind, "clip" ))
        {
            RECT rect;
            GetWindowRect( hwnd, &rect );
            ClipCursor( &rect );
        }
        return 0;
    case WM_KEYDOWN:
        printf( "key %02x\n", (int)wparam );
        fflush( stdout );
        if (wparam == VK_F11) borderless( hwnd, fullscreen = !fullscreen );
        if (wparam == VK_F5) SetWindowTextA( hwnd, "Another title, long enough to need an ellipsis in a small window" );
        return 0;
    case WM_NCLBUTTONDOWN:
        printf( "nc button down %d\n", (int)wparam );
        fflush( stdout );
        break;
    case WM_SYSCOMMAND:
        printf( "syscommand %04x\n", (int)wparam & 0xfff0 );
        fflush( stdout );
        break;
    case WM_SIZE:
        printf( "size %d %dx%d\n", (int)wparam, LOWORD(lparam), HIWORD(lparam) );
        fflush( stdout );
        break;
    case WM_COMMAND:
        printf( "command %d\n", LOWORD(wparam) );
        fflush( stdout );
        break;
    case WM_TIMER:
        if (wparam == 2) measures( "later", hwnd );
        else if (wparam == 3)   /* a strategy game: the map moves while the pointer is held at an edge */
        {
            POINT pt;

            GetCursorPos( &pt );
            if (!pt.y && WindowFromPoint( pt ) == hwnd)
            {
                scrolled++;
                InvalidateRect( hwnd, NULL, FALSE );
            }
        }
        else DestroyWindow( hwnd );
        return 0;
    case WM_DESTROY:
        if (hwnd == main_hwnd) PostQuitMessage( 0 );
        return 0;
    }
    return DefWindowProcA( hwnd, msg, wparam, lparam );
}

/* 20 the dark mode, 35 the caption's colour, 36 its text's: set on a window that already shows */
static void dwm_attribute( HWND hwnd, DWORD attribute, DWORD value )
{
    HRESULT (WINAPI *set)( HWND, DWORD, const void *, DWORD ) =
        (void *)GetProcAddress( LoadLibraryA( "dwmapi.dll" ), "DwmSetWindowAttribute" );

    printf( "dwm attribute %lu: %08lx\n", attribute, (long)set( hwnd, attribute, &value, sizeof(value) ) );
    fflush( stdout );
}

static HMENU make_menu(void)
{
    HMENU menu = CreateMenu(), file = CreatePopupMenu();

    AppendMenuA( file, MF_STRING, 1, "&Open" );
    AppendMenuA( file, MF_STRING, 2, "E&xit" );
    AppendMenuA( menu, MF_POPUP, (UINT_PTR)file, "&File" );
    AppendMenuA( menu, MF_STRING, 3, "&Help" );
    return menu;
}

int main( int argc, char *argv[] )
{
    DWORD style = WS_OVERLAPPEDWINDOW, ex_style = 0;
    int width = 800, height = 600, seconds = argc > 2 ? atoi( argv[2] ) : 20;
    const char *class = "OverlayTest";
    WNDCLASSA wc = { 0 };
    HMENU menu = 0;
    HWND owner = 0;
    HINSTANCE instance = GetModuleHandleA( NULL );
    RECT rect;
    MSG msg;

    kind = argc > 1 ? argv[1] : "resizable";
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleA( NULL );
    wc.hCursor = LoadCursorA( NULL, (const char *)IDC_ARROW );
    wc.hIcon = LoadIconA( NULL, (const char *)IDI_INFORMATION );
    wc.lpszClassName = class;
    if (!strcmp( kind, "noclose" )) wc.style |= CS_NOCLOSE;
    RegisterClassA( &wc );
    if (!strcmp( kind, "dpi" )) SetProcessDPIAware();
    if (!strcmp( kind, "permonitor" ) || !strcmp( kind, "permonitorsmall" ))
    {   /* as Electron's and .NET's */
        BOOL (WINAPI *set)( HANDLE ) = (void *)GetProcAddress( GetModuleHandleA( "user32.dll" ), "SetProcessDpiAwarenessContext" );
        if (set) set( (HANDLE)-4 );   /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
    }

    if (!strcmp( kind, "fixed" )) style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    if (!strcmp( kind, "small" ) || !strcmp( kind, "permonitorsmall" )) { style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX; width = 400; height = 260; }
    if (!strcmp( kind, "narrow" )) width = 220;
    if (!strcmp( kind, "closeonly" )) style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    if (!strcmp( kind, "splash" )) style = WS_POPUP;
    if (!strcmp( kind, "nosysmenu" )) style = WS_OVERLAPPED | WS_CAPTION;
    if (!strcmp( kind, "tool" )) ex_style = WS_EX_TOOLWINDOW;
    if (!strcmp( kind, "modal" )) ex_style = WS_EX_DLGMODALFRAME;
    if (!strcmp( kind, "layered" )) ex_style = WS_EX_LAYERED;
    if (!strcmp( kind, "rtl" )) ex_style = WS_EX_LAYOUTRTL;
    if (!strcmp( kind, "clientedge" )) { ex_style = WS_EX_CLIENTEDGE; style |= WS_VSCROLL | WS_HSCROLL; }
    if (!strcmp( kind, "menu" )) menu = make_menu();
    if (!strcmp( kind, "hiddenowner" )) owner = CreateWindowA( class, "owner", WS_POPUP, 0, 0, 0, 0, 0, 0, wc.hInstance, NULL );
    if (!strcmp( kind, "dialog" ) || !strncmp( kind, "dialog-", 7 )) class = "#32770";
    if (!strncmp( kind, "dialog-", 7 ))   /* a small program's main window, with a minimise box, a taskbar button or neither, or a system library's message */
    {
        style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
        ex_style = WS_EX_DLGMODALFRAME;
        width = 300; height = 180;
        if (!strcmp( kind, "dialog-minimise" )) style |= WS_MINIMIZEBOX;
        if (!strcmp( kind, "dialog-taskbar" )) ex_style |= WS_EX_APPWINDOW;
    }
    if (!strcmp( kind, "tiny" ) || !strcmp( kind, "tiniest" ))
    {
        style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        width = strcmp( kind, "tiny" ) ? 120 : 190;
        height = 160;
    }

    SetRect( &rect, 0, 0, width, height );
    AdjustWindowRectEx( &rect, style, menu != 0, ex_style );
    if (!strcmp( kind, "dialog-message" )) instance = GetModuleHandleA( "user32.dll" );
    main_hwnd = CreateWindowExA( ex_style, class, kind, style, 60, 60, rect.right - rect.left, rect.bottom - rect.top,
                                 owner, menu, instance, NULL );
    if (!strcmp( class, "#32770" )) SetWindowLongPtrA( main_hwnd, GWLP_WNDPROC, (LONG_PTR)proc );
    if (!strcmp( kind, "layered" )) SetLayeredWindowAttributes( main_hwnd, 0, 220, LWA_ALPHA );
    if (!strcmp( kind, "own" )) SetWindowPos( main_hwnd, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED );
    ShowWindow( main_hwnd, SW_SHOW );
    UpdateWindow( main_hwnd );
    if (!strcmp( kind, "maximised" )) ShowWindow( main_hwnd, SW_MAXIMIZE );
    if (!strcmp( kind, "borderless" ) || !strcmp( kind, "clip" ) || !strcmp( kind, "hidden" ) ||
        !strcmp( kind, "scroll" )) borderless( main_hwnd, fullscreen = TRUE );
    if (!strcmp( kind, "hidden" )) ShowCursor( FALSE );
    if (!strcmp( kind, "dark" )) dwm_attribute( main_hwnd, 20, TRUE );
    if (!strcmp( kind, "coloured" ))
    {
        dwm_attribute( main_hwnd, 35, RGB(120, 20, 60) );
        dwm_attribute( main_hwnd, 36, RGB(255, 230, 0) );
    }
    if (!strcmp( kind, "dialog-second" ))   /* a question after the main window, without an owner */
    {
        popup_hwnd = CreateWindowExA( ex_style, class, "a second dialog", style, 420, 200, 300, 180, 0, 0, instance, NULL );
        ShowWindow( popup_hwnd, SW_SHOW );
    }
    if (!strcmp( kind, "messagebox" )) MessageBoxA( 0, "A message", "messagebox", MB_YESNO );
    if (!strcmp( kind, "owned" ))
    {
        popup_hwnd = CreateWindowA( class, "an owned window", style, 200, 200, 660, 500, main_hwnd, 0, wc.hInstance, NULL );
        ShowWindow( popup_hwnd, SW_SHOW );
    }
    measures( "shown", main_hwnd );
    SetTimer( main_hwnd, 1, seconds * 1000, NULL );
    SetTimer( main_hwnd, 2, 1500, NULL );
    if (!strcmp( kind, "scroll" )) SetTimer( main_hwnd, 3, 15, NULL );
    while (GetMessageA( &msg, 0, 0, 0 ) > 0)
    {
        TranslateMessage( &msg );
        DispatchMessageA( &msg );
    }
    if (!strcmp( kind, "scroll" )) printf( "scrolled %d clicks %d\n", scrolled, clicks );
    return 0;
}
