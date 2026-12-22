/* starts uwpwebhost.exe as the phone runtime does, on the invisible window station, with our stdin and stdout */
#include <windows.h>
int wmain(void)
{
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi; WCHAR cmd[] = L"uwpwebhost.exe", desk[64]; DWORD code = 1;
    wsprintfW( desk, L"__wineservice_winstation\\PogueWeb%u", GetCurrentProcessId() );
    si.lpDesktop = desk; si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle( STD_INPUT_HANDLE ); si.hStdOutput = GetStdHandle( STD_OUTPUT_HANDLE ); si.hStdError = GetStdHandle( STD_ERROR_HANDLE );
    SetHandleInformation( si.hStdInput, 1, 1 ); SetHandleInformation( si.hStdOutput, 1, 1 ); SetHandleInformation( si.hStdError, 1, 1 );
    if (!CreateProcessW( L"C:\\windows\\system32\\uwpwebhost.exe", cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi )) return GetLastError();
    WaitForSingleObject( pi.hProcess, INFINITE ); GetExitCodeProcess( pi.hProcess, &code ); return code;
}
