/* wv.exe: a web view in a window, tested through uwpweb.dll and with real input; prints ok/FAIL lines */
#define COBJMACROS
#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <ole2.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#undef __WINESRC__
#include "wine/uwpweb.h"
#define F(ret, name, args) static ret (WINAPI *p_##name) args
F(struct uwpweb *, create_ex, (HWND, uwpweb_callback, void *, const struct uwpweb_options *));
F(void, destroy, (struct uwpweb *)); F(void, set_bounds, (struct uwpweb *, const RECT *, BOOL));
F(HWND, get_window, (struct uwpweb *));
F(HRESULT, navigate, (struct uwpweb *, const WCHAR *, const WCHAR *, const WCHAR *, const void *, DWORD));
F(HRESULT, navigate_to_string, (struct uwpweb *, const WCHAR *)); F(HRESULT, eval, (struct uwpweb *, const WCHAR *, BOOL, BSTR *));
F(HRESULT, invoke, (struct uwpweb *, const WCHAR *, UINT32, const WCHAR **, BSTR *));
F(HRESULT, add_document_script, (struct uwpweb *, const WCHAR *, UINT32 *));
F(HRESULT, post_message, (struct uwpweb *, const WCHAR *, BOOL));
F(HRESULT, add_host_object, (struct uwpweb *, const WCHAR *, IDispatch *, BOOL));
F(void, go_back, (struct uwpweb *)); F(BOOL, can_go_back, (struct uwpweb *)); F(void, reload, (struct uwpweb *));
F(BSTR, get_title, (struct uwpweb *)); F(BSTR, get_url, (struct uwpweb *)); F(void, focus, (struct uwpweb *));
F(HRESULT, capture, (struct uwpweb *, IStream *, BOOL)); F(void, set_resource_callback, (struct uwpweb *, uwpweb_resource_callback, void *));
F(HRESULT, map_host, (struct uwpweb *, const WCHAR *, const WCHAR *, BOOL)); F(void, intercept, (struct uwpweb *, BOOL));
F(HRESULT, get_cookies, (struct uwpweb *, const WCHAR *, struct uwpweb_cookie **, UINT32 *)); F(HRESULT, set_cookie, (struct uwpweb *, const struct uwpweb_cookie *));
F(HRESULT, delete_cookies, (struct uwpweb *, const WCHAR *, const WCHAR *, const WCHAR *, const WCHAR *));
F(void, send_touch, (struct uwpweb *, const struct uwpweb_touch *, UINT32)); F(BOOL, gamepad, (struct uwpweb *, WORD, short, short, short, short));
F(void, set_zoom, (struct uwpweb *, double)); F(HRESULT, devtools, (struct uwpweb *, const WCHAR *, const WCHAR *, BSTR *));
F(HRESULT, print_to_pdf, (struct uwpweb *, IStream *)); F(void, set_script_enabled, (struct uwpweb *, BOOL));

static int good, bad; static DWORD t0;
static void ok(int c, const char *f, ...) { va_list a; va_start(a,f); printf(c?"ok   %5lu ":"FAIL %5lu ",GetTickCount()-t0); vprintf(f,a); printf("\n"); fflush(stdout); va_end(a); if (c) good++; else bad++; }
static struct uwpweb *web; static HWND top;
static int completed, starts, dialogs, menus, crashed, downloads; static BOOL last_ok; static int last_status; static BOOL cancel_next;
static WCHAR message[1024], notify[1024], newwin[1024], dl[600], url[1024];
static HRESULT quiet_eval(const WCHAR *s, WCHAR *out, int n) { BSTR r = NULL; HRESULT hr = p_eval(web, s, FALSE, &r); lstrcpynW(out, r ? r : L"(null)", n); SysFreeString(r); return hr; }
static const WCHAR *ev(const WCHAR *s) { static WCHAR b[4][2048]; static int i; WCHAR *o = b[i++ & 3]; HRESULT hr = quiet_eval(s, o, 2048); if (FAILED(hr)) swprintf(o, 2048, L"hr %08lx", hr); return o; }
static void cb(void *ctx, enum uwpweb_event e, struct uwpweb_event_args *a)
{
    switch (e) {
    case UWPWEB_NAVIGATION_STARTING: if (!a->is_frame) starts++; if (cancel_next && !a->is_frame) { a->cancel = TRUE; cancel_next = FALSE; } break;
    case UWPWEB_NAVIGATION_COMPLETED: if (!a->is_frame) { completed++; last_ok = a->success; last_status = a->status; lstrcpynW(url, a->url, 1024); } break;
    case UWPWEB_WEB_MESSAGE: lstrcpynW(message, a->message, 1024); break;
    case UWPWEB_SCRIPT_NOTIFY: lstrcpynW(notify, a->message, 1024); break;
    case UWPWEB_NEW_WINDOW: lstrcpynW(newwin, a->url, 1024); a->handled = TRUE; break;
    case UWPWEB_UNSUPPORTED_SCHEME: lstrcpynW(newwin, a->url, 1024); a->handled = TRUE; break;
    case UWPWEB_DIALOG: dialogs++; a->handled = TRUE; a->success = TRUE; if (a->kind == UWPWEB_PROMPT) { a->result = CoTaskMemAlloc(20); lstrcpyW(a->result, L"answer"); } break;
    case UWPWEB_CONTEXT_MENU: menus++; a->handled = TRUE; break;
    case UWPWEB_DOWNLOAD_CHANGED: if (a->kind) { downloads = a->kind; lstrcpynW(dl, a->message, 600); } break;
    case UWPWEB_PROCESS_FAILED: crashed++; break;
    default: break; }
}
static void pump(DWORD ms) { DWORD s = GetTickCount(); MSG m; do { while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } MsgWaitForMultipleObjects(0, NULL, FALSE, 5, QS_ALLINPUT); } while (GetTickCount() - s < ms); }
#define WAIT(c, ms) do { DWORD s_ = GetTickCount(); while (!(c) && GetTickCount() - s_ < (ms)) pump(10); } while (0)
static BOOL load(const WCHAR *html) { int n = completed; p_navigate_to_string(web, html); WAIT(completed > n, 60000); return completed > n && last_ok; }
static BOOL go(const WCHAR *u) { int n = completed; p_navigate(web, u, NULL, NULL, NULL, 0); WAIT(completed > n, 60000); return completed > n && last_ok; }
static void waitjs(const WCHAR *expr, DWORD ms) { DWORD s = GetTickCount(); while (GetTickCount() - s < ms && wcscmp(ev(expr), L"true")) pump(20); }

/* a host object: property n, method add(a,b), method nest(): asks the page while the page waits */
static ULONG WINAPI o_ref(IDispatch *d) { return 2; }
static HRESULT WINAPI o_qi(IDispatch *d, REFIID i, void **o) { if (IsEqualGUID(i,&IID_IUnknown)||IsEqualGUID(i,&IID_IDispatch)) { *o = d; return S_OK; } *o = NULL; return E_NOINTERFACE; }
static HRESULT WINAPI o_tic(IDispatch *d, UINT *c) { *c = 0; return S_OK; }
static HRESULT WINAPI o_ti(IDispatch *d, UINT i, LCID l, ITypeInfo **t) { return E_NOTIMPL; }
static HRESULT WINAPI o_ids(IDispatch *d, REFIID r, LPOLESTR *n, UINT c, LCID l, DISPID *id) { static const WCHAR *names[] = {L"n",L"add",L"nest",L"self",L"callback",L"fail"}; int i; for (i = 0; i < 6; i++) if (!wcscmp(names[i], n[0])) { *id = i + 1; return S_OK; } *id = -1; return DISP_E_UNKNOWNNAME; }
static LONG obj_n = 7;
static HRESULT WINAPI o_inv(IDispatch *d, DISPID id, REFIID r, LCID l, WORD f, DISPPARAMS *p, VARIANT *res, EXCEPINFO *e, UINT *u)
{
    if (id == 1) { if (f & DISPATCH_PROPERTYPUT) { VARIANT v; VariantInit(&v); VariantChangeType(&v, &p->rgvarg[0], 0, VT_I4); obj_n = V_I4(&v); return S_OK; } V_VT(res) = VT_I4; V_I4(res) = obj_n; return S_OK; }
    if (id == 4) { V_VT(res) = VT_DISPATCH; V_DISPATCH(res) = d; return S_OK; }
    if (!(f & DISPATCH_METHOD)) return DISP_E_MEMBERNOTFOUND;
    if (id == 2) { V_VT(res) = VT_I4; V_I4(res) = V_I4(&p->rgvarg[1]) + V_I4(&p->rgvarg[0]); return S_OK; }
    if (id == 3) { BSTR b = NULL; HRESULT hr = p_eval(web, L"window.waiting+'!'", FALSE, &b); V_VT(res) = VT_BSTR; V_BSTR(res) = b; return hr; }
    if (id == 5) { VARIANT a; DISPPARAMS dp = { &a, NULL, 1, 0 }; V_VT(&a) = VT_I4; V_I4(&a) = 20; return IDispatch_Invoke(V_DISPATCH(&p->rgvarg[0]), 0, &IID_NULL, 0, DISPATCH_METHOD, &dp, res, NULL, NULL); }
    if (id == 6) return E_ACCESSDENIED;
    return DISP_E_MEMBERNOTFOUND;
}
static IDispatchVtbl o_vt = { o_qi, o_ref, o_ref, o_tic, o_ti, o_ids, o_inv }; static IDispatch obj = { &o_vt };
static HRESULT res_cb(void *c, struct uwpweb_request *q)
{
    LARGE_INTEGER z = {{0}}; const char *t = "streamed"; if (wcsncmp(q->url, L"ms-local-stream:", 16) && !wcsstr(q->url, L"answer.test")) return S_FALSE;
    if (wcsstr(q->url, L"html")) t = "<script src='x.js'></script><body>s</body>"; else if (wcsstr(q->url, L"x.js")) t = "window.fromstream=location.protocol";
    CreateStreamOnHGlobal(NULL, TRUE, &q->stream); IStream_Write(q->stream, t, strlen(t), NULL); IStream_Seek(q->stream, z, 0, NULL);
    q->response_headers = CoTaskMemAlloc(100); lstrcpyW(q->response_headers, L"X-Test: yes\r\nAccess-Control-Allow-Origin: *"); q->status = 200; return S_OK;
}
static void at(int x, int y, POINT *p) { p->x = x; p->y = y; ClientToScreen(p_get_window(web), p); }
static void mouse(int x, int y, DWORD f, int data) { INPUT i = { INPUT_MOUSE }; POINT p; at(x, y, &p); SetCursorPos(p.x, p.y); i.mi.dwFlags = f; i.mi.mouseData = data; if (f) SendInput(1, &i, sizeof(i)); pump(30); }
static void click(int x, int y) { mouse(x, y, MOUSEEVENTF_LEFTDOWN, 0); mouse(x, y, MOUSEEVENTF_LEFTUP, 0); }
static void key(WORD vk, BOOL up) { INPUT i = { INPUT_KEYBOARD }; i.ki.wVk = vk; i.ki.wScan = MapVirtualKeyW(vk, 0); i.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0; SendInput(1, &i, sizeof(i)); pump(10); }
static void press(WORD vk) { key(vk, FALSE); key(vk, TRUE); }
static void chord(WORD m, WORD vk) { key(m, FALSE); press(vk); key(m, TRUE); pump(100); }
static COLORREF pixel(int x, int y) { HDC dc = GetDC(NULL); POINT p; COLORREF c; at(x, y, &p); c = GetPixel(dc, p.x, p.y); ReleaseDC(NULL, dc); return c; }
static void write_file(const WCHAR *p, const char *t) { HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD n; WriteFile(h, t, strlen(t), &n, NULL); CloseHandle(h); }
static HRESULT stream_size(HRESULT (WINAPI *f)(struct uwpweb *, IStream *), ULONG *size, BYTE *head) { IStream *s; HRESULT hr; STATSTG st = {0}; LARGE_INTEGER z = {{0}}; CreateStreamOnHGlobal(NULL, TRUE, &s); hr = f(web, s); IStream_Stat(s, &st, STATFLAG_NONAME); *size = st.cbSize.LowPart; IStream_Seek(s, z, 0, NULL); IStream_Read(s, head, 8, NULL); IStream_Release(s); return hr; }
static HRESULT WINAPI cap(struct uwpweb *w, IStream *s) { return p_capture(w, s, FALSE); }

int main(int argc, char **argv)
{
    static const WCHAR page[] = L"<title>First</title><body style='margin:0;background:#20c040;height:3000px'>"
        L"<button id=b style='position:absolute;left:20px;top:20px;width:200px;height:60px' onclick='log.push(\"click\"+event.detail)'>B</button>"
        L"<input id=i style='position:absolute;left:20px;top:100px;width:300px;height:30px'><a id=a href='https://example.test/x' target=_blank style='position:absolute;left:20px;top:150px'>new</a>"
        L"<a id=m href='mailto:x@y' style='position:absolute;left:120px;top:150px'>mail</a>"
        L"<div id=t style='position:absolute;left:400px;top:20px;width:300px;height:300px;background:#4060f0;touch-action:none'></div>"
        L"<script>var log=[];for(const n of ['mousedown','mouseup','dblclick','contextmenu','wheel'])addEventListener(n,e=>log.push(n+e.button));"
        L"for(const n of ['keydown','keyup'])addEventListener(n,e=>log.push(n+':'+e.key+':'+e.code));"
        L"for(const n of ['touchstart','touchmove','touchend'])t.addEventListener(n,e=>log.push(n+e.touches.length));t.addEventListener('pointerdown',e=>log.push('p'+e.pointerType));"
        L"function join(a,b){return a+'-'+b}function boom(){throw new Error('x')}</script>";
    HMODULE m = LoadLibraryW(L"uwpweb.dll"); WNDCLASSW wc = { 0 }; RECT r = { 10, 10, 790, 510 }; const WCHAR *args[2] = { L"a", L"b" }; BSTR b; ULONG size; BYTE head[9] = {0}; WCHAR tmp[MAX_PATH], f[MAX_PATH], out[1024];
    struct uwpweb_cookie *ck; UINT32 n; struct uwpweb_touch tt[2] = {{1,450,60,10,10,1},{2,500,160,10,10,1}}; int i, before; DWORD t;
#define G(n) *(void **)&p_##n = (void *)GetProcAddress(m, "uwpweb_" #n); if (!p_##n) { printf("no %s\n", #n); return 1; }
    G(create_ex) G(destroy) G(set_bounds) G(get_window) G(navigate) G(navigate_to_string) G(eval) G(invoke) G(add_document_script) G(post_message) G(add_host_object) G(go_back) G(can_go_back) G(reload) G(get_title) G(get_url) G(focus) G(capture) G(set_resource_callback) G(map_host) G(intercept) G(get_cookies) G(set_cookie) G(delete_cookies) G(send_touch) G(gamepad) G(set_zoom) G(devtools) G(print_to_pdf) G(set_script_enabled)
    OleInitialize(NULL); wc.lpfnWndProc = DefWindowProcW; wc.lpszClassName = L"wv"; wc.hbrBackground = GetStockObject(GRAY_BRUSH); wc.hInstance = GetModuleHandleW(NULL); RegisterClassW(&wc);
    top = CreateWindowW(L"wv", L"wv", WS_POPUP | WS_VISIBLE, 0, 0, 800, 600, NULL, NULL, wc.hInstance, NULL); SetForegroundWindow(top); pump(100);
    t0 = GetTickCount(); web = p_create_ex(top, cb, NULL, NULL); ok(web != NULL, "create, %d bit, %lu ms", (int)sizeof(void *) * 8, GetTickCount() - t0);
    p_set_resource_callback(web, res_cb, NULL); p_set_bounds(web, &r, TRUE);
    p_add_document_script(web, L"window.early=document.readyState", NULL); p_add_host_object(web, L"obj", &obj, FALSE); p_add_host_object(web, L"wobj", &obj, TRUE);
    ok(load(page), "string page, %lu ms after start", GetTickCount() - t0); ok(!wcscmp(url, L"about:blank"), "its address %ls", url);
    t = GetTickCount(); WAIT(pixel(300, 300) == RGB(0x20,0xc0,0x40), 30000); ok(pixel(300, 300) == RGB(0x20,0xc0,0x40), "drawn on the screen: %06lx, %lu ms later", pixel(300, 300), GetTickCount() - t);
    if (argc > 1 && argv[1][0] == 'c') goto done;
    ok(!wcscmp(ev(L"1+1"), L"2"), "eval"); ok(!wcscmp(ev(L"early"), L"loading"), "document script ran first"); ok(!wcsncmp(ev(L"boom()"), L"hr 80020009", 11), "a script's error");
    b = NULL; p_eval(web, L"({a:[1,null,'x']})", TRUE, &b); ok(b && !wcscmp(b, L"{\"a\":[1,null,\"x\"]}"), "json %ls", b); b = NULL; p_eval(web, L"undefined", TRUE, &b); ok(b && !wcscmp(b, L"null"), "json undefined %ls", b);
    b = NULL; p_invoke(web, L"join", 2, args, &b); ok(b && !wcscmp(b, L"a-b"), "invoke %ls", b);
    b = p_get_title(web); ok(!wcscmp(b, L"First"), "title %ls", b);
    ok(!wcscmp(ev(L"String(innerWidth)+'x'+innerHeight+'@'+devicePixelRatio"), L"780x500@1"), "size %ls", ev(L"innerWidth+'x'+innerHeight"));
    ok(!wcscmp(ev(L"chrome.webview.hostObjects.sync.obj.n+wobj.n"), L"14"), "host properties"); ok(!wcscmp(ev(L"wobj.add(3,4)"), L"7"), "host method"); ev(L"wobj.n=9"); ok(obj_n == 9, "host property set"); ok(!wcscmp(ev(L"wobj.self.add(1,1)"), L"2"), "host object returned");
    ok(!wcscmp(ev(L"window.waiting='nested';wobj.nest()"), L"nested!"), "app evaluates while a script waits: %ls", ev(L"wobj.nest()")); ok(!wcscmp(ev(L"wobj.callback(x=>x*2+wobj.n)"), L"49"), "app calls a script's function: %ls", ev(L"wobj.callback(x=>x*2+wobj.n)"));
    ok(!wcscmp(ev(L"try{wobj.fail()}catch(e){e.number>>>0}"), L"2147942405"), "host error %ls", ev(L"try{wobj.fail()}catch(e){e.number}"));
    ev(L"chrome.webview.hostObjects.obj.add(5,6).then(v=>{window.async=v})"); waitjs(L"window.async===11", 3000); ok(!wcscmp(ev(L"window.async"), L"11"), "async host method");
    t = GetTickCount(); ev(L"for(let i=0;i<1000;i++)wobj.n"); printf("     1000 host property reads: %lu ms\n", GetTickCount() - t);
    ev(L"chrome.webview.postMessage({k:1})"); WAIT(message[0], 2000); ok(!wcscmp(message, L"{\"k\":1}"), "message out %ls", message); ev(L"external.notify('hey')"); WAIT(notify[0], 2000); ok(!wcscmp(notify, L"hey"), "notify");
    ev(L"chrome.webview.addEventListener('message',e=>{window.got=e.data})"); p_post_message(web, L"{\"z\":[5]}", FALSE); waitjs(L"!!window.got", 2000); ok(!wcscmp(ev(L"got.z[0]"), L"5"), "message in"); p_post_message(web, L"text", TRUE); waitjs(L"got==='text'", 2000); ok(!wcscmp(ev(L"got"), L"text"), "string in");
    ok(!wcscmp(ev(L"alert('a');String(confirm('b'))+prompt('c','d')"), L"trueanswer") && dialogs == 3, "dialogs %d", dialogs);
    if (argc > 1 && argv[1][0] == 'b') goto b;
    /* the mouse */
    click(100, 50); waitjs(L"log.includes('click1')", 2000); ok(!wcscmp(ev(L"log.includes('mousedown0')&&log.includes('click1')"), L"true"), "click: %ls", ev(L"log.join()"));
    ev(L"log.length=0"); click(300, 400); click(300, 400); waitjs(L"log.includes('dblclick0')", 2000); ok(!wcscmp(ev(L"log.includes('dblclick0')"), L"true"), "double click: %ls", ev(L"log.join()"));
    mouse(300, 400, MOUSEEVENTF_RIGHTDOWN, 0); mouse(300, 400, MOUSEEVENTF_RIGHTUP, 0); WAIT(menus, 2000); ok(menus == 1 && !wcscmp(ev(L"log.includes('contextmenu2')"), L"true"), "right click %d", menus);
    mouse(300, 400, MOUSEEVENTF_WHEEL, -120); waitjs(L"scrollY>20", 2000); pump(300); ok(_wtoi(ev(L"scrollY")) > 20, "wheel down scrolls to %ls", ev(L"scrollY")); mouse(300, 400, MOUSEEVENTF_WHEEL, 240); waitjs(L"scrollY===0", 2000); ok(!wcscmp(ev(L"scrollY"), L"0"), "wheel up back");
    mouse(100, 115, 0, 0); pump(150); { CURSORINFO ci = { sizeof(ci) }; GetCursorInfo(&ci); ok(ci.hCursor == LoadCursorW(NULL, (WCHAR *)IDC_IBEAM), "text cursor"); }
    /* keys */
    ev(L"log.length=0"); click(100, 115); press('H'); key(VK_SHIFT, FALSE); press('I'); key(VK_SHIFT, TRUE); press('1'); press(VK_BACK); press('2'); waitjs(L"i.value.length>=3", 2000);
    ok(!wcscmp(ev(L"i.value"), L"hI2"), "typed '%ls'", ev(L"i.value")); ok(!wcscmp(ev(L"log.includes('keydown:I:KeyI')&&log.includes('keydown:Backspace:Backspace')&&log.includes('keyup:2:Digit2')"), L"true"), "key names: %ls", ev(L"log.filter(x=>x[0]=='k').join()"));
    chord(VK_CONTROL, 'A'); chord(VK_CONTROL, 'C'); pump(200); out[0] = 0; if (OpenClipboard(top)) { HANDLE h = GetClipboardData(CF_UNICODETEXT); if (h) lstrcpynW(out, GlobalLock(h), 100); CloseClipboard(); } ok(!wcscmp(out, L"hI2"), "Ctrl+C gives the clipboard '%ls'", out);
    { HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, 32); lstrcpyW(GlobalLock(h), L"pasted \x263a"); GlobalUnlock(h); OpenClipboard(top); EmptyClipboard(); SetClipboardData(CF_UNICODETEXT, h); CloseClipboard(); }
    chord(VK_CONTROL, 'V'); waitjs(L"i.value.startsWith('pas')", 2000); ok(!wcscmp(ev(L"i.value"), L"pasted \x263a"), "Ctrl+V pastes '%ls'", ev(L"i.value")); press(VK_TAB); pump(50); ok(!wcscmp(ev(L"document.activeElement.id"), L"a"), "Tab moves to %ls", ev(L"document.activeElement.id"));
    /* touch, controller */
    ev(L"log.length=0"); p_send_touch(web, tt, 1); p_send_touch(web, tt, 2); tt[1].x += 40; p_send_touch(web, tt, 2); p_send_touch(web, tt, 1); p_send_touch(web, tt, 0); waitjs(L"log.includes('touchend0')", 2000);
    ok(!wcscmp(ev(L"log.filter(x=>x[0]=='t'||x[0]=='p').join()"), L"ptouch,touchstart1,ptouch,touchstart2,touchmove2,touchend1,touchend0"), "touches: %ls", ev(L"log.join()"));
    ev(L"b.focus();log.length=0"); ok(p_gamepad(web, 0x1000, 0, 0, 0, 0), "A"); p_gamepad(web, 0, 0, 0, 0, 0); ok(!wcscmp(ev(L"log.join()"), L"click0"), "A clicks: %ls", ev(L"log.join()")); p_gamepad(web, 2, 0, 0, 0, 0); p_gamepad(web, 0, 0, 0, 0, 0); ok(!wcscmp(ev(L"document.activeElement.id"), L"i"), "down goes to %ls", ev(L"document.activeElement.id"));
    /* new windows, other schemes */
    click(35, 158); WAIT(newwin[0], 2000); ok(!wcscmp(newwin, L"https://example.test/x"), "new window %ls", newwin); newwin[0] = 0; click(135, 158); WAIT(newwin[0], 2000); ok(!wcscmp(newwin, L"mailto:x@y"), "other scheme %ls", newwin);
    /* pictures */
    ok(SUCCEEDED(stream_size(cap, &size, head)) && size > 500 && head[1] == 'P', "capture %lu bytes", size); ok(SUCCEEDED(stream_size(p_print_to_pdf, &size, head)) && !memcmp(head, "%PDF", 4), "pdf %lu bytes", size);
    if (argc > 1 && argv[1][0] == 'a') goto done;
b:
    /* folders, answered requests */
    GetTempPathW(MAX_PATH, tmp); lstrcatW(tmp, L"wvhost"); CreateDirectoryW(tmp, NULL); swprintf(f, MAX_PATH, L"%ls\\Index.html", tmp); write_file(f, "<title>Host</title><a id=d href=file.bin download style='position:absolute;left:10px;top:10px;font-size:40px'>dl</a>"); swprintf(f, MAX_PATH, L"%ls\\file.bin", tmp); write_file(f, "0123456789");
    p_map_host(web, L"app.example", tmp, TRUE); before = starts; ok(go(L"https://app.example/index.html"), "virtual host"); ok(starts == before + 1, "NavigationStarting %d times", starts - before); b = p_get_url(web); ok(!wcscmp(b, L"https://app.example/index.html"), "url %ls", b);
    ok(p_can_go_back(web), "can go back");
    waitjs(L"performance.getEntriesByType('paint').length>0", 15000); pump(200);   /* clicks on a page not yet drawn are ignored */
    click(30, 30); WAIT(downloads, 15000); ok(downloads == 1, "download %d to %ls", downloads, dl); if (dl[0]) { HANDLE h = CreateFileW(dl, GENERIC_READ, 1, NULL, OPEN_EXISTING, 0, NULL); ok(GetFileSize(h, NULL) == 10, "its size %lu", GetFileSize(h, NULL)); CloseHandle(h); DeleteFileW(dl); }
    before = starts; cancel_next = TRUE; i = completed; p_navigate(web, L"https://app.example/file.bin", NULL, NULL, NULL, 0); WAIT(starts > before, 15000); pump(500); b = p_get_url(web); ok(starts == before + 1 && !wcscmp(b, L"https://app.example/index.html"), "a refused navigation stays at %ls (completed %d)", b, completed - i);
    /* refused only after the app has gone on to another page, which it reaches all the same */
    before = starts; cancel_next = TRUE; p_navigate(web, L"https://app.example/file.bin", NULL, NULL, NULL, 0); Sleep(700); i = go(L"https://app.example/index.html?late"); ok(i && starts == before + 2 && !wcscmp(p_get_url(web), L"https://app.example/index.html?late"), "a late refusal leaves %ls, %d started", p_get_url(web), starts - before);
    ok(go(L"ms-local-stream://x/page.html"), "stream resolver"); ok(!wcscmp(ev(L"fromstream"), L"ms-local-stream:"), "its script");
    p_intercept(web, TRUE); go(L"https://app.example/index.html"); ev(L"fetch('https://answer.test/q').then(async r=>{window.ans=await r.text()+r.status}).catch(e=>{window.ans=String(e)})"); waitjs(L"!!window.ans", 3000); ok(!wcscmp(ev(L"ans"), L"streamed200"), "answered request %ls", ev(L"ans")); p_intercept(web, FALSE);
    ok(!go(L"https://nowhere.invalid/"), "no such host: status %08x, %ls", last_status, url); ev(L"0");
    /* Xbox Live is answered in Wine */
    go(L"https://app.example/index.html"); ev(L"fetch('https://title.mgt.xboxlive.com/titles/default/endpoints?type=1').then(async r=>{window.x=r.status+' '+(await r.text()).length}).catch(e=>{window.x=String(e)})"); waitjs(L"!!window.x", 5000); ok(!wcsncmp(ev(L"window.x"), L"200 ", 4), "fake Xbox Live: %ls", ev(L"window.x"));
    /* cookies */
    { struct uwpweb_cookie c = { L"c1", L"v1", L"app.example", L"/", -1, TRUE, TRUE, 1 }; p_set_cookie(web, &c); } ev(L"document.cookie='c2=v2'"); p_get_cookies(web, L"https://app.example/", &ck, &n); ok(n == 2, "%u cookies", n); p_delete_cookies(web, L"c1", L"https://app.example/", NULL, NULL); p_get_cookies(web, NULL, &ck, &n); ok(n == 1, "%u after deleting one", n);
    /* zoom, size, scripts off, devtools, history */
    p_set_zoom(web, 2.0); waitjs(L"innerWidth===390", 2000); ok(!wcscmp(ev(L"innerWidth"), L"390"), "zoom: width %ls", ev(L"innerWidth")); p_set_zoom(web, 1.0);
    r.right = 510; p_set_bounds(web, &r, TRUE); waitjs(L"innerWidth===500", 2000); ok(!wcscmp(ev(L"innerWidth"), L"500"), "resized: %ls", ev(L"innerWidth"));
    b = NULL; p_devtools(web, L"Runtime.evaluate", L"{\"expression\":\"6*7\"}", &b); ok(b && wcsstr(b, L"42"), "devtools %ls", b);
    i = completed; p_go_back(web); WAIT(completed > i, 20000); ok(completed > i, "back to %ls", url);
    /* a page's process dies */
    load(page); before = crashed; i = completed; p_navigate(web, L"about:blank", NULL, NULL, NULL, 0); WAIT(completed > i, 3000); load(page); i = completed; b = NULL; p_devtools(web, L"Page.crash", L"{}", &b); WAIT(crashed > before && completed > i, 8000); ok(crashed == before + 1, "crash told"); ok(completed > i && !wcscmp(ev(L"join(1,2)"), L"1-2"), "loaded again");
    { struct uwpweb *second = p_create_ex(top, cb, NULL, NULL), *first = web; web = second; ok(load(L"<title>2</title>"), "a second view"); p_destroy(second); web = first; ok(!wcscmp(ev(L"join(1,2)"), L"1-2"), "the first still works"); }
done:
    p_destroy(web); pump(200); printf("%d ok, %d failed, %lu ms\n", good, bad, GetTickCount() - t0); return bad;
}
