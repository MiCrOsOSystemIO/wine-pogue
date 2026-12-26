/* How wine-pogue's Windows.UI.Xaml draws elements with a Translation, Rotation, Scale or TransformMatrix and the
 * transitions between them, what XamlRoot says of the window, and members that are there though nobody set them. */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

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
#define WIDL_using_Windows_Foundation_Numerics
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
#undef Duration   /* TimeSpan has a member of that name */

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
        /* frames can take longer than the animation timer: a full queue must not run past the end */
        while ((INT32)(end - GetTickCount()) > 0 && PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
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

static HWND hwnd;
static DWORD *pixels;
static int width, height;

static BOOL CALLBACK find_core_hwnd(HWND h, LPARAM lparam)
{
    WCHAR name[32];
    if (GetClassNameW(h, name, ARRAYSIZE(name)) && !wcscmp(name, L"WineCoreWindow"))
    {
        *(HWND *)lparam = h;
        return FALSE;
    }
    return TRUE;
}

static void snapshot(void)
{
    BITMAPINFO info = {{ sizeof(info.bmiHeader) }};
    HDC hdc, mem;
    HBITMAP bitmap;
    RECT client;
    DWORD *bits;

    RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    GetClientRect(hwnd, &client);
    width = client.right;
    height = client.bottom;
    hdc = GetDC(hwnd);
    mem = CreateCompatibleDC(hdc);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    bitmap = CreateDIBSection(mem, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    SelectObject(mem, bitmap);
    BitBlt(mem, 0, 0, width, height, hdc, 0, 0, SRCCOPY);
    free(pixels);
    pixels = malloc(width * height * 4);
    memcpy(pixels, bits, width * height * 4);
    DeleteDC(mem);
    DeleteObject(bitmap);
    ReleaseDC(hwnd, hdc);
}

static DWORD pixel(double x, double y)
{
    int ix = (int)x, iy = (int)y;
    if (ix < 0 || iy < 0 || ix >= width || iy >= height) return 0xdeadbeef;
    return pixels[iy * width + ix] & 0xffffff;
}

static IVector_UIElement *children;   /* of the window's Grid */

static void show(IInspectable *object)
{
    IUIElement *ui;

    IInspectable_QueryInterface(object, &IID_IUIElement, (void **)&ui);
    IVector_UIElement_Append(children, ui);
    IUIElement_Release(ui);
}

/* a TypedEventHandler: any interface it is asked for, Invoke counts */
static int event_calls;
static HRESULT WINAPI event_QueryInterface(IUnknown *iface, REFIID iid, void **out)
{
    static const IID marshal = {3, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
    if (IsEqualGUID(iid, &marshal) || IsEqualGUID(iid, &IID_IInspectable)) { *out = NULL; return E_NOINTERFACE; }
    *out = iface;
    return S_OK;
}
static ULONG WINAPI event_AddRef(IUnknown *iface) { return 2; }
static ULONG WINAPI event_Release(IUnknown *iface) { return 1; }
static HRESULT WINAPI event_Invoke(IUnknown *iface, IInspectable *sender, IInspectable *args) { event_calls++; return S_OK; }
static const void *const event_vtbl[] = { event_QueryInterface, event_AddRef, event_Release, event_Invoke };
static IUnknown event_handler = { (void *)event_vtbl };


static IInspectable *find(IInspectable *root, const WCHAR *name, REFIID iid)
{
    IInspectable *found = NULL, *out = NULL;
    IFrameworkElement *fe;
    HSTRING str = hs(name);

    IInspectable_QueryInterface(root, &IID_IFrameworkElement, (void **)&fe);
    IFrameworkElement_FindName(fe, str, &found);
    IFrameworkElement_Release(fe);
    WindowsDeleteString(str);
    if (!found) { check(0, "%ls isn't found", name); return NULL; }
    IInspectable_QueryInterface(found, iid, (void **)&out);
    if (!out) check(0, "%ls: no interface", name);
    IInspectable_Release(found);
    return out;
}

#define WHITE 0xffffff
#define RED 0xff0000

static IInspectable *scene;     /* a Canvas with a red 40x20 box at 100,100 */
static IUIElement9 *box;

static void set_vector(HRESULT (WINAPI *put)(IUIElement9 *, Vector3), float x, float y, float z)
{
    Vector3 v = { x, y, z };
    put(box, v);
}
#define SET(name, x, y, z) set_vector(box->lpVtbl->put_ ## name, x, y, z)

/* which of the points around the box are red, a bit each */
static int drawn(void)
{
    static const struct { int x, y; } points[] = { {120, 110}, {150, 110}, {120, 130}, {170, 150}, {105, 105} };
    int i, ret = 0;

    pump(60);
    snapshot();
    for (i = 0; i < 5; i++) if (pixel(points[i].x, points[i].y) == RED) ret |= 1 << i;
    return ret;
}

static void check_drawing(void)
{
    Matrix4x4 matrix = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    IInspectable *other;
    IUIElement9 *second;
    Vector3 v = { 9, 9, 9 };
    float angle = 9;
    HRESULT hr;
    int d;

    scene = xaml_load(L"<Canvas" NS L"><Border x:Name=\"box\" Background=\"#ff0000\" Width=\"40\" Height=\"20\" Canvas.Left=\"100\" Canvas.Top=\"100\"/></Canvas>", &hr);
    show(scene);
    box = (IUIElement9 *)find(scene, L"box", &IID_IUIElement9);
    if (!box) return;
    IUIElement9_get_Scale(box, &v);
    check(v.X == 1 && v.Y == 1 && v.Z == 1, "Scale is 1,1,1 at first, %g,%g,%g", v.X, v.Y, v.Z);
    IUIElement9_get_RotationAxis(box, &v);
    check(!v.X && !v.Y && v.Z == 1, "RotationAxis is 0,0,1 at first, %g,%g,%g", v.X, v.Y, v.Z);
    d = drawn();
    check(d == 0x11, "the box is where the layout put it, %#x", d);

    SET(Translation, 50, 40, 0);
    IUIElement9_get_Translation(box, &v);
    check(v.X == 50 && v.Y == 40, "Translation is kept, %g,%g", v.X, v.Y);
    d = drawn();
    check(d == 0x08, "and moves it, %#x", d);
    SET(Translation, 0, 0, 0);

    SET(Scale, 2, 2, 1);
    d = drawn();
    check(d == 0x17, "Scale makes it larger from its corner, %#x", d);
    SET(CenterPoint, 40, 20, 0);
    d = drawn();
    check(d == 0x11 && pixel(70, 85) == RED && pixel(150, 110) == WHITE, "from its CenterPoint, %#x", d);
    SET(CenterPoint, 0, 0, 0);
    SET(Scale, 1, 1, 1);

    IUIElement9_put_Rotation(box, 90);
    IUIElement9_get_Rotation(box, &angle);
    check(angle == 90, "Rotation is kept, %g", angle);
    d = drawn();
    check(!d && pixel(90, 130) == RED, "and turns it clockwise about its corner, %#x %06lx", d, pixel(90, 130));
    IUIElement9_put_Rotation(box, 180);
    SET(RotationAxis, 1, 0, 0);
    d = drawn();
    check(!d && pixel(120, 90) == RED, "half round the x axis it is upside down, %#x %06lx", d, pixel(120, 90));
    IUIElement9_put_Rotation(box, 0);
    SET(RotationAxis, 0, 0, 1);

    matrix.M41 = 50; matrix.M42 = 40;
    IUIElement9_put_TransformMatrix(box, matrix);
    d = drawn();
    check(d == 0x08, "TransformMatrix moves it, %#x", d);
    matrix.M41 = matrix.M42 = 0;
    IUIElement9_put_TransformMatrix(box, matrix);
    d = drawn();
    check(d == 0x11, "and all of them back, it is where it was, %#x", d);

    other = xaml_load(L"<Border" NS L" Translation=\"5,6,7\" Rotation=\"30\" Scale=\"2,3,1\"/>", &hr);
    check(other != NULL, "markup sets them, hr %#lx", hr);
    if (!other) return;
    IInspectable_QueryInterface(other, &IID_IUIElement9, (void **)&second);
    IUIElement9_get_Translation(second, &v);
    check(v.X == 5 && v.Y == 6 && v.Z == 7, "Translation %g,%g,%g", v.X, v.Y, v.Z);
    IUIElement9_get_Scale(second, &v);
    check(v.X == 2 && v.Y == 3 && v.Z == 1, "Scale %g,%g,%g", v.X, v.Y, v.Z);
    IUIElement9_get_Rotation(second, &angle);
    check(angle == 30, "Rotation %g", angle);
    IUIElement9_Release(second);
    IInspectable_Release(other);
}

/* how far right the box begins, or -1 */
static int left_edge(void)
{
    int x;
    snapshot();
    for (x = 0; x < 700; x++) if (pixel(x, 110) == RED) return x;
    return -1;
}

static void check_transitions(void)
{
    IVector3Transition *vector;
    IScalarTransition *scalar;
    IActivationFactory *factory;
    IInspectable *object;
    TimeSpan span = { 0 };
    IUIElement *ui;
    DWORD start, color, seen = 0;
    int x, middle = 0, back = 0, last = 0;
    Vector3 v;

    if (!box) return;
    factory = get_factory(L"Windows.UI.Xaml.Vector3Transition", &IID_IActivationFactory);
    IActivationFactory_ActivateInstance(factory, &object);
    IActivationFactory_Release(factory);
    IInspectable_QueryInterface(object, &IID_IVector3Transition, (void **)&vector);
    IInspectable_Release(object);
    IVector3Transition_get_Duration(vector, &span);
    check(span.Duration == 3000000, "a Vector3Transition takes 300 ms, %I64d", span.Duration);
    span.Duration = 10000000;
    IVector3Transition_put_Duration(vector, span);
    IUIElement9_put_TranslationTransition(box, vector);
    SET(Translation, 400, 0, 0);
    IUIElement9_get_Translation(box, &v);
    check(v.X == 400, "with a TranslationTransition Translation is the new one at once, %g", v.X);
    for (start = GetTickCount(); GetTickCount() - start < 5000;)
    {
        pump(20);
        if ((x = left_edge()) < last) back++;
        last = x;
        if (x > 105 && x < 495) middle++;
        if (x == 500) break;
    }
    check(middle > 1 && !back && last == 500, "the box moves there, %d times between, %d back, at %d", middle, back, last);
    IUIElement9_put_TranslationTransition(box, NULL);
    SET(Translation, 0, 0, 0);
    pump(60);
    x = left_edge();
    check(x == 100, "without one it is there at once, %d", x);
    IVector3Transition_Release(vector);

    factory = get_factory(L"Windows.UI.Xaml.ScalarTransition", &IID_IActivationFactory);
    IActivationFactory_ActivateInstance(factory, &object);
    IActivationFactory_Release(factory);
    IInspectable_QueryInterface(object, &IID_IScalarTransition, (void **)&scalar);
    IInspectable_Release(object);
    span.Duration = 10000000;
    IScalarTransition_put_Duration(scalar, span);
    IUIElement9_put_OpacityTransition(box, scalar);
    IUIElement9_QueryInterface(box, &IID_IUIElement, (void **)&ui);
    IUIElement_put_Opacity(ui, 0);
    for (start = GetTickCount(), color = RED, middle = 0; GetTickCount() - start < 5000 && color != WHITE;)
    {
        pump(20);
        snapshot();
        color = pixel(120, 110);
        if (color != RED && color != WHITE && color != seen) { middle++; seen = color; }
    }
    check(middle > 1 && color == WHITE, "an OpacityTransition fades it out, %d colours between, then %06lx", middle, color);
    IUIElement9_put_OpacityTransition(box, NULL);
    IUIElement_put_Opacity(ui, 1);
    IUIElement_Release(ui);
    IScalarTransition_Release(scalar);
}

static void check_root(void)
{
    IUIElement10 *element, *loose;
    IXamlRoot *root = NULL, *again = NULL;
    IUIElement *content = NULL;
    EventRegistrationToken token;
    IInspectable *object;
    boolean visible = 9;
    double scale = 0;
    Size size = { 0 };
    Vector2 actual = { 9, 9 };
    Vector3 offset = { 9, 9, 9 };
    RECT rect, client;
    HRESULT hr;

    object = xaml_load(L"<Border" NS L" Width=\"30\" Height=\"10\"/>", &hr);
    IInspectable_QueryInterface(object, &IID_IUIElement10, (void **)&loose);
    IInspectable_Release(object);
    IUIElement10_get_XamlRoot(loose, &root);
    check(!root, "an element out of the window has no XamlRoot, %p", root);
    IUIElement10_get_ActualSize(loose, &actual);
    check(!actual.X && !actual.Y, "and no size yet, %g,%g", actual.X, actual.Y);
    IUIElement10_Release(loose);
    if (!box) return;

    IUIElement9_QueryInterface(box, &IID_IUIElement10, (void **)&element);
    IUIElement10_get_ActualSize(element, &actual);
    check(actual.X == 40 && actual.Y == 20, "ActualSize %g,%g", actual.X, actual.Y);
    IUIElement10_get_ActualOffset(element, &offset);
    check(offset.X == 100 && offset.Y == 100 && !offset.Z, "ActualOffset %g,%g,%g", offset.X, offset.Y, offset.Z);
    IUIElement10_get_XamlRoot(element, &root);
    check(root != NULL, "one in it has");
    if (!root) return;
    IUIElement10_get_XamlRoot(element, &again);
    check(again == root, "always the same");
    IXamlRoot_Release(again);
    IXamlRoot_get_Content(root, &content);
    check(content != NULL, "with the window's Content");
    if (content) IUIElement_Release(content);
    IXamlRoot_get_RasterizationScale(root, &scale);
    IXamlRoot_get_Size(root, &size);
    GetClientRect(hwnd, &client);
    check(scale > 0 && fabs(size.Width * scale - client.right) < 1 && fabs(size.Height * scale - client.bottom) < 1,
          "Size %gx%g at %g is the window's, %ldx%ld", size.Width, size.Height, scale, client.right, client.bottom);
    IXamlRoot_get_IsHostVisible(root, &visible);
    check(visible == 1, "IsHostVisible %d", visible);

    IXamlRoot_add_Changed(root, (void *)&event_handler, &token);
    GetWindowRect(hwnd, &rect);
    SetWindowPos(hwnd, 0, 0, 0, rect.right - rect.left - 80, rect.bottom - rect.top - 60, SWP_NOMOVE | SWP_NOZORDER);
    pump(500);
    check(event_calls >= 1, "Changed is raised when the window's size changes, %d calls", event_calls);
    IXamlRoot_get_Size(root, &size);
    check(fabs(size.Width * scale - client.right) > 10, "and Size is the new one, %gx%g", size.Width, size.Height);
    IXamlRoot_remove_Changed(root, token);
    IXamlRoot_Release(root);
    IUIElement10_Release(element);
}

/* members that gave nothing: the collections and objects Windows makes for a property nobody set */
static void check_members(void)
{
    IVector_Transition *transitions = NULL;
    IVector_TriggerBase *triggers = NULL;
    IFrameworkElement *fe;
    ITransform *transform = NULL;
    IMatrixTransform *matrix = NULL;
    IInspectable *object;
    IUIElement *ui;
    UINT32 size = 9;
    HRESULT hr;

    object = xaml_load(L"<Border" NS L"><Border.Triggers><EventTrigger><BeginStoryboard><Storyboard/></BeginStoryboard></EventTrigger></Border.Triggers></Border>", &hr);
    IInspectable_QueryInterface(object, &IID_IUIElement, (void **)&ui);
    IInspectable_QueryInterface(object, &IID_IFrameworkElement, (void **)&fe);
    IUIElement_get_RenderTransform(ui, &transform);
    if (transform) ITransform_QueryInterface(transform, &IID_IMatrixTransform, (void **)&matrix);
    check(matrix != NULL, "RenderTransform is a MatrixTransform when none is set");
    if (matrix) IMatrixTransform_Release(matrix);
    if (transform) ITransform_Release(transform);
    IUIElement_get_Transitions(ui, &transitions);
    check(transitions != NULL, "Transitions is a collection to add to");
    if (transitions) IVector_Transition_Release(transitions);
    IUIElement_put_Transitions(ui, NULL);
    transitions = (void *)1;
    IUIElement_get_Transitions(ui, &transitions);
    check(!transitions, "unless null was set");
    {
        IInspectable *grid = xaml_load(L"<Grid" NS L"/>", &hr);
        IPanel *panel;

        transitions = NULL;
        IInspectable_QueryInterface(grid, &IID_IPanel, (void **)&panel);
        IPanel_get_ChildrenTransitions(panel, &transitions);
        check(transitions != NULL, "a Panel's ChildrenTransitions too");
        if (transitions) IVector_Transition_Release(transitions);
        IPanel_Release(panel);
        IInspectable_Release(grid);
    }
    IFrameworkElement_get_Triggers(fe, &triggers);
    if (triggers) IVector_TriggerBase_get_Size(triggers, &size);
    check(size == 1, "Triggers has the markup's EventTrigger, %u", size);
    if (triggers) IVector_TriggerBase_Release(triggers);
    IUIElement_put_Opacity(ui, 3);
    {
        double opacity = 0;
        IUIElement_get_Opacity(ui, &opacity);
        check(opacity == 3, "Opacity is kept as it is, %g", opacity);
    }
    IFrameworkElement_Release(fe);
    IUIElement_Release(ui);
    IInspectable_Release(object);
}

static void CALLBACK verify(HWND window, UINT msg, UINT_PTR id, DWORD time)
{
    IApplicationStatics *statics;
    IApplication *app;

    KillTimer(NULL, id);
    EnumThreadWindows(GetCurrentThreadId(), find_core_hwnd, (LPARAM)&hwnd);
    check_drawing();
    check_transitions();
    check_root();
    check_members();
    printf("%d checks, %d failures: %s\n", checks, failures, failures ? "FAIL" : "PASS");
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
static HRESULT WINAPI app_GetRuntimeClassName(IApplicationOverrides *iface, HSTRING *name) { *name = hs(L"XamlDraw.App"); return S_OK; }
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
