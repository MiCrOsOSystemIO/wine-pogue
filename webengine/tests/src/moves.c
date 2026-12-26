/* moves.exe PROGRAM PAGE: starts it, and prints where the control in its page is each time that changes, from where it was first */
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
static DWORD pid; static HWND control;
static BOOL CALLBACK child( HWND hwnd, LPARAM arg )
{
    WCHAR name[64]; RECT r;
    if (GetClassNameW( hwnd, name, 64 ) && !wcsicmp( name, L"Shell Embedding" ) && GetClientRect( hwnd, &r ) && r.right == 200 && r.bottom == 100) control = hwnd;
    return !control;
}
static BOOL CALLBACK top( HWND hwnd, LPARAM arg ) { DWORD p; GetWindowThreadProcessId( hwnd, &p ); if (p == pid) EnumChildWindows( hwnd, child, 0 ); return !control; }
int wmain( int argc, WCHAR **argv )
{
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi; WCHAR cmd[600]; POINT first = { 0 }, last = { 0 }; BOOL seen = FALSE; DWORD start = GetTickCount();
    setvbuf( stdout, NULL, _IONBF, 0 ); swprintf( cmd, 600, L"\"%ls\" \"%ls\"", argv[1], argv[2] );
    if (!CreateProcessW( NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi )) return 2;
    pid = pi.dwProcessId;
    while (WaitForSingleObject( pi.hProcess, 10 ) && GetTickCount() - start < 50000)
    {
        POINT p = { 0, 0 };
        if (!control) EnumWindows( top, 0 );
        if (!control || !IsWindow( control ) || !IsWindowVisible( control )) continue;
        MapWindowPoints( control, GetAncestor( control, GA_ROOT ), &p, 1 );
        if (!seen) { first = last = p; seen = TRUE; printf( "0 0\n" ); }
        else if (p.x != last.x || p.y != last.y) { last = p; printf( "%ld %ld\n", p.x - first.x, p.y - first.y ); }
    }
    TerminateProcess( pi.hProcess, 1 );
    return !seen;
}
