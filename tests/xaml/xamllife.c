/* Lifetime and idle test for wine-pogue's Windows.UI.Xaml: elements taken out of the window must go when nothing holds
 * them any more, whatever they were bound to or drawn with; a window in which nothing changes must not be drawn again;
 * damaged pictures and markup must fail without harm; a film or sound ends when its element leaves the window. */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "winstring.h"

#include "initguid.h"
#include "roapi.h"
#include "weakreference.h"
#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Foundation_Collections
#include "windows.foundation.h"
#define WIDL_using_Windows_UI
#define WIDL_using_Windows_UI_Core
#include "windows.ui.core.h"
#define WIDL_using_Windows_ApplicationModel_Activation
#include "windows.applicationmodel.activation.h"
#define WIDL_using_Windows_UI_Text
#define WIDL_using_Windows_UI_Xaml
#define WIDL_using_Windows_UI_Xaml_Controls
#define WIDL_using_Windows_UI_Xaml_Controls_Primitives
#define WIDL_using_Windows_UI_Xaml_Media
#define WIDL_using_Windows_UI_Xaml_Markup
#define WIDL_using_Windows_UI_Xaml_Input
#include "windows.ui.xaml.h"

static int failures, checks;

#define check(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } \
                              else { printf("ok: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static HSTRING hs(const WCHAR *s)
{
    HSTRING str;
    WindowsCreateString(s, wcslen(s), &str);
    return str;
}

static void *get_factory(const WCHAR *class_name, REFIID iid)
{
    HSTRING name = hs(class_name);
    void *factory = NULL;
    HRESULT hr = RoGetActivationFactory(name, iid, &factory);
    WindowsDeleteString(name);
    if (hr != S_OK) check(0, "factory for %ls, hr %#lx", class_name, hr);
    return factory;
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    while ((INT32)(end - GetTickCount()) > 0)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        MsgWaitForMultipleObjects(0, NULL, FALSE, 5, QS_ALLINPUT);
    }
}

#define NS L" xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\" xmlns:x=\"http://schemas.microsoft.com/winfx/2006/xaml\""

static IInspectable *xaml_load(const WCHAR *text, HRESULT *hr)
{
    IXamlReaderStatics *reader = get_factory(L"Windows.UI.Xaml.Markup.XamlReader", &IID_IXamlReaderStatics);
    IInspectable *object = NULL;
    HSTRING str;

    *hr = E_FAIL;
    if (!reader) return NULL;
    str = hs(text);
    *hr = IXamlReaderStatics_Load(reader, str, &object);
    WindowsDeleteString(str);
    IXamlReaderStatics_Release(reader);
    return object;
}

static IVector_UIElement *children;   /* of the window's Grid */

static void show(IInspectable *object)
{
    IUIElement *ui;
    HRESULT hr;

    IInspectable_QueryInterface(object, &IID_IUIElement, (void **)&ui);
    hr = IVector_UIElement_Append(children, ui);
    if (hr != S_OK) check(0, "Children.Append, hr %#lx", hr);
    IUIElement_Release(ui);
}

/* takes the shown element out and drops the last reference to it; TRUE when it went */
static BOOL gone(IInspectable *object)
{
    IWeakReferenceSource *source = NULL;
    IWeakReference *weak = NULL;
    IInspectable *still = NULL;

    IInspectable_QueryInterface(object, &IID_IWeakReferenceSource, (void **)&source);
    if (!source || FAILED(IWeakReferenceSource_GetWeakReference(source, &weak))) { check(0, "no weak reference"); return FALSE; }
    IWeakReferenceSource_Release(source);
    IVector_UIElement_Clear(children);
    IInspectable_Release(object);
    pump(100);   /* a layout and a frame without it */
    IWeakReference_Resolve(weak, &IID_IInspectable, &still);
    if (still) IInspectable_Release(still);
    IWeakReference_Release(weak);
    return !still;
}

static const struct { const char *what; const WCHAR *xaml; } snippets[] =
{
    { "a plain panel", L"<StackPanel" NS L"><TextBlock Text=\"a\"/><Button Content=\"b\"/></StackPanel>" },
    { "an element whose visual state triggers set its own property",
      L"<Grid" NS L" x:Name=\"Root\" Background=\"Red\"><VisualStateManager.VisualStateGroups><VisualStateGroup><VisualState x:Name=\"Wide\">"
      L"<VisualState.StateTriggers><AdaptiveTrigger MinWindowWidth=\"1\"/></VisualState.StateTriggers>"
      L"<VisualState.Setters><Setter Target=\"Root.Height\" Value=\"50\"/></VisualState.Setters>"
      L"</VisualState></VisualStateGroup></VisualStateManager.VisualStateGroups><TextBlock Text=\"a\"/></Grid>" },
    { "an element bound to itself",
      L"<TextBlock" NS L" FontSize=\"17\" Text=\"{Binding FontSize, RelativeSource={RelativeSource Self}}\"/>" },
    { "an element whose child is bound to it by name",
      L"<Grid" NS L" x:Name=\"Root\" Width=\"120\"><TextBlock Text=\"{Binding Width, ElementName=Root}\"/></Grid>" },
    { "a control whose template is bound to it",
      L"<Button" NS L" Content=\"c\" Tag=\"t\"><Button.Template><ControlTemplate TargetType=\"Button\"><TextBlock "
      L"Text=\"{Binding Tag, RelativeSource={RelativeSource TemplatedParent}}\"/></ControlTemplate></Button.Template></Button>" },
};

static void check_lifetimes(void)
{
    IInspectable *object;
    HRESULT hr;
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(snippets); i++)
    {
        object = xaml_load(snippets[i].xaml, &hr);
        if (!object) { check(0, "loading %s, hr %#lx", snippets[i].what, hr); continue; }
        show(object);
        pump(100);
        check(gone(object), "%s goes when it is taken out", snippets[i].what);
    }
}

/* ElementCompositionPreview.GetElementVisual: the visual doesn't keep the element */
static void check_visual(void)
{
    typedef HRESULT (WINAPI *get_visual_fn)(void *, IInspectable *, IInspectable **);
    static const GUID IID_statics = {0x08c92b38,0xec99,0x4c55,{0xbc,0x85,0xa1,0xc1,0x80,0xb2,0x76,0x46}};
    IInspectable *object, *visual = NULL, *again = NULL;
    IUIElement *ui;
    void *statics;
    HRESULT hr;

    if (!(statics = get_factory(L"Windows.UI.Xaml.Hosting.ElementCompositionPreview", &IID_statics))) return;
    if (!(object = xaml_load(L"<Border" NS L" Width=\"20\" Height=\"20\" Background=\"Red\"/>", &hr))) return;
    show(object);
    IInspectable_QueryInterface(object, &IID_IUIElement, (void **)&ui);
    hr = ((get_visual_fn)(*(void ***)statics)[6])(statics, (IInspectable *)ui, &visual);
    check(hr == S_OK && visual, "GetElementVisual, hr %#lx", hr);
    ((get_visual_fn)(*(void ***)statics)[6])(statics, (IInspectable *)ui, &again);
    check(visual == again, "asked again, the same visual");
    if (again) IInspectable_Release(again);
    IUIElement_Release(ui);
    pump(50);
    check(gone(object), "an element with a composition visual goes, the visual still held");
    if (visual) check(!IInspectable_Release(visual), "and the visual goes with the app's reference");
    IUnknown_Release((IUnknown *)statics);
}

/* a handler that counts its references and calls: any delegate, Invoke is slot 3 */
struct counted { const void *const *vtbl; LONG ref; int calls; };
static HRESULT WINAPI counted_QueryInterface(struct counted *h, REFIID iid, void **out) { InterlockedIncrement(&h->ref); *out = h; return S_OK; }
static ULONG WINAPI counted_AddRef(struct counted *h) { return InterlockedIncrement(&h->ref); }
static ULONG WINAPI counted_Release(struct counted *h) { return InterlockedDecrement(&h->ref); }
static HRESULT WINAPI counted_Invoke(struct counted *h, void *sender, void *args) { h->calls++; return S_OK; }
static const void *const counted_vtbl[] = { counted_QueryInterface, counted_AddRef, counted_Release, counted_Invoke };

static void check_handlers(void)
{
    static struct counted updated = { counted_vtbl, 1, 0 };
    IInspectable *object;
    IFrameworkElement *fe;
    EventRegistrationToken token;
    HRESULT hr;
    int calls;

    if (!(object = xaml_load(L"<Border" NS L" Width=\"20\" Height=\"20\"/>", &hr))) return;
    show(object);
    IInspectable_QueryInterface(object, &IID_IFrameworkElement, (void **)&fe);
    IFrameworkElement_add_LayoutUpdated(fe, (void *)&updated, &token);
    pump(100);
    IFrameworkElement_put_Width(fe, 40);
    pump(100);
    check(updated.calls > 0, "LayoutUpdated is raised (%d)", updated.calls);
    IFrameworkElement_Release(fe);
    check(gone(object), "an element with a LayoutUpdated handler goes");
    check(updated.ref == 1, "and lets go of the handler (%ld references)", updated.ref);
    calls = updated.calls;
    if ((object = xaml_load(L"<Border" NS L" Width=\"30\" Height=\"30\"/>", &hr)))
    {
        show(object);
        pump(100);
        gone(object);
    }
    check(updated.calls == calls, "which hears of no later layout (%d more)", updated.calls - calls);
}

static HWND hwnd;
static WNDPROC window_proc;
static int paints;

static LRESULT CALLBACK count_proc(HWND window, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_PAINT) paints++;
    return CallWindowProcW(window_proc, window, msg, wparam, lparam);
}

static BOOL CALLBACK find_core_hwnd(HWND window, LPARAM lparam)
{
    WCHAR name[32];
    if (!GetClassNameW(window, name, ARRAYSIZE(name)) || wcscmp(name, L"WineCoreWindow")) return TRUE;
    hwnd = window;
    return FALSE;
}

static void check_idle(void)
{
    static const struct { const char *what; const WCHAR *xaml; } idle[] =
    {
        { "a TextBlock", L"<TextBlock" NS L" Text=\"still\"/>" },
        { "a PathIcon", L"<PathIcon" NS L" Data=\"M0,0 L20,0 L20,20 Z\"/>" },
        { "a selected GridViewItem", L"<GridView" NS L" SelectedIndex=\"0\"><GridViewItem Width=\"60\" Height=\"60\">a</GridViewItem></GridView>" },
    };
    IInspectable *object;
    HRESULT hr;
    UINT32 i;
    int j;

    EnumThreadWindows(GetCurrentThreadId(), find_core_hwnd, 0);
    if (hwnd && GetPropW(hwnd, L"WineCoreStage")) hwnd = GetPropW(hwnd, L"WineCoreStage");   /* where XAML draws */
    if (!hwnd) { check(0, "no window"); return; }
    window_proc = (WNDPROC)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)count_proc);
    for (i = 0; i < ARRAYSIZE(idle); i++)
    {
        if (!(object = xaml_load(idle[i].xaml, &hr))) { check(0, "loading %s, hr %#lx", idle[i].what, hr); continue; }
        paints = 0;
        show(object);
        pump(1000);   /* entrance animations */
        check(paints > 0, "%s is drawn (%d times)", idle[i].what, paints);
        paints = 0;
        pump(500);
        check(paints <= 2, "a window showing %s is not drawn again while nothing changes (%d times in 500 ms)", idle[i].what, paints);
        gone(object);
    }
    /* the pointer moving about inside a button changes nothing */
    if ((object = xaml_load(L"<Button" NS L" Width=\"200\" Height=\"100\" HorizontalAlignment=\"Left\" VerticalAlignment=\"Top\" Content=\"b\"/>", &hr)))
    {
        show(object);
        pump(300);
        paints = 0;
        SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(20, 20));
        pump(500);
        check(paints > 0, "the pointer entering a button draws it (%d times)", paints);
        paints = 0;
        for (j = 0; j < 20; j++) { SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(40 + j, 40)); pump(10); }
        check(paints <= 2, "the pointer moving within a button doesn't draw it again (%d times for 20 moves)", paints);
        gone(object);
    }
    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)window_proc);
}

static void check_damaged(void)
{
    static const WCHAR *const references[] = { L"&#65536", L"&#x10000", L"&#65536&#65536&#65536", L"a&#66", L"&#" };
    WCHAR text[200];
    IInspectable *object;
    static BYTE data[4096];
    HRESULT hr;
    HANDLE file;
    DWORD size = 0;
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(references); i++)
    {
        swprintf(text, ARRAYSIZE(text), L"<TextBlock" NS L" Text=\"%ls\"/>", references[i]);
        object = xaml_load(text, &hr);
        check(FAILED(hr) == !object, "an unfinished character reference, %ls, hr %#lx", references[i], hr);
        if (object) IInspectable_Release(object);
    }
    check(HeapValidate(GetProcessHeap(), 0, NULL), "and the heap is whole");

    /* a picture that opens but whose pixels can't be read */
    if ((file = CreateFileW(L"halves.png", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL)) != INVALID_HANDLE_VALUE)
    {
        ReadFile(file, data, sizeof(data), &size, NULL);
        CloseHandle(file);
    }
    if (size < 60) { check(0, "halves.png is missing"); return; }
    for (i = 41; i < size; i++) data[i] = 0xff;   /* after the header and the IDAT chunk's own */
    file = CreateFileW(L"damaged.png", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, data, size, &size, NULL);
    CloseHandle(file);
    for (i = 0; i < 3; i++)
    {
        object = xaml_load(L"<Image" NS L" Stretch=\"None\" Source=\"ms-appx:///damaged.png\"/>", &hr);
        if (!object) { check(0, "loading the Image, hr %#lx", hr); break; }
        show(object);
        pump(100);
        gone(object);
    }
    check(HeapValidate(GetProcessHeap(), 0, NULL), "a damaged picture is shown as nothing, and the heap is whole");
}

/* five seconds of silence, 8 bits, 8000 Hz */
static BOOL write_wave(const WCHAR *path)
{
    static const DWORD header[] = { 0x46464952, 36 + 40000, 0x45564157, 0x20746d66, 16, 0x00010001, 8000, 8000, 0x00080001,
                                    0x61746164, 40000 };
    static BYTE silence[40000];
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD written;
    BOOL ret;

    if (file == INVALID_HANDLE_VALUE) return FALSE;
    memset(silence, 0x80, sizeof(silence));
    ret = WriteFile(file, header, sizeof(header), &written, NULL) && WriteFile(file, silence, sizeof(silence), &written, NULL);
    CloseHandle(file);
    return ret;
}

static MediaElementState media_state(IMediaElement *media)
{
    MediaElementState state = -1;
    IMediaElement_get_CurrentState(media, &state);
    return state;
}

/* waits up to three seconds for a state */
static BOOL media_reaches(IMediaElement *media, MediaElementState state)
{
    DWORD end = GetTickCount() + 3000;
    while (media_state(media) != state && (INT32)(end - GetTickCount()) > 0) pump(50);
    return media_state(media) == state;
}

/* a MediaElement taken out of the tree is closed and can't be played until it is back */
static void check_media(void)
{
    IWindowStatics *statics = get_factory(L"Windows.UI.Xaml.Window", &IID_IWindowStatics);
    WCHAR dir[MAX_PATH], path[MAX_PATH + 16], text[1024], *p;
    IUIElement *content, *other_ui;
    IInspectable *object, *other;
    IMediaElement *media;
    IWindow *window;
    HRESULT hr;

    GetCurrentDirectoryW(ARRAYSIZE(dir), dir);
    swprintf(path, ARRAYSIZE(path), L"%s\\silence.wav", dir);
    if (!write_wave(path)) { check(0, "silence.wav not written"); return; }
    for (p = path; *p; p++) if (*p == '\\') *p = '/';
    swprintf(text, ARRAYSIZE(text), L"<MediaElement" NS L" Source=\"file:///%s\"/>", path);
    object = xaml_load(text, &hr);
    check(hr == S_OK, "a MediaElement with a Source, hr %#lx", hr);
    if (!object) return;
    IInspectable_QueryInterface(object, &IID_IMediaElement, (void **)&media);

    show(object);
    check(media_reaches(media, MediaElementState_Playing), "it plays in the tree, state %d", media_state(media));
    IVector_UIElement_Clear(children);
    pump(200);
    check(media_state(media) == MediaElementState_Closed, "taken out, it is closed, state %d", media_state(media));
    hr = IMediaElement_Play(media);
    pump(300);
    check(hr == S_OK && media_state(media) == MediaElementState_Closed, "Play does nothing there, hr %#lx, state %d", hr, media_state(media));
    show(object);
    check(media_reaches(media, MediaElementState_Playing), "put back, it plays again, state %d", media_state(media));

    /* the window shows something else, then the same content again */
    IWindowStatics_get_Current(statics, &window);
    IWindowStatics_Release(statics);
    IWindow_get_Content(window, &content);
    other = xaml_load(L"<Grid" NS L"/>", &hr);
    IInspectable_QueryInterface(other, &IID_IUIElement, (void **)&other_ui);
    IWindow_put_Content(window, other_ui);
    hr = IMediaElement_Stop(media);
    check(hr == S_OK, "Stop, hr %#lx", hr);
    pump(200);
    hr = IMediaElement_Play(media);
    pump(300);
    check(hr == S_OK && media_state(media) == MediaElementState_Closed, "closed with the window's old content, hr %#lx, state %d", hr, media_state(media));
    IWindow_put_Content(window, content);
    check(media_reaches(media, MediaElementState_Playing), "it plays when the content is back, state %d", media_state(media));

    IUIElement_Release(other_ui);
    IInspectable_Release(other);
    IUIElement_Release(content);
    IWindow_Release(window);
    IMediaElement_Release(media);
    check(gone(object), "a MediaElement goes when it is taken out");
}

static void CALLBACK verify(HWND window, UINT msg, UINT_PTR id, DWORD time)
{
    IApplicationStatics *statics;
    IApplication *app;

    KillTimer(NULL, id);
    check_lifetimes();
    check_visual();
    check_handlers();
    check_idle();
    check_damaged();
    check_media();
    IVector_UIElement_Release(children);
    statics = get_factory(L"Windows.UI.Xaml.Application", &IID_IApplicationStatics);
    IApplicationStatics_get_Current(statics, &app);
    IApplication_Exit(app);
    IApplication_Release(app);
    IApplicationStatics_Release(statics);
}

static void build_tree(IWindow *window)
{
    IInspectable *object;
    IUIElement *ui;
    IPanel *panel;
    HRESULT hr;

    object = xaml_load(L"<Grid" NS L" Background=\"White\"/>", &hr);
    IInspectable_QueryInterface(object, &IID_IPanel, (void **)&panel);
    IPanel_get_Children(panel, &children);
    IPanel_QueryInterface(panel, &IID_IUIElement, (void **)&ui);
    IWindow_put_Content(window, ui);
    IUIElement_Release(ui);
    IPanel_Release(panel);
    IInspectable_Release(object);
}

struct app
{
    IApplicationOverrides IApplicationOverrides_iface;
    IInspectable *inner;
    LONG ref;
};

static struct app *impl_from_overrides(IApplicationOverrides *iface)
{
    return CONTAINING_RECORD(iface, struct app, IApplicationOverrides_iface);
}

static HRESULT WINAPI app_QueryInterface(IApplicationOverrides *iface, REFIID iid, void **out)
{
    struct app *app = impl_from_overrides(iface);
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable) || IsEqualGUID(iid, &IID_IApplicationOverrides))
    {
        *out = &app->IApplicationOverrides_iface;
        InterlockedIncrement(&app->ref);
        return S_OK;
    }
    return IInspectable_QueryInterface(app->inner, iid, out);
}
static ULONG WINAPI app_AddRef(IApplicationOverrides *iface) { return InterlockedIncrement(&impl_from_overrides(iface)->ref); }
static ULONG WINAPI app_Release(IApplicationOverrides *iface)
{
    struct app *app = impl_from_overrides(iface);
    ULONG ref = InterlockedDecrement(&app->ref);
    if (!ref) { IInspectable_Release(app->inner); free(app); }
    return ref;
}
static HRESULT WINAPI app_GetIids(IApplicationOverrides *iface, ULONG *count, IID **iids) { return E_NOTIMPL; }
static HRESULT WINAPI app_GetRuntimeClassName(IApplicationOverrides *iface, HSTRING *name) { *name = hs(L"XamlLife.App"); return S_OK; }
static HRESULT WINAPI app_GetTrustLevel(IApplicationOverrides *iface, TrustLevel *level) { *level = BaseTrust; return S_OK; }
static HRESULT WINAPI app_OnActivated(IApplicationOverrides *iface, IActivatedEventArgs *args) { return S_OK; }

static HRESULT WINAPI app_OnLaunched(IApplicationOverrides *iface, ILaunchActivatedEventArgs *args)
{
    IWindowStatics *window_statics = get_factory(L"Windows.UI.Xaml.Window", &IID_IWindowStatics);
    IWindow *window;

    IWindowStatics_get_Current(window_statics, &window);
    IWindowStatics_Release(window_statics);
    build_tree(window);
    IWindow_Activate(window);
    IWindow_Release(window);
    SetTimer(NULL, 0, 500, verify);
    return S_OK;
}

static HRESULT WINAPI app_OnFileActivated(IApplicationOverrides *iface, IFileActivatedEventArgs *args) { return S_OK; }
static HRESULT WINAPI app_OnSearchActivated(IApplicationOverrides *iface, ISearchActivatedEventArgs *args) { return S_OK; }
static HRESULT WINAPI app_OnShareTargetActivated(IApplicationOverrides *iface, IShareTargetActivatedEventArgs *args) { return S_OK; }
static HRESULT WINAPI app_OnFileOpenPickerActivated(IApplicationOverrides *iface, IFileOpenPickerActivatedEventArgs *args) { return S_OK; }
static HRESULT WINAPI app_OnFileSavePickerActivated(IApplicationOverrides *iface, IFileSavePickerActivatedEventArgs *args) { return S_OK; }
static HRESULT WINAPI app_OnCachedFileUpdaterActivated(IApplicationOverrides *iface, ICachedFileUpdaterActivatedEventArgs *args) { return S_OK; }
static HRESULT WINAPI app_OnWindowCreated(IApplicationOverrides *iface, IWindowCreatedEventArgs *args) { return S_OK; }

static IApplicationOverridesVtbl app_vtbl =
{
    app_QueryInterface, app_AddRef, app_Release, app_GetIids, app_GetRuntimeClassName, app_GetTrustLevel,
    app_OnActivated, app_OnLaunched, app_OnFileActivated, app_OnSearchActivated, app_OnShareTargetActivated,
    app_OnFileOpenPickerActivated, app_OnFileSavePickerActivated, app_OnCachedFileUpdaterActivated, app_OnWindowCreated,
};

static HRESULT WINAPI init_QueryInterface(IApplicationInitializationCallback *iface, REFIID iid, void **out)
{
    *out = iface;
    return S_OK;
}
static ULONG WINAPI init_AddRef(IApplicationInitializationCallback *iface) { return 2; }
static ULONG WINAPI init_Release(IApplicationInitializationCallback *iface) { return 1; }

static HRESULT WINAPI init_Invoke(IApplicationInitializationCallback *iface, IApplicationInitializationCallbackParams *params)
{
    IApplicationFactory *factory = get_factory(L"Windows.UI.Xaml.Application", &IID_IApplicationFactory);
    struct app *app = calloc(1, sizeof(*app));
    IApplication *base;

    app->IApplicationOverrides_iface.lpVtbl = &app_vtbl;
    app->ref = 1;
    IApplicationFactory_CreateInstance(factory, (IInspectable *)&app->IApplicationOverrides_iface, &app->inner, &base);
    IApplication_Release(base);
    IApplicationFactory_Release(factory);
    IApplicationOverrides_Release(&app->IApplicationOverrides_iface);
    return S_OK;
}

static IApplicationInitializationCallbackVtbl init_vtbl = { init_QueryInterface, init_AddRef, init_Release, init_Invoke };
static IApplicationInitializationCallback init_callback = { &init_vtbl };

int main(void)
{
    IApplicationStatics *statics;
    HRESULT hr;

    setvbuf(stdout, NULL, _IONBF, 0);
    RoInitialize(RO_INIT_SINGLETHREADED);
    statics = get_factory(L"Windows.UI.Xaml.Application", &IID_IApplicationStatics);
    if (!statics) return 2;
    hr = IApplicationStatics_Start(statics, &init_callback);
    check(hr == S_OK, "Application.Start returned after exit, hr %#lx", hr);
    IApplicationStatics_Release(statics);
    printf("%d checks, %d failures: %s\n", checks, failures, failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
