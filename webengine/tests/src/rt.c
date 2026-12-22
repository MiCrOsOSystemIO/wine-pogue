/* the WebView2 runtime through an app's own WebView2Loader.dll: rt.exe LOADER */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <stdio.h>
#include <shlwapi.h>
#include "webview2.h"
#include <ole2.h>
static int oks, fails;
#define ok(c, ...) do { if (c) oks++; else { fails++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fflush(stdout); } } while (0)
typedef HRESULT (*fn)(void *a, void *b);
struct h { const void *v; fn f; int n; void *p; HRESULT hr; WCHAR s[2000]; };
static HRESULT WINAPI QI(void *t, REFIID i, void **o) { *o = t; return S_OK; }
static ULONG WINAPI RF(void *t) { return 2; }
static HRESULT WINAPI I2(struct h *h, void *a, void *b) { h->n++; h->hr = (HRESULT)(ULONG_PTR)a; h->p = b; return h->f ? h->f(a, b) : S_OK; }
static HRESULT WINAPI I1(struct h *h, HRESULT a) { h->n++; h->hr = a; return S_OK; }
static HRESULT WINAPI IS(struct h *h, HRESULT a, const WCHAR *s) { h->n++; h->hr = a; lstrcpynW(h->s, s ? s : L"(null)", 2000); return S_OK; }
static HRESULT WINAPI IO(struct h *h, HRESULT a, IUnknown *o) { h->n++; h->hr = a; if (o) IUnknown_AddRef(o); h->p = o; return S_OK; }
static const void *V2[] = { QI, RF, RF, I2 }, *V1[] = { QI, RF, RF, I1 }, *VS[] = { QI, RF, RF, IS }, *VO[] = { QI, RF, RF, IO };
static void pump(DWORD ms) { DWORD s = GetTickCount(); MSG m; do { while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } MsgWaitForMultipleObjects(0, NULL, FALSE, 5, QS_ALLINPUT); } while (GetTickCount() - s < ms); }
#define WAIT(c, ms) do { DWORD s_ = GetTickCount(); while (!(c) && GetTickCount() - s_ < (ms)) pump(5); } while (0)
static ICoreWebView2Environment13 *env; static ICoreWebView2Controller4 *ctl; static ICoreWebView2_22 *wv; static ICoreWebView2Environment *env0;
static WCHAR trace[4000], msg[2000], fmsg[500], uri[500]; static int newwin, reqs, resps, downs, exited, menus, auths, accel, perms, dlgs; static HWND hwnd; static int mode;
static void add(const WCHAR *s) { if (lstrlenW(trace) < 3800) lstrcatW(trace, s); }
static HRESULT on_start(void *s, void *a) { UINT64 id; ICoreWebView2HttpRequestHeaders *h; add(L"S"); ICoreWebView2NavigationStartingEventArgs_get_NavigationId((ICoreWebView2NavigationStartingEventArgs *)a, &id); ICoreWebView2NavigationStartingEventArgs_get_RequestHeaders((ICoreWebView2NavigationStartingEventArgs *)a, &h); ICoreWebView2HttpRequestHeaders_SetHeader(h, L"X-App", L"yes"); ICoreWebView2HttpRequestHeaders_Release(h); if (mode == 1) ICoreWebView2NavigationStartingEventArgs_put_Cancel((ICoreWebView2NavigationStartingEventArgs *)a, TRUE); return S_OK; }
static HRESULT on_src(void *s, void *a) { BOOL n; ICoreWebView2SourceChangedEventArgs_get_IsNewDocument((ICoreWebView2SourceChangedEventArgs *)a, &n); add(n ? L"U" : L"u"); return S_OK; }
static HRESULT on_load(void *s, void *a) { add(L"L"); return S_OK; }
static HRESULT on_dom(void *s, void *a) { add(L"D"); return S_OK; }
static int done; static BOOL good; static COREWEBVIEW2_WEB_ERROR_STATUS err;
static HRESULT on_done(void *s, void *a) { add(L"C"); done++; ICoreWebView2NavigationCompletedEventArgs_get_IsSuccess((ICoreWebView2NavigationCompletedEventArgs *)a, &good); ICoreWebView2NavigationCompletedEventArgs_get_WebErrorStatus((ICoreWebView2NavigationCompletedEventArgs *)a, &err); return S_OK; }
static HRESULT on_msg(void *s, void *a) { WCHAR *w = NULL; ICoreWebView2WebMessageReceivedEventArgs_get_WebMessageAsJson((ICoreWebView2WebMessageReceivedEventArgs *)a, &w); if (w) lstrcpynW(msg, w, 2000); CoTaskMemFree(w); return S_OK; }
static HRESULT on_fmsg(void *s, void *a) { WCHAR *w = NULL; ICoreWebView2WebMessageReceivedEventArgs_TryGetWebMessageAsString((ICoreWebView2WebMessageReceivedEventArgs *)a, &w); if (w) lstrcpynW(fmsg, w, 500); CoTaskMemFree(w); return S_OK; }
static ICoreWebView2Frame2 *frame; static struct h hfm = { V2, on_fmsg }, hfd = { V2 };
static HRESULT on_frame(void *s, void *a) { ICoreWebView2Frame *f; EventRegistrationToken t; ICoreWebView2FrameCreatedEventArgs_get_Frame((ICoreWebView2FrameCreatedEventArgs *)a, &f); if (!frame) { ICoreWebView2Frame_QueryInterface(f, &IID_ICoreWebView2Frame2, (void **)&frame); ICoreWebView2Frame2_add_WebMessageReceived(frame, (void *)&hfm, &t); ICoreWebView2Frame2_add_Destroyed(frame, (void *)&hfd, &t); } ICoreWebView2Frame_Release(f); return S_OK; }
static HRESULT on_req(void *s, void *a) {
  ICoreWebView2WebResourceRequestedEventArgs *e = a; ICoreWebView2WebResourceRequest *r; ICoreWebView2WebResourceResponse *p; WCHAR *u = NULL; const char *b = "<title>served</title><body>hello from the app";
  reqs++; ICoreWebView2WebResourceRequestedEventArgs_get_Request(e, &r); ICoreWebView2WebResourceRequest_get_Uri(r, &u); lstrcpynW(uri, u, 500);
  if (StrStrW(u, L"dl.bin")) b = "0123456789";
  { ICoreWebView2HttpRequestHeaders *h; WCHAR *v = NULL; if (StrStrW(u, L"served")) { ICoreWebView2WebResourceRequest_get_Headers(r, &h); ok(ICoreWebView2HttpRequestHeaders_GetHeader(h, L"X-App", &v) == S_OK && !lstrcmpW(v, L"yes"), "the header the app added: %ls", v ? v : L"-"); CoTaskMemFree(v); ICoreWebView2HttpRequestHeaders_Release(h); } }
  IStream *st = SHCreateMemStream((BYTE *)b, strlen(b));
  ICoreWebView2Environment_CreateWebResourceResponse(env0, st, 200, L"OK", StrStrW(u, L"dl.bin") ? L"Content-Type: application/octet-stream\r\nContent-Disposition: attachment; filename=got.bin" : L"Content-Type: text/html\r\nSet-Cookie: srv=1\r\nX-B: c", &p);
  ICoreWebView2WebResourceRequestedEventArgs_put_Response(e, p); ICoreWebView2WebResourceResponse_Release(p); IStream_Release(st); ICoreWebView2WebResourceRequest_Release(r); CoTaskMemFree(u); return S_OK; }
static ICoreWebView2WebResourceResponseView *respview;
static HRESULT on_resp(void *s, void *a) { resps++; if (!respview) ICoreWebView2WebResourceResponseReceivedEventArgs_get_Response((ICoreWebView2WebResourceResponseReceivedEventArgs *)a, &respview); return S_OK; }
static ICoreWebView2Controller *ctl2; static ICoreWebView2 *wv2; static struct h hc2 = { VO };
static ICoreWebView2NewWindowRequestedEventArgs *nwa; static ICoreWebView2Deferral *nwd;
static HRESULT on_new(void *s, void *a) { ICoreWebView2WindowFeatures *f; UINT32 w = 0; newwin++; nwa = a; ICoreWebView2NewWindowRequestedEventArgs_AddRef(nwa); ICoreWebView2NewWindowRequestedEventArgs_GetDeferral(nwa, &nwd); ICoreWebView2NewWindowRequestedEventArgs_get_WindowFeatures(nwa, &f); ICoreWebView2WindowFeatures_get_Width(f, &w); ok(w == 300, "width %u", w); ICoreWebView2WindowFeatures_Release(f); return S_OK; }
static WCHAR dlpath[MAX_PATH]; static ICoreWebView2DownloadOperation *dl;
static HRESULT on_dl(void *s, void *a) { ICoreWebView2DownloadStartingEventArgs *e = a; downs++; ok(ICoreWebView2DownloadStartingEventArgs_put_ResultFilePath(e, dlpath) == S_OK, "path"); ICoreWebView2DownloadStartingEventArgs_put_Handled(e, TRUE); ICoreWebView2DownloadStartingEventArgs_get_DownloadOperation(e, &dl); return S_OK; }
static HRESULT on_dlg(void *s, void *a) { ICoreWebView2ScriptDialogOpeningEventArgs *e = a; dlgs++; ICoreWebView2ScriptDialogOpeningEventArgs_put_ResultText(e, L"typed"); ICoreWebView2ScriptDialogOpeningEventArgs_Accept(e); return S_OK; }
static HRESULT on_perm(void *s, void *a) { perms++; ICoreWebView2PermissionRequestedEventArgs_put_State((ICoreWebView2PermissionRequestedEventArgs *)a, COREWEBVIEW2_PERMISSION_STATE_DENY); return S_OK; }
static HRESULT on_exit_(void *s, void *a) { exited++; return S_OK; }
static HRESULT on_acc(void *s, void *a) { accel++; return S_OK; }
static HRESULT on_menu(void *s, void *a) { ICoreWebView2ContextMenuItemCollection *c; UINT32 n = 0; menus++; ICoreWebView2ContextMenuRequestedEventArgs_get_MenuItems((ICoreWebView2ContextMenuRequestedEventArgs *)a, &c); ICoreWebView2ContextMenuItemCollection_get_Count(c, &n); ok(n > 4, "%u menu items", n); ICoreWebView2ContextMenuItemCollection_Release(c); ICoreWebView2ContextMenuRequestedEventArgs_put_Handled((ICoreWebView2ContextMenuRequestedEventArgs *)a, TRUE); return S_OK; }
static struct h ev; static const WCHAR *js(const WCHAR *c) { ev.v = VS; ev.n = 0; lstrcpyW(ev.s, L"(none)"); HRESULT hr = ICoreWebView2_22_ExecuteScript(wv, c, (void *)&ev); if (hr) printf("ExecuteScript %#lx\n", hr); WAIT(ev.n, 15000); return ev.s; }
static BOOL load(const WCHAR *h) { int n = done; ICoreWebView2_22_NavigateToString(wv, h); WAIT(done > n, 15000); return done > n && good; }
static BOOL go(const WCHAR *u) { int n = done; HRESULT hr = ICoreWebView2_22_Navigate(wv, u); if (hr) return FALSE; WAIT(done > n, 15000); return done > n && good; }
static void until(const WCHAR *c, const WCHAR *v) { DWORD s = GetTickCount(); while (GetTickCount() - s < 8000 && lstrcmpW(js(c), v)) pump(20); }
/* a host object */
static ULONG WINAPI o_r(IDispatch *d) { return 2; } static HRESULT WINAPI o_qi(IDispatch *d, REFIID i, void **o) { if (IsEqualGUID(i, &IID_IUnknown) || IsEqualGUID(i, &IID_IDispatch)) { *o = d; return S_OK; } *o = NULL; return E_NOINTERFACE; }
static HRESULT WINAPI o_c(IDispatch *d, UINT *c) { *c = 0; return S_OK; } static HRESULT WINAPI o_ti(IDispatch *d, UINT a, LCID l, ITypeInfo **t) { return E_NOTIMPL; }
static HRESULT WINAPI o_id(IDispatch *d, REFIID i, OLECHAR **n, UINT c, LCID l, DISPID *id) { if (!lstrcmpW(n[0], L"add")) { *id = 1; return S_OK; } *id = -1; return DISP_E_UNKNOWNNAME; }
static HRESULT WINAPI o_in(IDispatch *d, DISPID id, REFIID i, LCID l, WORD f, DISPPARAMS *p, VARIANT *r, EXCEPINFO *e, UINT *ae) { if (id != 1 || !(f & DISPATCH_METHOD) || p->cArgs != 2) return DISP_E_MEMBERNOTFOUND; VARIANT a, b; VariantInit(&a); VariantInit(&b); VariantChangeType(&a, &p->rgvarg[0], 0, VT_I4); VariantChangeType(&b, &p->rgvarg[1], 0, VT_I4); if (r) { V_VT(r) = VT_I4; V_I4(r) = V_I4(&a) + V_I4(&b); } return S_OK; }
static IDispatchVtbl ov = { o_qi, o_r, o_r, o_c, o_ti, o_id, o_in }; static IDispatch host = { &ov };
#define ON(name, f) do { static struct h x_ = { V2, f }; EventRegistrationToken t_; ok(ICoreWebView2_22_add_##name(wv, (void *)&x_, &t_) == S_OK, #name); } while (0)
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }
static void key(HWND h, UINT vk) { UINT sc = MapVirtualKeyW(vk, 0); PostMessageW(h, WM_KEYDOWN, vk, 1 | sc << 16); PostMessageW(h, WM_KEYUP, vk, 1 | sc << 16 | 3u << 30); }
int main(int argc, char **argv)
{
  HMODULE m; HRESULT (WINAPI *create)(const WCHAR *, const WCHAR *, void *, void *); HRESULT (WINAPI *ver)(const WCHAR *, WCHAR **); WCHAR *s = NULL; RECT rc = { 0, 0, 800, 600 }; EventRegistrationToken tok; UINT32 n; DWORD t0; HRESULT hr; static struct h he = { VO }, hc = { VO };
  CoInitializeEx(NULL, COINIT_APARTMENTTHREADED); WNDCLASSW wc = { 0 }; wc.lpfnWndProc = wp; wc.lpszClassName = L"rt"; RegisterClassW(&wc); hwnd = CreateWindowW(L"rt", L"rt", WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 820, 640, 0, 0, 0, 0);
  m = LoadLibraryA(argv[1]); ok(m != NULL, "loader"); create = (void *)GetProcAddress(m, "CreateCoreWebView2EnvironmentWithOptions"); ver = (void *)GetProcAddress(m, "GetAvailableCoreWebView2BrowserVersionString");
  hr = ver(NULL, &s); ok(hr == S_OK && s, "version %#lx", hr); printf("version %ls\n", s ? s : L"-");
  t0 = GetTickCount(); hr = create(NULL, L"C:\\rtdata", NULL, &he); ok(hr == S_OK, "create %#lx", hr); WAIT(he.n, 15000); ok(he.hr == S_OK && he.p, "environment %#lx", he.hr); if (!he.p) { printf("%d ok, %d failed\n", oks, fails); return 1; }
  env0 = he.p; ok(ICoreWebView2Environment_QueryInterface(env0, &IID_ICoreWebView2Environment13, (void **)&env) == S_OK, "environment 13");
  { static struct h x = { V2, on_exit_ }; ICoreWebView2Environment13_add_BrowserProcessExited(env, (void *)&x, &tok); }
  hr = ICoreWebView2Environment13_CreateCoreWebView2Controller(env, hwnd, (void *)&hc); ok(hr == S_OK && !hc.n, "controller %#lx, called %d", hr, hc.n); WAIT(hc.n, 20000); ok(hc.hr == S_OK && hc.p, "controller %#lx", hc.hr); if (!hc.p) return 1; printf("environment and controller in %lu ms\n", GetTickCount() - t0);
  ICoreWebView2Controller_QueryInterface((ICoreWebView2Controller *)hc.p, &IID_ICoreWebView2Controller4, (void **)&ctl); { ICoreWebView2 *b = NULL; ICoreWebView2Controller4_get_CoreWebView2(ctl, &b); ok(ICoreWebView2_QueryInterface(b, &IID_ICoreWebView2_22, (void **)&wv) == S_OK, "webview 22"); }
  ok(ICoreWebView2Controller4_put_Bounds(ctl, rc) == S_OK, "bounds");
  ON(NavigationStarting, on_start); ON(SourceChanged, on_src); ON(ContentLoading, on_load); ON(DOMContentLoaded, on_dom); ON(NavigationCompleted, on_done); ON(WebMessageReceived, on_msg); ON(FrameCreated, on_frame); ON(WebResourceRequested, on_req); ON(NewWindowRequested, on_new); ON(DownloadStarting, on_dl); ON(ScriptDialogOpening, on_dlg); ON(PermissionRequested, on_perm); ON(ContextMenuRequested, on_menu);
  { static struct h x = { V2, on_acc }; ICoreWebView2Controller4_add_AcceleratorKeyPressed(ctl, (void *)&x, &tok); }
  ok(ICoreWebView2_22_Navigate(wv, L"nonsense") == E_INVALIDARG, "a bad address");
  { static struct h x = { VS }; ICoreWebView2_22_AddScriptToExecuteOnDocumentCreated(wv, L"window.early = document.readyState", (void *)&x); WAIT(x.n, 5000); ok(x.n && x.hr == S_OK && x.s[0], "script id %ls", x.s); }
  { VARIANT v; V_VT(&v) = VT_DISPATCH; V_DISPATCH(&v) = &host; ok(ICoreWebView2_22_AddHostObjectToScript(wv, L"calc", &v) == S_OK, "host object"); }
  t0 = GetTickCount(); ok(load(L"<title>one</title><body>text<script>chrome.webview.postMessage({a:1})</script>"), "string page"); printf("first page %lu ms, events %ls\n", GetTickCount() - t0, trace); ok(!lstrcmpW(trace, L"SULDC") || !lstrcmpW(trace, L"SLUDC"), "events %ls", trace);
  ok(!lstrcmpW(js(L"1+1"), L"2"), "script: %ls", ev.s); ok(!lstrcmpW(js(L"early"), L"\"loading\""), "early: %ls", ev.s); ok(!lstrcmpW(js(L"({x:[1,'\u00e9']})"), L"{\"x\":[1,\"\u00e9\"]}"), "json: %ls", ev.s); ok(!lstrcmpW(js(L"throw 1"), L"null"), "throws: %ls", ev.s);
  WAIT(msg[0], 3000); ok(!lstrcmpW(msg, L"{\"a\":1}"), "message %ls", msg); ICoreWebView2_22_get_DocumentTitle(wv, &s); ok(!lstrcmpW(s, L"one"), "title %ls", s);
  js(L"chrome.webview.hostObjects.calc.add(2,40).then(v=>window.sum=v),0"); until(L"window.sum", L"42"); ok(!lstrcmpW(ev.s, L"42"), "host: %ls", ev.s); ok(!lstrcmpW(js(L"chrome.webview.hostObjects.sync.calc.add(1,2)"), L"3"), "sync host: %ls", ev.s);
  js(L"chrome.webview.addEventListener('message',e=>window.got=JSON.stringify(e.data)),0"); ICoreWebView2_22_PostWebMessageAsJson(wv, L"{\"b\":2}"); until(L"window.got", L"\"{\\\"b\\\":2}\""); ok(StrStrW(ev.s, L"b") != NULL, "to the page: %ls", ev.s);
  { static struct h x = { VO }; ICoreWebView2ExecuteScriptResult *r; ICoreWebView2ScriptException *e = NULL; BOOL g = 9; WCHAR *t = NULL; ICoreWebView2_22_ExecuteScriptWithResult(wv, L"null.x", (void *)&x); WAIT(x.n, 5000); r = x.p; if (r) { ICoreWebView2ExecuteScriptResult_get_Succeeded(r, &g); ICoreWebView2ExecuteScriptResult_get_Exception(r, &e); if (e) ICoreWebView2ScriptException_get_Name(e, &t); } ok(r && !g && t && !lstrcmpW(t, L"TypeError"), "exception %ls", t ? t : L"-"); }
  /* requests the app answers */
  ok(ICoreWebView2_22_AddWebResourceRequestedFilter(wv, L"https://app.test/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL) == S_OK, "filter");
  { static struct h x = { V2, on_resp }; ICoreWebView2_22_add_WebResourceResponseReceived(wv, (void *)&x, &tok); }
  trace[0] = 0; ok(go(L"https://app.test/served?x=1"), "served page, error %d", err); ok(!lstrcmpW(js(L"document.body.innerText"), L"\"hello from the app\""), "served: %ls (%d requests)", ev.s, reqs); ok(!lstrcmpW(trace, L"SULDC") || !lstrcmpW(trace, L"SLUDC"), "events %ls", trace);
  WAIT(resps, 3000); ok(resps > 0, "responses"); if (respview) { static struct h x = { VO }; INT32 st = 0; char b[64] = ""; ICoreWebView2WebResourceResponseView_get_StatusCode(respview, &st); ICoreWebView2WebResourceResponseView_GetContent(respview, (void *)&x); WAIT(x.n, 5000); if (x.p) IStream_Read((IStream *)x.p, b, 60, NULL); ok(st == 200 && strstr(b, "served"), "content %d %#lx %s", (int)st, x.hr, b); }
  js(L"location.hash='#z'"); pump(300); ok(trace[lstrlenW(trace) - 1] == 'u' || StrStrW(trace, L"u"), "same document: %ls", trace);
  /* cookies */
  { ICoreWebView2CookieManager *cm; ICoreWebView2Cookie *c, *g; static struct h x = { VO }; WCHAR *nm = NULL; ICoreWebView2_22_get_CookieManager(wv, &cm); ICoreWebView2CookieManager_CreateCookie(cm, L"mine", L"v1", L"app.test", L"/", &c); ok(ICoreWebView2CookieManager_AddOrUpdateCookie(cm, c) == S_OK, "cookie"); until(L"document.cookie.includes('mine=v1')", L"true"); ok(!lstrcmpW(ev.s, L"true"), "document.cookie");
    ICoreWebView2CookieManager_GetCookies(cm, L"https://app.test/", (void *)&x); WAIT(x.n, 5000); n = 0; if (x.p) ICoreWebView2CookieList_get_Count((ICoreWebView2CookieList *)x.p, &n); ok(n >= 1, "%u cookies", n); if (n) { ICoreWebView2CookieList_GetValueAtIndex((ICoreWebView2CookieList *)x.p, 0, &g); ICoreWebView2Cookie_get_Name(g, &nm); printf("cookies %u, first %ls\n", n, nm); } ICoreWebView2CookieManager_DeleteAllCookies(cm); until(L"document.cookie", L"\"\""); ok(!lstrcmpW(ev.s, L"\"\""), "cookies left %ls", ev.s); }
  /* frames */
  js(L"{const f=document.createElement('iframe');f.name='inner';f.src='https://app.test/inner';document.body.append(f)}"); WAIT(frame, 5000); ok(frame != NULL, "frame"); if (frame) { static struct h x = { VS }; WCHAR *nm; ICoreWebView2Frame2_get_Name(frame, &nm); ok(!lstrcmpW(nm, L"inner"), "name %ls", nm); pump(400); ICoreWebView2Frame2_ExecuteScript(frame, L"chrome.webview.postMessage('from inside'),location.pathname", (void *)&x); WAIT(x.n && fmsg[0], 5000); ok(!lstrcmpW(x.s, L"\"/inner\""), "in the frame: %ls", x.s); ok(!lstrcmpW(fmsg, L"from inside"), "frame's message %ls", fmsg);
    { VARIANT v; const WCHAR *o = L"https://app.test"; V_VT(&v) = VT_DISPATCH; V_DISPATCH(&v) = &host; hr = ICoreWebView2Frame2_AddHostObjectToScriptWithOrigins(frame, L"fc", &v, 1, &o); ok(hr == S_OK, "frame host %#lx", hr); x.n = 0; pump(200); ICoreWebView2Frame2_ExecuteScript(frame, L"chrome.webview.hostObjects.sync.fc.add(3,4)", (void *)&x); WAIT(x.n, 5000); ok(!lstrcmpW(x.s, L"7"), "frame's host object %ls", x.s); }
    js(L"document.querySelector('iframe').remove()"); WAIT(hfd.n, 5000); ok(hfd.n == 1, "destroyed %d", hfd.n); }
  /* developer tools */
  { static struct h x = { VS }, y = { V2 }; ICoreWebView2DevToolsProtocolEventReceiver *r; ICoreWebView2_22_CallDevToolsProtocolMethod(wv, L"Runtime.evaluate", L"{\"expression\":\"6*7\"}", (void *)&x); WAIT(x.n, 5000); ok(x.hr == S_OK && StrStrW(x.s, L"42"), "devtools %#lx %ls", x.hr, x.s); ICoreWebView2_22_GetDevToolsProtocolEventReceiver(wv, L"Runtime.consoleAPICalled", &r); ICoreWebView2DevToolsProtocolEventReceiver_add_DevToolsProtocolEventReceived(r, (void *)&y, &tok); x.n = 0; ICoreWebView2_22_CallDevToolsProtocolMethod(wv, L"Runtime.enable", L"{}", (void *)&x); WAIT(x.n, 5000); js(L"console.log('hi')"); WAIT(y.n, 5000); ok(y.n > 0, "devtools event"); x.n = 0; ICoreWebView2_22_CallDevToolsProtocolMethod(wv, L"No.such", L"{}", (void *)&x); WAIT(x.n, 5000); ok(FAILED(x.hr), "no such method %#lx", x.hr); }
  /* pictures and paper */
  { static struct h x = { V1 }, y = { V2 }; IStream *st = SHCreateMemStream(NULL, 0); STATSTG g = { 0 }; ICoreWebView2_22_CapturePreview(wv, COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, st, (void *)&x); WAIT(x.n, 8000); IStream_Stat(st, &g, 1); ok(x.hr == S_OK && g.cbSize.QuadPart > 500, "capture %#lx %lu", x.hr, g.cbSize.LowPart); DeleteFileW(L"C:\\rt.pdf"); ICoreWebView2_22_PrintToPdf(wv, L"C:\\rt.pdf", NULL, (void *)&y); WAIT(y.n, 10000); ok(y.p && GetFileAttributesW(L"C:\\rt.pdf") != INVALID_FILE_ATTRIBUTES, "pdf %#lx", y.hr); }
  /* a download */
  lstrcpyW(dlpath, L"C:\\rt-dl.bin"); DeleteFileW(dlpath); js(L"{const a=document.createElement('a');a.href='https://app.test/dl.bin';document.body.append(a);a.click()}"); WAIT(downs, 6000); ok(downs == 1, "download"); if (dl) { COREWEBVIEW2_DOWNLOAD_STATE st = 0; DWORD z = GetTickCount(); while (GetTickCount() - z < 6000 && st != COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED) { pump(20); ICoreWebView2DownloadOperation_get_State(dl, &st); } HANDLE f = CreateFileW(dlpath, GENERIC_READ, 7, 0, OPEN_EXISTING, 0, 0); ok(st == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED && GetFileSize(f, 0) == 10, "downloaded, state %d, %lu bytes", st, GetFileSize(f, 0)); CloseHandle(f); }
  /* dialogs by the app */
  { ICoreWebView2Settings *st; ICoreWebView2_22_get_Settings(wv, &st); ICoreWebView2Settings_put_AreDefaultScriptDialogsEnabled(st, FALSE); pump(100); ok(!lstrcmpW(js(L"prompt('q','d')"), L"\"typed\""), "prompt %ls, %d", ev.s, dlgs); }
  /* a permission */
  js(L"navigator.geolocation.getCurrentPosition(()=>{},e=>window.geo=e.code)"); until(L"window.geo", L"1"); ok(perms == 1 && !lstrcmpW(ev.s, L"1"), "permission %d %ls", perms, ev.s);
  /* a window of its own */
  js(L"void(window.kid=window.open('https://app.test/kid','kid','width=300,height=200'))"); WAIT(newwin, 5000); ok(newwin == 1, "new window"); if (nwa) { ICoreWebView2Environment13_CreateCoreWebView2Controller(env, hwnd, (void *)&hc2); WAIT(hc2.n, 10000); ctl2 = hc2.p; if (ctl2) { ICoreWebView2Controller_get_CoreWebView2(ctl2, &wv2); ok(ICoreWebView2NewWindowRequestedEventArgs_put_NewWindow(nwa, wv2) == S_OK, "put_NewWindow"); ICoreWebView2NewWindowRequestedEventArgs_put_Handled(nwa, TRUE); } ICoreWebView2Deferral_Complete(nwd); ICoreWebView2NewWindowRequestedEventArgs_Release(nwa); { static struct h x = { VS }; DWORD z = GetTickCount(); while (GetTickCount() - z < 8000 && lstrcmpW(x.s, L"[true,\"kid\"]")) { int k = x.n; pump(50); ICoreWebView2_ExecuteScript(wv2, L"[!!window.opener,window.name]", (void *)&x); WAIT(x.n > k, 3000); } ok(!lstrcmpW(x.s, L"[true,\"kid\"]"), "the new window: %ls", x.s); } }
  /* input: keys, zoom, menu */
  { HWND c = GetWindow(hwnd, GW_CHILD); double z = 0; while (c && !IsWindowVisible(c)) c = GetWindow(c, GW_HWNDNEXT); ICoreWebView2Controller4_MoveFocus(ctl, COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC); js(L"document.body.innerHTML='<input id=i>';i.focus();onkeydown=e=>{window.k=(window.k||'')+e.key}"); { int d = done; key(c, VK_F5); WAIT(done > d, 6000); ok(done > d && accel > 0, "F5 reloads (%d accelerator keys)", accel); } ICoreWebView2Controller4_put_ZoomFactor(ctl, 1.5); until(L"Math.round(devicePixelRatio*10)", L"15"); ok(!lstrcmpW(ev.s, L"15"), "zoom %ls", ev.s); ICoreWebView2Controller4_get_ZoomFactor(ctl, &z); ok(z == 1.5, "zoom %f", z); PostMessageW(c, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(300, 300)); PostMessageW(c, WM_RBUTTONUP, 0, MAKELPARAM(300, 300)); WAIT(menus, 6000); ok(menus == 1, "menu %d", menus); }
  /* processes, profile */
  { ICoreWebView2ProcessInfoCollection *pi; ICoreWebView2Profile *p; ICoreWebView2Profile7 *p7; static struct h x = { V1 }; UINT32 pid = 0; n = 0; ICoreWebView2Environment13_GetProcessInfos(env, &pi); ICoreWebView2ProcessInfoCollection_get_Count(pi, &n); ICoreWebView2_22_get_BrowserProcessId(wv, &pid); ok(n >= 3 && pid, "%u processes, browser %u", n, pid); ICoreWebView2_22_get_Profile(wv, &p); ICoreWebView2Profile_get_ProfilePath(p, &s); ok(StrStrIW(s, L"rtdata\\EBWebView\\Default") != NULL, "profile %ls", s); ok(ICoreWebView2Profile_QueryInterface(p, &IID_ICoreWebView2Profile7, (void **)&p7) == S_OK, "profile 7"); ICoreWebView2Profile7_ClearBrowsingDataAll(p7, (void *)&x); WAIT(x.n, 10000); ok(x.n && x.hr == S_OK, "clear data %#lx", x.hr); }
  /* shared memory */
  { ICoreWebView2SharedBuffer *b; BYTE *d; ok(ICoreWebView2Environment13_CreateSharedBuffer(env, 64, &b) == S_OK, "buffer"); ICoreWebView2SharedBuffer_get_Buffer(b, &d); d[0] = 5; js(L"chrome.webview.addEventListener('sharedbufferreceived',e=>{const b=e.getBuffer(),a=new Uint8Array(b);window.sb=a[0]+e.additionalData.k;a[1]=77;chrome.webview.releaseBuffer(b)}),0"); hr = ICoreWebView2_22_PostSharedBufferToScript(wv, b, COREWEBVIEW2_SHARED_BUFFER_ACCESS_READ_WRITE, L"{\"k\":2}"); ok(hr == S_OK, "post buffer %#lx", hr); until(L"window.sb", L"7"); ok(!lstrcmpW(ev.s, L"7"), "buffer in the page %ls", ev.s); WAIT(d[1] == 77, 3000); ok(d[1] == 77, "written back %d", d[1]); }
  /* refused and failed */
  mode = 1; ok(!go(L"https://app.test/no") && err == COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED, "cancelled: %d", err); mode = 0; ok(!go(L"https://nowhere.invalid/") && !good, "no such host: %d", err); printf("no such host: status %d\n", err); pump(300); ok(StrStrW(js(L"document.title"), L"reached") != NULL, "error page %ls", ev.s);
  t0 = GetTickCount(); if (ctl2) ICoreWebView2Controller_Close(ctl2); ICoreWebView2Controller4_Close(ctl); WAIT(exited, 5000); ok(exited == 1, "browser exited %d", exited); ok(ICoreWebView2_22_Navigate(wv, L"https://a.test/") != S_OK, "closed");
  printf("%d ok, %d failed\n", oks, fails); fflush(stdout); return fails != 0;
}
