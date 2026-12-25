/* The offline Galaxy as a game sees it: who is called after a sign-in and other requests, with what, for the SDK whose
 * version text is in the Galaxy DLL beside this program. usage: galaxy.exe MINOR PATCH */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN64
# define CALL
# define DLL "Galaxy64.dll"
# define P "PEA"
# define R "AEB"
#else
# define CALL __thiscall
# define DLL "Galaxy.dll"
# define P "PA"
# define R "AB"
#endif

typedef UINT_PTR W;
struct listener { void **vt; int called, slot; W a, b; };
static int fails, checks;

/* a listener's methods take what the interface says; these are the shapes used here */
static void CALL on_none(struct listener *l) { l->called++; l->slot = 1; }
static void CALL on_value(struct listener *l, W a) { l->called++; l->slot = 1; l->a = a; }
static void CALL on_text_fail(struct listener *l, W a, W b) { l->called++; l->slot = 2; l->a = a; l->b = b; }
static void CALL on_three(struct listener *l, W a, W b, W c) { l->called++; l->slot = 1; l->a = a; l->b = b; }
static void CALL wrong(struct listener *l) { l->called = 1000; }
static void *none_vt[] = { wrong, on_none, wrong, wrong }, *value_vt[] = { wrong, on_value, wrong, wrong },
            *text_vt[] = { wrong, wrong, on_text_fail, wrong }, *three_vt[] = { wrong, on_three, wrong, wrong };

static void check(BOOL ok, const char *what)
{
    checks++;
    if (!ok) fails++;
    printf("%s: %s\n", ok ? "ok" : "FAILED", what);
}

static LONG WINAPI crashed(EXCEPTION_POINTERS *e)
{
    printf("FAILED: crash, reading %p\n", (void *)e->ExceptionRecord->ExceptionInformation[1]);
    fflush(stdout);
    ExitProcess(1);
}

static HMODULE dll;
static void *get(const char *name) { void *(*f)(void) = (void *)GetProcAddress(dll, name); return f ? f() : NULL; }
#define METHOD(o, n, ...) ((void (CALL *)(void *, ##__VA_ARGS__))(*(void ***)(o))[n])

int main(int argc, char **argv)
{
    int minor = argc > 1 ? atoi(argv[1]) : 152, patch = argc > 2 ? atoi(argv[2]) : 11;
    BOOL old = minor < 148, timed = minor == 152 && patch >= 7;
    struct listener auth = { none_vt }, every = { none_vt }, state = { value_vt }, join = { none_vt }, board = { text_vt },
                    code = { none_vt }, files = { three_vt };
    const char *options[32] = { "test" };
    void (*init)(const void *), (*process)(void), *user, *stats, *reg, *cloud;

    SetUnhandledExceptionFilter(crashed);
    if (!(dll = LoadLibraryA(DLL))) { printf("FAILED: no " DLL "\n"); return 1; }
    init = (void *)GetProcAddress(dll, "?Init@api@galaxy@@YAX" R "UInitOptions@12@@Z");
    process = (void *)GetProcAddress(dll, "?ProcessData@api@galaxy@@YAXXZ");
    init(options);
    user = get("?User@api@galaxy@@YA" P "VIUser@12@XZ");
    stats = get("?Stats@api@galaxy@@YA" P "VIStats@12@XZ");
    reg = get("?ListenerRegistrar@api@galaxy@@YA" P "VIListenerRegistrar@12@XZ");
    cloud = get("?CloudStorage@api@galaxy@@YA" P "VICloudStorage@12@XZ");

    METHOD(reg, 1, UINT, void *)(reg, 7, &every);
    METHOD(reg, 1, UINT, void *)(reg, old ? 0x15 : 0x14, &state);
    METHOD(reg, 1, UINT, void *)(reg, old ? 0x14 : 0x13, &join);
    if (timed) METHOD(user, 7, UINT, UINT, void *)(user, 0, 15, &auth);
    else METHOD(user, minor <= 139 ? 6 : 7, UINT, void *)(user, 0, &auth);
    process();
    check(auth.called == 1, "SignInGalaxy answers its own listener");
    check(!every.called, "and only that one");
    check(state.called == 1 && (UINT)state.a == 3, "the state is signed in and logged on");
    check(!join.called, "nobody asks to join a game");

    if (timed) METHOD(user, 7, UINT, UINT, void *)(user, 0, 15, NULL);
    else METHOD(user, minor <= 139 ? 6 : 7, UINT, void *)(user, 0, NULL);
    process();
    check(every.called == 1 && auth.called == 1, "without a listener of its own the registered one is called");

    METHOD(stats, timed ? 35 : 32, const char *, const char *, UINT, UINT, void *)(stats, "board", "Board", 1, 1, &board);
    process();
    check(board.called == 1 && !strcmp((char *)board.a, "board"), "FindOrCreateLeaderboard answers its listener");
    if (minor >= 152)
    {
        METHOD(user, 15, const char *, const char *, void *)(user, "code", "address", &code);
        process();
        check(code.called == 1, "SignInAuthorizationCode answers its listener");
        METHOD(cloud, 1, const char *, void *)(cloud, "container", &files);
        process();
        check(files.called == 1 && !files.a && !files.b, "GetFileList answers its listener");
    }
    printf("%d checks, %d failed\n", checks, fails);
    fflush(stdout);
    return fails != 0;
}
