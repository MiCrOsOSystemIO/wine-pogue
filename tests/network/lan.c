/* What an app reaches with WINE_UWP_NET=lan (argument "lan"), WINE_UWP_BLOCK_NET=1 ("none") and without them ("open"): run
 * by run.sh, whose network has addresses of a LAN and of an internet, all of which would answer */
#define COBJMACROS
#define _WIN32_WINNT 0x0A00
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <windows.h>
#include <winhttp.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <initguid.h>
#include <netlistmgr.h>
#include <windns.h>
#include <stdio.h>

typedef BOOL (WINAPI *state_fn)( DWORD *, DWORD );
typedef BOOL (WINAPI *check_fn)( const char *, DWORD, DWORD );
typedef void *(WINAPI *iopen_fn)( const char *, DWORD, const char *, const char *, DWORD );
typedef void *(WINAPI *iurl_fn)( void *, const char *, const char *, DWORD, DWORD, DWORD_PTR );

static int failures, checks, lan, none;   /* lan: or less */

static void check( const char *what, int ok, int error, DWORD ms )
{
    checks++;
    if (!ok) failures++;
    if (!ok || getenv( "VERBOSE" )) printf( "%s %s (error %d, %lu ms)\n", ok ? "ok  " : "FAIL", what, error, ms );
}

static int make_addr( const char *text, int port, struct sockaddr_storage *addr )
{
    memset( addr, 0, sizeof(*addr) );
    if (strchr( text, ':' ))
    {
        struct sockaddr_in6 *in6 = (struct sockaddr_in6 *)addr;
        in6->sin6_family = AF_INET6;
        in6->sin6_port = htons( port );
        inet_pton( AF_INET6, text, &in6->sin6_addr );
        return sizeof(*in6);
    }
    ((struct sockaddr_in *)addr)->sin_family = AF_INET;
    ((struct sockaddr_in *)addr)->sin_port = htons( port );
    inet_pton( AF_INET, text, &((struct sockaddr_in *)addr)->sin_addr );
    return sizeof(struct sockaddr_in);
}

static SOCKET make_socket( const char *text, int type )
{
    int off = 0;
    SOCKET s = socket( strchr( text, ':' ) ? AF_INET6 : AF_INET, type, 0 );
    if (strchr( text, ':' )) setsockopt( s, IPPROTO_IPV6, IPV6_V6ONLY, (char *)&off, sizeof(off) );
    return s;
}

/* reach: whether the address answers */
static void test_addr( const char *text, int reach )
{
    static GUID guid = WSAID_CONNECTEX;
    struct sockaddr_storage addr, own;
    LPFN_CONNECTEX connect_ex = NULL;
    char what[128], buf[64];
    int ret, err, len = make_addr( text, 7000, &addr ), own_len;
    OVERLAPPED ovr = {0};
    DWORD start, ms, size;
    u_long on = 1;
    SOCKET s;

    s = make_socket( text, SOCK_STREAM );
    start = GetTickCount();
    ret = connect( s, (struct sockaddr *)&addr, len ); err = ret ? WSAGetLastError() : 0; ms = GetTickCount() - start;
    sprintf( what, "connect %s", text );
    check( what, reach ? !ret : (ret && err == WSAENETUNREACH && ms < 100), err, ms );
    if (reach) check( "  recv", recv( s, buf, 5, 0 ) == 5, WSAGetLastError(), 0 );
    closesocket( s );

    s = make_socket( text, SOCK_STREAM );
    ioctlsocket( s, FIONBIO, &on );
    ret = connect( s, (struct sockaddr *)&addr, len ); err = WSAGetLastError();
    sprintf( what, "connect without waiting %s", text );
    check( what, ret && err == (reach ? WSAEWOULDBLOCK : WSAENETUNREACH), err, 0 );
    closesocket( s );

    s = make_socket( text, SOCK_STREAM );
    memset( &own, 0, sizeof(own) );
    own.ss_family = addr.ss_family;
    bind( s, (struct sockaddr *)&own, len );
    WSAIoctl( s, SIO_GET_EXTENSION_FUNCTION_POINTER, &guid, sizeof(guid), &connect_ex, sizeof(connect_ex), &size, NULL, NULL );
    ovr.hEvent = CreateEventW( NULL, TRUE, FALSE, NULL );
    ret = connect_ex( s, (struct sockaddr *)&addr, len, NULL, 0, &size, &ovr ); err = ret ? 0 : WSAGetLastError();
    sprintf( what, "ConnectEx %s", text );
    check( what, reach ? (ret || err == ERROR_IO_PENDING) : (!ret && err == WSAENETUNREACH), err, 0 );
    if (reach) check( "  its end", !WaitForSingleObject( ovr.hEvent, 3000 ) && !ovr.Internal, (int)ovr.Internal, 0 );
    closesocket( s );
    CloseHandle( ovr.hEvent );

    s = make_socket( text, SOCK_DGRAM );
    ms = 3000;
    setsockopt( s, SOL_SOCKET, SO_RCVTIMEO, (char *)&ms, sizeof(ms) );
    ret = sendto( s, "x", 1, 0, (struct sockaddr *)&addr, len ); err = ret == 1 ? 0 : WSAGetLastError();
    sprintf( what, "sendto %s", text );
    check( what, reach ? ret == 1 : (ret == -1 && err == WSAENETUNREACH), err, 0 );
    if (reach) check( "  its answer", recv( s, buf, sizeof(buf), 0 ) == 6, WSAGetLastError(), 0 );
    closesocket( s );

    /* the usual way to find the computer's own address: nothing is sent */
    s = make_socket( text, SOCK_DGRAM );
    ret = connect( s, (struct sockaddr *)&addr, len ); err = WSAGetLastError();
    own_len = sizeof(own);
    sprintf( what, "connect a datagram socket %s", text );
    if (none && !reach)   /* there isn't even that */
    {
        check( what, ret && err == WSAENETUNREACH, err, 0 );
        closesocket( s );
        return;
    }
    check( what, !ret && !getsockname( s, (struct sockaddr *)&own, &own_len ), err, 0 );
    ret = send( s, "x", 1, 0 ); err = ret == 1 ? 0 : WSAGetLastError();
    check( "  send", reach ? ret == 1 : (ret == -1 && err == WSAENETUNREACH), err, 0 );
    memset( &ovr, 0, sizeof(ovr) );
    ovr.hEvent = CreateEventW( NULL, TRUE, FALSE, NULL );
    ret = WriteFile( (HANDLE)s, "x", 1, &size, &ovr );
    if (!ret && (err = GetLastError()) == ERROR_IO_PENDING) ret = GetOverlappedResult( (HANDLE)s, &ovr, &size, TRUE ), err = GetLastError();
    check( "  WriteFile", (!ret) == (!reach), err, 0 );
    CloseHandle( ovr.hEvent );
    closesocket( s );
}

/* answers on this computer as run.sh's far side does */
static DWORD CALLBACK answer_here( void *arg )
{
    SOCKET *s = arg, c;
    struct sockaddr_storage from;
    char buf[64] = "echo ";
    int len, size;
    fd_set set;

    for (;;)
    {
        FD_ZERO( &set );
        FD_SET( s[0], &set );
        FD_SET( s[1], &set );
        if (select( 0, &set, NULL, NULL, NULL ) <= 0) return 1;
        if (FD_ISSET( s[0], &set ) && (c = accept( s[0], NULL, NULL )) != INVALID_SOCKET)
        {
            send( c, "hello", 5, 0 );
            closesocket( c );
        }
        len = sizeof(from);
        if (FD_ISSET( s[1], &set ) && (size = recvfrom( s[1], buf + 5, sizeof(buf) - 5, 0, (struct sockaddr *)&from, &len )) > 0)
            sendto( s[1], buf, size + 5, 0, (struct sockaddr *)&from, len );
    }
}

static void listen_here( const char *text )
{
    struct sockaddr_storage addr;
    int len = make_addr( text, 7000, &addr );
    SOCKET *s = malloc( 2 * sizeof(*s) );

    s[0] = socket( addr.ss_family, SOCK_STREAM, 0 );
    s[1] = socket( addr.ss_family, SOCK_DGRAM, 0 );
    check( "listening here", !bind( s[0], (struct sockaddr *)&addr, len ) && !listen( s[0], 5 ) &&
           !bind( s[1], (struct sockaddr *)&addr, len ), WSAGetLastError(), 0 );
    CloseHandle( CreateThread( NULL, 0, answer_here, s, 0, NULL ) );
}

/* what asks a name server: seen in run.sh's log */
static void test_names(void)
{
    struct sockaddr_in addr = { AF_INET };
    DNS_RECORDA *records = NULL;
    char host[256] = "";
    int ret;

    ret = DnsQuery_A( "a-name.test", DNS_TYPE_A, DNS_QUERY_BYPASS_CACHE, NULL, (void *)&records, NULL );
    check( "DnsQuery", none ? ret == DNS_ERROR_RCODE_NAME_ERROR : ret != 0, ret, 0 );
    if (!none) return;
    ret = DnsQuery_A( "a-name.test", DNS_TYPE_TEXT, DNS_QUERY_BYPASS_CACHE, NULL, (void *)&records, NULL );
    check( "DnsQuery for text", ret == DNS_ERROR_RCODE_NAME_ERROR, ret, 0 );
    addr.sin_addr.s_addr = inet_addr( "203.0.113.5" );
    check( "gethostbyaddr", !gethostbyaddr( (char *)&addr.sin_addr, 4, AF_INET ) && WSAGetLastError() == WSAHOST_NOT_FOUND, WSAGetLastError(), 0 );
    ret = getnameinfo( (struct sockaddr *)&addr, sizeof(addr), host, sizeof(host), NULL, 0, 0 );
    check( "getnameinfo", !ret && !strcmp( host, "203.0.113.5" ), ret, 0 );
    ret = getnameinfo( (struct sockaddr *)&addr, sizeof(addr), host, sizeof(host), NULL, 0, NI_NAMEREQD );
    check( "getnameinfo, a name only", ret == EAI_NONAME, ret, 0 );
}

static void test_ping( const char *text, int reach )
{
    char reply[256], what[64];
    HANDLE icmp = IcmpCreateFile();
    DWORD start = GetTickCount(), ret, err, ms;

    ret = IcmpSendEcho( icmp, inet_addr( text ), "ping", 4, NULL, reply, sizeof(reply), 2000 );
    err = GetLastError(); ms = GetTickCount() - start;
    if (ret && ((ICMP_ECHO_REPLY *)reply)->Status) ret = 0;
    sprintf( what, "ping %s", text );
    check( what, (!ret) == (!reach) && (reach || ms < 500), err, ms );
    IcmpCloseHandle( icmp );
}

static int request( const WCHAR *method, const WCHAR *host, int port, const WCHAR *path, DWORD flags, DWORD *status, char *body, DWORD *err )
{
    HINTERNET ses = WinHttpOpen( L"test", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0 ), con, req;
    DWORD size = sizeof(*status), read = 0;
    int ret;

    *status = 0; *err = 0; body[0] = 0;
    WinHttpSetTimeouts( ses, 5000, 5000, 5000, 5000 );
    con = WinHttpConnect( ses, host, port, 0 );
    req = WinHttpOpenRequest( con, method, path, NULL, NULL, NULL, flags );
    ret = WinHttpSendRequest( req, NULL, 0, (void *)"{}", wcscmp( method, L"POST" ) ? 0 : 2, wcscmp( method, L"POST" ) ? 0 : 2, 0 ) && WinHttpReceiveResponse( req, NULL );
    if (!ret) *err = GetLastError();
    else
    {
        WinHttpQueryHeaders( req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, status, &size, NULL );
        WinHttpReadData( req, body, 200, &read );
        body[read] = 0;
    }
    WinHttpCloseHandle( req ); WinHttpCloseHandle( con ); WinHttpCloseHandle( ses );
    return ret;
}

static int http( const WCHAR *host, int port, const WCHAR *path, DWORD flags, DWORD *status, char *body, DWORD *err )
{
    return request( L"GET", host, port, path, flags, status, body, err );
}

/* what the fake Xbox Live answers in the process: signing in, achievements, friends */
static void test_xbox_live(void)
{
    static const struct { const char *what; const WCHAR *method, *host, *path; const char *answer; } tests[] =
    {
        { "Xbox Live: user token", L"POST", L"user.auth.xboxlive.com", L"/user/authenticate", "Token" },
        { "Xbox Live: XSTS token", L"POST", L"xsts.auth.xboxlive.com", L"/xsts/authorize", "Token" },
        { "Xbox Live: achievements", L"GET", L"achievements.xboxlive.com", L"/users/xuid(2533274790395904)/achievements", "achievements" },
        { "Xbox Live: friends", L"GET", L"social.xboxlive.com", L"/users/me/people", "people" },
    };
    DWORD status, err;
    char body[256];
    int i, ret;

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        ret = request( tests[i].method, tests[i].host, 443, tests[i].path, WINHTTP_FLAG_SECURE, &status, body, &err );
        check( tests[i].what, none ? !ret : ret && status == 200 && strstr( body, tests[i].answer ), ret ? status : err, 0 );
    }
}

static void test_http(void)
{
    HMODULE wininet = LoadLibraryA( "wininet.dll" );
    iopen_fn iopen = (iopen_fn)GetProcAddress( wininet, "InternetOpenA" );
    iurl_fn iurl = (iurl_fn)GetProcAddress( wininet, "InternetOpenUrlA" );
    state_fn state = (state_fn)GetProcAddress( wininet, "InternetGetConnectedState" );
    check_fn check_connection = (check_fn)GetProcAddress( wininet, "InternetCheckConnectionA" );
    INetworkListManager *manager;
    NLM_CONNECTIVITY connectivity = 0;
    VARIANT_BOOL connected = 0;
    DWORD status, err, start, flags;
    char body[256];
    void *ses, *req;
    int ret;

    start = GetTickCount();
    ret = http( L"outside.test", 8000, L"/", 0, &status, body, &err );
    check( "winhttp outside", (!ret) == lan && (!lan || GetTickCount() - start < 1000), err, GetTickCount() - start );
    ret = http( L"lan.test", 8000, L"/", 0, &status, body, &err );
    check( "winhttp LAN", none ? !ret : ret && status == 200 && strstr( body, "192.168.50.9" ), err, 0 );
    ret = http( L"lan.test", 8000, L"/redirect", 0, &status, body, &err );
    check( "winhttp sent on from the LAN to outside", (!ret) == lan, err, 0 );
    ret = http( L"mixed.test", 8000, L"/", 0, &status, body, &err );
    check( "winhttp name with both", none ? !ret : ret && (!lan || strstr( body, "192.168.50.9" )), err, 0 );

    ses = iopen( "test", 1, NULL, NULL, 0 );
    req = iurl( ses, "http://outside.test:8000/", NULL, 0, 0, 0 );
    check( "wininet outside", (!req) == lan, GetLastError(), 0 );
    req = iurl( ses, "http://lan.test:8000/", NULL, 0, 0, 0 );
    check( "wininet LAN", (!req) == none, GetLastError(), 0 );
    if (none)
    {
        start = GetTickCount();
        check( "InternetCheckConnection", !check_connection( "http://outside.test:8000/", 0, 0 ) && !check_connection( "http://192.168.50.9:8000/", 0, 0 ) &&
               !check_connection( "http://outside.test:8000/", 1, 0 ) && !check_connection( "http://192.168.50.9:8000/", 1, 0 ), GetLastError(), GetTickCount() - start );
        check( "InternetCheckConnection here", check_connection( "http://127.0.0.1:7000/", 1, 0 ), GetLastError(), 0 );
        return;
    }

    /* there goes on being a connection */
    check( "InternetGetConnectedState", state( &flags, 0 ), GetLastError(), 0 );
    check( "InternetCheckConnection", check_connection( "http://outside.test:8000/", 1, 0 ), GetLastError(), 0 );
    if (lan) check( "InternetCheckConnection without connecting", check_connection( "http://outside.test:8000/", 0, 0 ), GetLastError(), 0 );
    CoInitializeEx( NULL, COINIT_MULTITHREADED );
    ret = CoCreateInstance( &CLSID_NetworkListManager, NULL, CLSCTX_ALL, &IID_INetworkListManager, (void **)&manager );
    if (SUCCEEDED(ret))
    {
        INetworkListManager_IsConnectedToInternet( manager, &connected );
        INetworkListManager_GetConnectivity( manager, &connectivity );
    }
    check( "network list: internet", connected && (connectivity & (NLM_CONNECTIVITY_IPV4_INTERNET | NLM_CONNECTIVITY_IPV6_INTERNET)), ret, 0 );
}

/* the fake GameSpy listens in the process, on the computer's own address */
static void test_gamespy(void)
{
    struct addrinfo hints = { 0, AF_INET, SOCK_STREAM }, *info = NULL;
    SOCKET s = socket( AF_INET, SOCK_STREAM, 0 );
    int ret = getaddrinfo( "gpcm.gamespy.com", "29900", &hints, &info );
    char buf[256] = "";

    check( "GameSpy name", !ret && info, ret, 0 );
    if (ret) return;
    printf( "GameSpy is %s\n", inet_ntoa( ((struct sockaddr_in *)info->ai_addr)->sin_addr ) );
    ret = connect( s, info->ai_addr, (int)info->ai_addrlen );
    check( "GameSpy connect", !ret, WSAGetLastError(), 0 );
    ret = 3000;
    setsockopt( s, SOL_SOCKET, SO_RCVTIMEO, (char *)&ret, sizeof(ret) );
    ret = recv( s, buf, sizeof(buf) - 1, 0 );
    check( "GameSpy greeting", ret > 0 && strstr( buf, "challenge" ), WSAGetLastError(), 0 );
}

static void test_broadcast( const char *text, int reach )
{
    struct sockaddr_storage addr;
    SOCKET s = socket( AF_INET, SOCK_DGRAM, 0 );
    int on = 1, len = make_addr( text, 7000, &addr ), ret;

    setsockopt( s, SOL_SOCKET, SO_BROADCAST, (char *)&on, sizeof(on) );
    ret = sendto( s, "x", 1, 0, (struct sockaddr *)&addr, len );
    check( text, (ret == 1) == reach, WSAGetLastError(), 0 );
    closesocket( s );
}

int main( int argc, char **argv )
{
    WSADATA data;
    setvbuf( stdout, NULL, _IONBF, 0 );
    WSAStartup( 0x202, &data );
    none = argc > 1 && !strcmp( argv[1], "none" );
    lan = none || (argc > 1 && !strcmp( argv[1], "lan" ));

    if (argc > 2 && !strcmp( argv[2], "one" ))   /* two of these at once */
    {
        int i;
        for (i = 0; i < 20; i++) { test_addr( "203.0.113.5", !lan ); test_addr( "192.168.50.9", !none ); Sleep( 50 ); }
    }
    else if (argc > 2 && !strcmp( argv[2], "attach" ))   /* an address reached once its network is there, and no longer */
    {
        struct sockaddr_storage addr;
        int len = make_addr( "26.1.1.1", 7000, &addr ), was = -1;
        DWORD start = GetTickCount();
        SOCKET s = socket( AF_INET, SOCK_DGRAM, 0 );
        while (GetTickCount() - start < 10000)
        {
            int ret = sendto( s, "x", 1, 0, (struct sockaddr *)&addr, len ) == 1;
            if (ret != was) printf( "26.1.1.1 %s after %lu ms\n", ret ? "reached" : "refused", GetTickCount() - start );
            was = ret;
            Sleep( 20 );
        }
        return 0;
    }
    else if (argc > 2 && !strcmp( argv[2], "speed" ))
    {
        struct sockaddr_storage addr;
        int len = make_addr( argv[3], 7000, &addr ), i, n = 200000;
        LARGE_INTEGER a, b, f;
        SOCKET s = socket( AF_INET, SOCK_DGRAM, 0 );
        QueryPerformanceFrequency( &f );
        QueryPerformanceCounter( &a );
        for (i = 0; i < n; i++) sendto( s, "x", 1, 0, (struct sockaddr *)&addr, len );
        QueryPerformanceCounter( &b );
        printf( "%s: %.0f ns a packet\n", argv[3], (b.QuadPart - a.QuadPart) * 1e9 / f.QuadPart / n );
        return 0;
    }
    else
    {
        static const char *const outside[] = { "203.0.113.5", "2001:db8:1::9", "::ffff:203.0.113.5" };
        static const char *const near_by[] = { "192.168.50.9", "25.9.9.9", "100.64.7.7", "fd00:50::9", "2001:db8:50::9", "::ffff:192.168.50.9" };
        int i;
        for (i = 0; i < ARRAYSIZE(outside); i++) test_addr( outside[i], !lan );
        for (i = 0; i < ARRAYSIZE(near_by); i++) test_addr( near_by[i], !none );
        listen_here( "127.0.0.1" );
        listen_here( "::1" );
        test_addr( "127.0.0.1", 1 );
        test_addr( "::1", 1 );
        test_addr( "::ffff:127.0.0.1", 1 );
        test_broadcast( "255.255.255.255", !none );
        test_broadcast( "192.168.50.255", !none );
        test_broadcast( "239.255.255.250", !none );
        test_ping( "203.0.113.5", !lan );
        test_ping( "192.168.50.9", !none );
        test_ping( "127.0.0.1", 1 );
        test_names();
        test_http();
        test_xbox_live();
        test_gamespy();
    }
    printf( "%d checks, %d failed\n", checks, failures );
    return failures;
}
