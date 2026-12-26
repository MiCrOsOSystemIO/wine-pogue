/* ScrollViewer test for wine-pogue's Windows.UI.Xaml: views, zooming, snap points, fingers, and the panels' spacing
 *
 * Usage: xamlscroll.exe. Fingers are injected with Windows.UI.Input.Preview.Injection. Prints each check and
 * exits 0 when all pass. */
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
#define WIDL_using_Windows_UI_Input_Preview_Injection
#include "windows.ui.input.preview.injection.h"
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

static IInputInjector *injector;
static DWORD step_ms = 20;   /* between one frame of touch input and the next */

static POINT screen_point(int x, int y)
{
    POINT pt = { x, y };
    ClientToScreen(hwnd, &pt);
    return pt;
}

static void *activate(const WCHAR *class_name, REFIID iid)
{
    IActivationFactory *factory = get_factory(class_name, &IID_IActivationFactory);
    IInspectable *object;
    void *out = NULL;
    HRESULT hr;

    if (!factory) return NULL;
    hr = IActivationFactory_ActivateInstance(factory, &object);
    IActivationFactory_Release(factory);
    if (hr != S_OK) { check(0, "activate %ls, hr %#lx", class_name, hr); return NULL; }
    IInspectable_QueryInterface(object, iid, &out);
    IInspectable_Release(object);
    return out;
}

/* an IIterable<InjectedInputTouchInfo> over an array */
struct touch_list
{
    IIterable_InjectedInputTouchInfo IIterable_iface;
    IIterator_InjectedInputTouchInfo IIterator_iface;
    IInjectedInputTouchInfo *items[4];
    UINT32 count, index;
};

static HRESULT WINAPI list_QueryInterface(IIterable_InjectedInputTouchInfo *iface, REFIID iid, void **out) { *out = iface; return S_OK; }
static ULONG WINAPI list_AddRef(IIterable_InjectedInputTouchInfo *iface) { return 2; }
static ULONG WINAPI list_Release(IIterable_InjectedInputTouchInfo *iface) { return 1; }
static HRESULT WINAPI list_GetIids(IIterable_InjectedInputTouchInfo *iface, ULONG *count, IID **iids) { return E_NOTIMPL; }
static HRESULT WINAPI list_GetRuntimeClassName(IIterable_InjectedInputTouchInfo *iface, HSTRING *name) { return E_NOTIMPL; }
static HRESULT WINAPI list_GetTrustLevel(IIterable_InjectedInputTouchInfo *iface, TrustLevel *level) { return E_NOTIMPL; }
static HRESULT WINAPI list_First(IIterable_InjectedInputTouchInfo *iface, IIterator_InjectedInputTouchInfo **value)
{
    struct touch_list *list = CONTAINING_RECORD(iface, struct touch_list, IIterable_iface);
    list->index = 0;
    *value = &list->IIterator_iface;
    return S_OK;
}
static IIterable_InjectedInputTouchInfoVtbl list_vtbl =
{
    list_QueryInterface, list_AddRef, list_Release, list_GetIids, list_GetRuntimeClassName, list_GetTrustLevel, list_First,
};

static HRESULT WINAPI iter_QueryInterface(IIterator_InjectedInputTouchInfo *iface, REFIID iid, void **out) { *out = iface; return S_OK; }
static ULONG WINAPI iter_AddRef(IIterator_InjectedInputTouchInfo *iface) { return 2; }
static ULONG WINAPI iter_Release(IIterator_InjectedInputTouchInfo *iface) { return 1; }
static HRESULT WINAPI iter_GetIids(IIterator_InjectedInputTouchInfo *iface, ULONG *count, IID **iids) { return E_NOTIMPL; }
static HRESULT WINAPI iter_GetRuntimeClassName(IIterator_InjectedInputTouchInfo *iface, HSTRING *name) { return E_NOTIMPL; }
static HRESULT WINAPI iter_GetTrustLevel(IIterator_InjectedInputTouchInfo *iface, TrustLevel *level) { return E_NOTIMPL; }
static HRESULT WINAPI iter_get_Current(IIterator_InjectedInputTouchInfo *iface, IInjectedInputTouchInfo **value)
{
    struct touch_list *list = CONTAINING_RECORD(iface, struct touch_list, IIterator_iface);
    if (list->index >= list->count) return E_BOUNDS;
    *value = list->items[list->index];
    IInjectedInputTouchInfo_AddRef(*value);
    return S_OK;
}
static HRESULT WINAPI iter_get_HasCurrent(IIterator_InjectedInputTouchInfo *iface, boolean *value)
{
    struct touch_list *list = CONTAINING_RECORD(iface, struct touch_list, IIterator_iface);
    *value = list->index < list->count;
    return S_OK;
}
static HRESULT WINAPI iter_MoveNext(IIterator_InjectedInputTouchInfo *iface, boolean *value)
{
    struct touch_list *list = CONTAINING_RECORD(iface, struct touch_list, IIterator_iface);
    if (list->index < list->count) list->index++;
    *value = list->index < list->count;
    return S_OK;
}
static HRESULT WINAPI iter_GetMany(IIterator_InjectedInputTouchInfo *iface, UINT32 size, IInjectedInputTouchInfo **items, UINT32 *count)
{
    return E_NOTIMPL;
}
static IIterator_InjectedInputTouchInfoVtbl iter_vtbl =
{
    iter_QueryInterface, iter_AddRef, iter_Release, iter_GetIids, iter_GetRuntimeClassName, iter_GetTrustLevel,
    iter_get_Current, iter_get_HasCurrent, iter_MoveNext, iter_GetMany,
};

struct contact { UINT32 id; int x, y; UINT32 options; };

/* touch contacts in one frame */
static void touch_input(const struct contact *contacts, UINT32 count)
{
    struct touch_list list = { { &list_vtbl }, { &iter_vtbl } };
    UINT32 i;

    for (i = 0; i < count && i < ARRAYSIZE(list.items); i++)
    {
        InjectedInputPointerInfo info = {0};
        POINT pt = screen_point(contacts[i].x, contacts[i].y);

        if (!(list.items[i] = activate(L"Windows.UI.Input.Preview.Injection.InjectedInputTouchInfo", &IID_IInjectedInputTouchInfo)))
            return;
        info.PointerId = contacts[i].id;
        info.PointerOptions = contacts[i].options | InjectedInputPointerOptions_InRange;
        if (i == 0) info.PointerOptions |= InjectedInputPointerOptions_Primary;
        info.PixelLocation.PositionX = pt.x;
        info.PixelLocation.PositionY = pt.y;
        IInjectedInputTouchInfo_put_PointerInfo(list.items[i], info);
        list.count++;
    }
    IInputInjector_InjectTouchInput(injector, &list.IIterable_iface);
    for (i = 0; i < list.count; i++) IInjectedInputTouchInfo_Release(list.items[i]);
    pump(step_ms);
}

static void touch(UINT32 id, int x, int y, UINT32 options)
{
    struct contact c = { id, x, y, options };
    touch_input(&c, 1);
}

#define DOWN (InjectedInputPointerOptions_PointerDown | InjectedInputPointerOptions_InContact | InjectedInputPointerOptions_New)
#define MOVE (InjectedInputPointerOptions_Update | InjectedInputPointerOptions_InContact)
#define UP   (InjectedInputPointerOptions_PointerUp)


/* ---- handlers ---- */

static int changing_count, changed_count, intermediate_count, inertial_count, started_count, completed_count, click_count,
           canceled_count, snap_changed_count, property_count;
static BOOL last_intermediate, changed_after_completed;
static double next_v, final_v;
static float next_zoom;

static void reset(void)
{
    changing_count = changed_count = intermediate_count = inertial_count = started_count = completed_count = click_count = 0;
    canceled_count = snap_changed_count = property_count = 0;
    last_intermediate = changed_after_completed = FALSE;
}

static HRESULT WINAPI event_QueryInterface(IUnknown *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IMarshal)) { *out = NULL; return E_NOINTERFACE; }
    *out = iface;
    return S_OK;
}
static ULONG WINAPI event_AddRef(IUnknown *iface) { return 2; }
static ULONG WINAPI event_Release(IUnknown *iface) { return 1; }

static HRESULT WINAPI changing_Invoke(IUnknown *iface, IInspectable *sender, IScrollViewerViewChangingEventArgs *args)
{
    IScrollViewerView *view;
    boolean inertial;

    changing_count++;
    IScrollViewerViewChangingEventArgs_get_NextView(args, &view);
    IScrollViewerView_get_VerticalOffset(view, &next_v);
    IScrollViewerView_get_ZoomFactor(view, &next_zoom);
    IScrollViewerView_Release(view);
    IScrollViewerViewChangingEventArgs_get_FinalView(args, &view);
    IScrollViewerView_get_VerticalOffset(view, &final_v);
    IScrollViewerView_Release(view);
    IScrollViewerViewChangingEventArgs_get_IsInertial(args, &inertial);
    if (inertial) inertial_count++;
    return S_OK;
}
static HRESULT WINAPI changed_Invoke(IUnknown *iface, IInspectable *sender, IScrollViewerViewChangedEventArgs *args)
{
    boolean intermediate;

    changed_count++;
    IScrollViewerViewChangedEventArgs_get_IsIntermediate(args, &intermediate);
    if (intermediate) intermediate_count++;
    last_intermediate = intermediate;
    if (completed_count) changed_after_completed = TRUE;
    return S_OK;
}
#define COUNTER(name) static HRESULT WINAPI name##_Invoke(IUnknown *iface, IInspectable *sender, IInspectable *args) { name##_count++; return S_OK; }
COUNTER(started)
COUNTER(completed)
COUNTER(click)
COUNTER(canceled)
COUNTER(snap_changed)
static HRESULT WINAPI property_Invoke(IUnknown *iface, IDependencyObject *sender, IDependencyProperty *dp) { property_count++; return S_OK; }

#define HANDLER(name) \
    static const void *const name##_vtbl[] = { event_QueryInterface, event_AddRef, event_Release, name##_Invoke }; \
    static IUnknown name##_handler = { (void *)name##_vtbl };
HANDLER(changing)
HANDLER(changed)
HANDLER(started)
HANDLER(completed)
HANDLER(click)
HANDLER(canceled)
HANDLER(snap_changed)
HANDLER(property)

/* ---- an IReference<Double> or IReference<Single> ---- */

static void *reference(double value, BOOL single)
{
    IPropertyValueStatics *statics = get_factory(L"Windows.Foundation.PropertyValue", &IID_IPropertyValueStatics);
    IInspectable *object;
    void *out = NULL;

    if (single) IPropertyValueStatics_CreateSingle(statics, value, &object);
    else IPropertyValueStatics_CreateDouble(statics, value, &object);
    IPropertyValueStatics_Release(statics);
    IInspectable_QueryInterface(object, single ? &IID_IReference_FLOAT : &IID_IReference_DOUBLE, &out);
    IInspectable_Release(object);
    return out;
}

static IScrollViewer *viewer;
static IScrollViewer2 *viewer2;

static boolean change_view(double h, double v, float zoom, BOOL animate)   /* negative: leave it */
{
    IReference_DOUBLE *href = h < 0 ? NULL : reference(h, FALSE), *vref = v < 0 ? NULL : reference(v, FALSE);
    IReference_FLOAT *zref = zoom < 0 ? NULL : reference(zoom, TRUE);
    boolean ret = 2;
    HRESULT hr = IScrollViewer2_ChangeViewWithOptionalAnimation(viewer2, href, vref, zref, !animate, &ret);

    if (hr != S_OK) check(0, "ChangeView, hr %#lx", hr);
    if (href) IReference_DOUBLE_Release(href);
    if (vref) IReference_DOUBLE_Release(vref);
    if (zref) IReference_FLOAT_Release(zref);
    return ret;
}

static double offset(void) { double v = -1; IScrollViewer_get_VerticalOffset(viewer, &v); return v; }
static double offset_h(void) { double v = -1; IScrollViewer_get_HorizontalOffset(viewer, &v); return v; }
static float zoom(void) { float v = -1; IScrollViewer_get_ZoomFactor(viewer, &v); return v; }
static BOOL near_to(double a, double b, double by) { return fabs(a - b) <= by; }

static void place(IInspectable *root, const WCHAR *name, double *x, double *y, double *w, double *h)
{
    IFrameworkElement *fe = (void *)find(root, name, &IID_IFrameworkElement);
    IGeneralTransform *transform;
    IUIElement *ui;
    Point at = { 0, 0 }, to = { -1, -1 };

    *x = *y = *w = *h = -1;
    if (!fe) { check(0, "%ls is there", name); return; }
    IFrameworkElement_get_ActualWidth(fe, w);
    IFrameworkElement_get_ActualHeight(fe, h);
    IFrameworkElement_QueryInterface(fe, &IID_IUIElement, (void **)&ui);
    if (SUCCEEDED(IUIElement_TransformToVisual(ui, NULL, &transform)))
    {
        IGeneralTransform_TransformPoint(transform, at, &to);
        IGeneralTransform_Release(transform);
    }
    *x = to.X;
    *y = to.Y;
    IUIElement_Release(ui);
    IFrameworkElement_Release(fe);
}

/* ---- the panels' spacing ---- */

static void check_spacing(void)
{
    double x, y, w, h;
    IInspectable *object;
    HRESULT hr;

    object = xaml_load(L"<StackPanel" NS L" x:Name='panel' Spacing='10' VerticalAlignment='Top' HorizontalAlignment='Left'>"
                       L"<Border x:Name='a' Width='50' Height='20'/><Border Visibility='Collapsed' Height='70'/>"
                       L"<Border x:Name='b' Width='50' Height='20'/><Border x:Name='c' Width='50' Height='20'/></StackPanel>", &hr);
    show(object);
    pump(100);
    place(object, L"b", &x, &y, &w, &h);
    check(y == 30, "StackPanel.Spacing is between the children, and not for a collapsed one, %.1f", y);
    place(object, L"panel", &x, &y, &w, &h);
    check(h == 80, "and in the panel's height, %.1f", h);
    IVector_UIElement_Clear(children);
    IInspectable_Release(object);

    object = xaml_load(L"<Grid" NS L" x:Name='grid' Width='320' Height='200' RowSpacing='20' ColumnSpacing='10' VerticalAlignment='Top' HorizontalAlignment='Left'>"
                       L"<Grid.ColumnDefinitions><ColumnDefinition Width='100'/><ColumnDefinition/><ColumnDefinition/></Grid.ColumnDefinitions>"
                       L"<Grid.RowDefinitions><RowDefinition Height='Auto'/><RowDefinition/></Grid.RowDefinitions>"
                       L"<Border x:Name='a' Height='30'/><Border x:Name='b' Grid.Column='1' Grid.Row='1'/>"
                       L"<Border x:Name='c' Grid.Column='1' Grid.ColumnSpan='2'/></Grid>", &hr);
    show(object);
    pump(100);
    place(object, L"b", &x, &y, &w, &h);
    check(x == 110 && y == 50, "Grid's spacing is between the columns and rows, %.1f, %.1f", x, y);
    check(w == 100 && h == 150, "the star tracks share what it leaves, %.1f x %.1f", w, h);
    place(object, L"c", &x, &y, &w, &h);
    check(w == 210, "and an element over two columns has it too, %.1f", w);
    IVector_UIElement_Clear(children);
    IInspectable_Release(object);
}

/* ---- views ---- */

/* ten boxes of 100, in a viewport of 200 x 200 at the window's corner */
static IInspectable *load(const WCHAR *attributes, const WCHAR *orientation)
{
    static WCHAR text[4096];
    IScrollViewer3 *viewer3;
    EventRegistrationToken token;
    IInspectable *object;
    HRESULT hr;
    int i, n;

    n = swprintf(text, ARRAYSIZE(text), L"<ScrollViewer%ls Width='200' Height='200' VerticalAlignment='Top' HorizontalAlignment='Left' %ls>"
                 L"<StackPanel x:Name='panel' Orientation='%ls'>", NS, attributes, orientation);
    for (i = 0; i < 10; i++)
        n += swprintf(text + n, ARRAYSIZE(text) - n, L"<Button x:Name='b%d' Width='100' Height='100' HorizontalAlignment='Left' Background='%ls'/>",
                      i, i & 1 ? L"Blue" : L"Red");
    swprintf(text + n, ARRAYSIZE(text) - n, L"</StackPanel></ScrollViewer>");
    object = xaml_load(text, &hr);
    if (!object) { check(0, "the ScrollViewer loads, hr %#lx", hr); return NULL; }
    IInspectable_QueryInterface(object, &IID_IScrollViewer, (void **)&viewer);
    IInspectable_QueryInterface(object, &IID_IScrollViewer2, (void **)&viewer2);
    IInspectable_QueryInterface(object, &IID_IScrollViewer3, (void **)&viewer3);
    IScrollViewer2_add_ViewChanging(viewer2, (void *)&changing_handler, &token);
    IScrollViewer_add_ViewChanged(viewer, (void *)&changed_handler, &token);
    IScrollViewer3_add_DirectManipulationStarted(viewer3, (void *)&started_handler, &token);
    IScrollViewer3_add_DirectManipulationCompleted(viewer3, (void *)&completed_handler, &token);
    IScrollViewer3_Release(viewer3);
    show(object);
    pump(150);
    reset();
    return object;
}

static void unload(IInspectable *object)
{
    IVector_UIElement_Clear(children);
    IScrollViewer_Release(viewer);
    IScrollViewer2_Release(viewer2);
    IInspectable_Release(object);
    pump(50);
}

/* before the ScrollViewer has been laid out there is nowhere to scroll to */
static void check_before_layout(void)
{
    IInspectable *object, *panel;
    IScrollSnapPointsInfo *info;
    IVectorView_FLOAT *view = NULL;
    float a, b;
    boolean ret;
    HRESULT hr;

    object = xaml_load(L"<ScrollViewer" NS L" Width='200' Height='200'><Border Height='1000'/></ScrollViewer>", &hr);
    if (!object) { check(0, "the ScrollViewer loads, hr %#lx", hr); return; }
    IInspectable_QueryInterface(object, &IID_IScrollViewer, (void **)&viewer);
    IInspectable_QueryInterface(object, &IID_IScrollViewer2, (void **)&viewer2);
    ret = change_view(-1, 100, -1, FALSE);
    check(!ret && offset() == 0, "ChangeView before layout changes nothing, %d, %.1f", ret, offset());
    ret = change_view(-1, -1, 2, FALSE);
    check(!ret && zoom() == 1, "nor its zoom, %d, %.2f", ret, zoom());
    hr = IScrollViewer_ZoomToFactor(viewer, 20);
    check(hr == S_OK && zoom() == 10, "ZoomToFactor does, up to MaxZoomFactor, hr %#lx, %.2f", hr, zoom());
    hr = IScrollViewer_put_MinZoomFactor(viewer, 20);
    check(hr == S_OK, "MinZoomFactor over MaxZoomFactor, hr %#lx", hr);
    hr = IScrollViewer_put_MaxZoomFactor(viewer, -1);
    check(hr == E_INVALIDARG, "a negative MaxZoomFactor, hr %#lx", hr);
    IScrollViewer_Release(viewer);
    IScrollViewer2_Release(viewer2);
    IInspectable_Release(object);
    panel = xaml_load(L"<StackPanel" NS L"/>", &hr);
    hr = IInspectable_QueryInterface(panel, &IID_IScrollSnapPointsInfo, (void **)&info);
    check(hr == S_OK, "StackPanel has IScrollSnapPointsInfo, hr %#lx", hr);
    if (hr == S_OK)
    {
        hr = IScrollSnapPointsInfo_GetIrregularSnapPoints(info, Orientation_Vertical, SnapPointsAlignment_Near, &view);
        check(hr == S_OK && view, "an empty panel has a list of no snap points, hr %#lx, %p", hr, view);
        if (view) IVectorView_FLOAT_Release(view);
        hr = IScrollSnapPointsInfo_GetIrregularSnapPoints(info, Orientation_Horizontal, SnapPointsAlignment_Near, &view);
        check(hr == S_OK && view, "and one for the other direction, hr %#lx, %p", hr, view);
        if (view) IVectorView_FLOAT_Release(view);
        hr = IScrollSnapPointsInfo_GetRegularSnapPoints(info, Orientation_Vertical, SnapPointsAlignment_Near, &a, &b);
        check(hr == E_FAIL, "no regular ones, hr %#lx", hr);
        IScrollSnapPointsInfo_Release(info);
    }
    IInspectable_Release(panel);
    fflush(stdout);
}

static void check_views(void)
{
    IInspectable *object = load(L"HorizontalScrollBarVisibility='Hidden' VerticalScrollBarVisibility='Hidden'", L"Vertical");
    IDependencyObject *dobject;
    IScrollViewerStatics *statics;
    IDependencyProperty *dp;
    double x, y, w, h, extent;
    INT64 token;
    boolean ret;

    if (!object) return;
    IScrollViewer_ScrollToVerticalOffset(viewer, 150);
    check(offset() == 150 && changing_count == 1 && next_v == 150 && final_v == 150, "ScrollToVerticalOffset: ViewChanging with the view, %d, %.1f", changing_count, next_v);
    check(changed_count == 1 && !last_intermediate, "and one ViewChanged, not intermediate, %d", changed_count);

    reset();
    ret = change_view(-1, 400, -1, TRUE);
    check(ret == 1, "ChangeView to another view says so");
    pump(100);
    check(offset() > 150 && offset() < 400, "it is on its way, %.1f", offset());
    check(final_v == 400, "ViewChanging knows where it ends, %.1f", final_v);
    pump(500);
    check(offset() == 400 && intermediate_count > 2 && changed_count > intermediate_count && !last_intermediate,
          "and there after intermediate events, %.1f, %d of %d", offset(), intermediate_count, changed_count);
    check(!inertial_count && !started_count, "no finger was there");
    ret = change_view(-1, 400, -1, TRUE);
    check(ret == 0, "ChangeView to the same view changes nothing");
    reset();
    ret = change_view(-1, 100, -1, FALSE);
    check(ret == 1 && offset() == 100 && changed_count == 1, "without animation it is there at once, %.1f", offset());

    statics = get_factory(L"Windows.UI.Xaml.Controls.ScrollViewer", &IID_IScrollViewerStatics);
    IScrollViewerStatics_get_ExtentHeightProperty(statics, &dp);
    IScrollViewerStatics_Release(statics);
    IInspectable_QueryInterface(object, &IID_IDependencyObject, (void **)&dobject);
    {
        IDependencyObject2 *dobject2;
        IDependencyObject_QueryInterface(dobject, &IID_IDependencyObject2, (void **)&dobject2);
        IDependencyObject2_RegisterPropertyChangedCallback(dobject2, dp, (void *)&property_handler, &token);
        IDependencyObject2_Release(dobject2);
    }
    IDependencyObject_Release(dobject);
    IDependencyProperty_Release(dp);
    reset();
    ret = change_view(-1, -1, 2, FALSE);
    IScrollViewer_get_ExtentHeight(viewer, &extent);
    check(ret == 1 && zoom() == 2 && next_zoom == 2 && extent == 2000, "ChangeView zooms, %.1f, extent %.1f", zoom(), extent);
    check(property_count == 1, "ExtentHeight's callback is called, %d", property_count);
    pump(100);
    place(object, L"b1", &x, &y, &w, &h);
    check(y == 100 && w == 100, "the second box starts at 200, 100 scrolled away, %.1f, its size its own, %.1f", y, w);
    snapshot();
    check(pixel(150, 50) == 0xff0000 && pixel(150, 150) == 0x0000ff, "and is drawn twice as large, %06lx, %06lx", pixel(150, 50), pixel(150, 150));
    IScrollViewer_ZoomToFactor(viewer, 0.5f);
    pump(100);
    check(zoom() == 0.5f && offset() == 100, "ZoomToFactor, %.2f, %.1f", zoom(), offset());
    ret = change_view(0, 0, 100, FALSE);
    check(zoom() == 10, "no more than MaxZoomFactor, %.1f", zoom());
    unload(object);
}

/* ---- snap points ---- */

static void check_snapping(void)
{
    IInspectable *object = load(L"VerticalScrollBarVisibility='Hidden' VerticalSnapPointsType='Mandatory' VerticalSnapPointsAlignment='Near' ZoomSnapPointsType='Mandatory'", L"Vertical"), *panel;
    IScrollSnapPointsInfo *info = NULL;
    EventRegistrationToken token;
    IVectorView_FLOAT *view = NULL;
    IVector_FLOAT *points = NULL;
    IStackPanel *stack;
    UINT32 size = 0;
    float a = -1, b = -1;
    boolean regular;
    HRESULT hr;

    if (!object) return;
    change_view(-1, 130, -1, FALSE);
    check(offset() == 100, "ChangeView ends at a mandatory snap point, %.1f", offset());
    change_view(-1, 160, -1, FALSE);
    check(offset() == 200, "the nearest one, %.1f", offset());

    panel = find(object, L"panel", &IID_IInspectable);
    hr = IInspectable_QueryInterface(panel, &IID_IScrollSnapPointsInfo, (void **)&info);
    check(hr == S_OK, "StackPanel has IScrollSnapPointsInfo, hr %#lx", hr);
    if (info)
    {
        IScrollSnapPointsInfo_get_AreVerticalSnapPointsRegular(info, &regular);
        hr = IScrollSnapPointsInfo_GetIrregularSnapPoints(info, Orientation_Vertical, SnapPointsAlignment_Center, &view);
        if (view) { IVectorView_FLOAT_get_Size(view, &size); IVectorView_FLOAT_GetAt(view, 0, &a); IVectorView_FLOAT_GetAt(view, 9, &b); IVectorView_FLOAT_Release(view); }
        check(!regular && size == 10 && a == 50 && b == 950, "the middles of its children, %u, %.1f to %.1f", size, a, b);
        hr = IScrollSnapPointsInfo_GetRegularSnapPoints(info, Orientation_Vertical, SnapPointsAlignment_Near, &a, &b);
        check(FAILED(hr), "they aren't regular, hr %#lx", hr);
        IInspectable_QueryInterface(panel, &IID_IStackPanel, (void **)&stack);
        IStackPanel_put_AreScrollSnapPointsRegular(stack, TRUE);
        IStackPanel_Release(stack);
        hr = IScrollSnapPointsInfo_GetRegularSnapPoints(info, Orientation_Vertical, SnapPointsAlignment_Far, &a, &b);
        check(hr == S_OK && a == 100 && b == 100, "until AreScrollSnapPointsRegular says so, hr %#lx, %.1f, %.1f", hr, a, b);
        change_view(-1, 340, -1, FALSE);
        check(offset() == 300, "a regular snap point, %.1f", offset());
        IScrollSnapPointsInfo_add_VerticalSnapPointsChanged(info, (void *)&snap_changed_handler, &token);
        IInspectable_QueryInterface(panel, &IID_IStackPanel, (void **)&stack);
        IScrollSnapPointsInfo_Release(info);
        {
            IFrameworkElement *fe = (void *)find(object, L"b3", &IID_IFrameworkElement);
            pump(50);
            reset();
            IFrameworkElement_put_Height(fe, 150);
            IFrameworkElement_Release(fe);
            pump(100);
            check(snap_changed_count == 1, "VerticalSnapPointsChanged as a child grows, %d", snap_changed_count);
        }
        IStackPanel_Release(stack);
    }
    IInspectable_Release(panel);

    hr = IScrollViewer_get_ZoomSnapPoints(viewer, &points);
    check(hr == S_OK && points, "ZoomSnapPoints, hr %#lx", hr);
    if (points)
    {
        IVector_FLOAT_Append(points, 1);
        IVector_FLOAT_Append(points, 3);
        IVector_FLOAT_get_Size(points, &size);
        IVector_FLOAT_GetView(points, &view);
        IVectorView_FLOAT_GetAt(view, 1, &a);
        IVectorView_FLOAT_Release(view);
        check(size == 2 && a == 3, "it keeps its numbers, %u, %.1f", size, a);
        IVector_FLOAT_Release(points);
        change_view(-1, -1, 2.5f, FALSE);
        check(zoom() == 3, "and zooming ends at one, %.1f", zoom());
    }
    unload(object);
}

/* ---- fingers ---- */

static void drag(UINT32 id, int x0, int y0, int x1, int y1, int steps, DWORD ms, DWORD hold)
{
    int i;

    step_ms = ms;
    touch(id, x0, y0, DOWN);
    for (i = 1; i <= steps; i++) touch(id, x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, MOVE);
    if (hold) { step_ms = hold; touch(id, x1, y1, MOVE); }
    step_ms = ms;
    touch(id, x1, y1, UP);
}

static void check_fingers(void)
{
    IInputInjectorStatics *statics = get_factory(L"Windows.UI.Input.Preview.Injection.InputInjector", &IID_IInputInjectorStatics);
    IInspectable *object;
    IButtonBase *button;
    IUIElement *ui;
    EventRegistrationToken token;
    double before, after;

    if (!statics) return;
    IInputInjectorStatics_TryCreate(statics, &injector);
    IInputInjectorStatics_Release(statics);
    if (!injector) { check(0, "InputInjector.TryCreate"); return; }
    IInputInjector_InitializeTouchInjection(injector, InjectedInputVisualizationMode_None);
    object = load(L"VerticalScrollBarVisibility='Hidden'", L"Vertical");
    if (!object) return;
    button = (void *)find(object, L"b1", &IID_IButtonBase);
    IButtonBase_add_Click(button, (void *)&click_handler, &token);
    IButtonBase_QueryInterface(button, &IID_IUIElement, (void **)&ui);
    IUIElement_add_PointerCanceled(ui, (void *)&canceled_handler, &token);

    touch(1, 50, 150, DOWN);
    touch(1, 51, 152, MOVE);
    touch(1, 51, 152, UP);
    pump(200);
    check(click_count == 1 && !started_count && offset() == 0, "a tap on a button in the ScrollViewer clicks it, %d", click_count);

    reset();
    drag(2, 50, 180, 50, 80, 10, 20, 200);
    check(near_to(offset(), 100, 12), "a finger moving up 100 scrolls that far, %.1f", offset());
    check(started_count == 1 && canceled_count == 1 && !click_count, "DirectManipulationStarted, the button's PointerCanceled and no Click, %d, %d, %d", started_count, canceled_count, click_count);
    pump(100);
    check(completed_count == 1 && !last_intermediate && !changed_after_completed && !inertial_count, "it had stopped: DirectManipulationCompleted as it lifts, %d", completed_count);
    check(intermediate_count > 3, "intermediate views on the way, %d", intermediate_count);

    reset();
    drag(3, 50, 180, 50, 90, 6, 10, 0);
    before = offset();
    check(completed_count == 0, "a finger lifted while it moves leaves the content going");
    pump(1500);
    after = offset();
    check(after > before + 30 && inertial_count > 2, "by its inertia, %.1f to %.1f, %d views", before, after, inertial_count);
    check(completed_count == 1 && !last_intermediate, "then DirectManipulationCompleted, %d", completed_count);

    reset();
    before = offset();
    drag(4, 50, 100, 160, 104, 8, 15, 100);
    check(offset() == before && !started_count, "a finger moving sideways doesn't scroll it, %.1f to %.1f", before, offset());
    IUIElement_Release(ui);
    IButtonBase_Release(button);
    unload(object);

    object = load(L"HorizontalScrollBarVisibility='Hidden' VerticalScrollMode='Disabled' HorizontalSnapPointsType='MandatorySingle' HorizontalSnapPointsAlignment='Near'", L"Horizontal");
    drag(5, 180, 50, 120, 52, 6, 10, 0);
    pump(1200);
    check(offset_h() == 100, "one mandatory snap point on, however fast, %.1f", offset_h());
    drag(6, 150, 50, 120, 52, 6, 20, 150);
    pump(600);
    check(offset_h() == 100, "back to it when the finger went less than half way, %.1f", offset_h());
    unload(object);

    object = load(L"HorizontalScrollBarVisibility='Hidden' VerticalScrollBarVisibility='Hidden' ZoomMode='Enabled'", L"Vertical");
    {
        struct contact both[2] = { { 7, 80, 100, DOWN }, { 8, 120, 100, DOWN } };
        int i;

        change_view(-1, 100, -1, FALSE);
        reset();
        step_ms = 20;
        touch_input(both, 2);
        for (i = 1; i <= 10; i++)
        {
            both[0].x = 80 - 4 * i;
            both[1].x = 120 + 4 * i;
            both[0].options = both[1].options = MOVE;
            touch_input(both, 2);
        }
        check(zoom() > 2.0f && zoom() < 3.2f, "two fingers moving apart zoom, %.2f", zoom());
        check(started_count == 1, "that is a direct manipulation too, %d", started_count);
        check(near_to((offset() + 100) / zoom(), 200, 6), "what is between them stays there, %.1f", (offset() + 100) / zoom());
        both[0].options = both[1].options = UP;
        touch_input(both, 2);
        pump(500);
        check(completed_count == 1, "and completed, %d", completed_count);
    }
    unload(object);

    /* a list, whose own ScrollViewer moves, and nothing is selected */
    {
        ISelector *selector;
        INT32 index = -2;
        HRESULT hr;
        IInspectable *list = xaml_load(L"<ListView" NS L" Width='200' Height='200' VerticalAlignment='Top' HorizontalAlignment='Left'>"
            L"<x:String>one</x:String><x:String>two</x:String><x:String>three</x:String><x:String>four</x:String><x:String>five</x:String>"
            L"<x:String>six</x:String><x:String>seven</x:String><x:String>eight</x:String><x:String>nine</x:String><x:String>ten</x:String></ListView>", &hr);
        IItemsControl *items;
        double y0, y1;

        show(list);
        pump(200);
        IInspectable_QueryInterface(list, &IID_ISelector, (void **)&selector);
        IInspectable_QueryInterface(list, &IID_IItemsControl, (void **)&items);
        {
            IItemContainerMapping *mapping;
            IDependencyObject *container = NULL;
            IGeneralTransform *transform;
            Point at = { 0, 0 }, to = { 0, 0 };

            IItemsControl_QueryInterface(items, &IID_IItemContainerMapping, (void **)&mapping);
            IItemContainerMapping_ContainerFromIndex(mapping, 3, &container);
            IItemContainerMapping_Release(mapping);
            IDependencyObject_QueryInterface(container, &IID_IUIElement, (void **)&ui);
            IDependencyObject_Release(container);
            IUIElement_TransformToVisual(ui, NULL, &transform);
            IGeneralTransform_TransformPoint(transform, at, &to);
            IGeneralTransform_Release(transform);
            y0 = to.Y;
            drag(9, 50, 180, 50, 100, 8, 20, 200);
            IUIElement_TransformToVisual(ui, NULL, &transform);
            IGeneralTransform_TransformPoint(transform, at, &to);
            IGeneralTransform_Release(transform);
            y1 = to.Y;
            IUIElement_Release(ui);
        }
        ISelector_get_SelectedIndex(selector, &index);
        check(near_to(y0 - y1, 80, 12) && index == -1, "a finger scrolls a ListView and selects nothing, %.1f, %d", y0 - y1, index);
        touch(10, 50, 100, DOWN);
        touch(10, 50, 100, UP);
        pump(200);
        ISelector_get_SelectedIndex(selector, &index);
        check(index >= 0, "a tap selects, %d", index);
        ISelector_Release(selector);
        IItemsControl_Release(items);
        IVector_UIElement_Clear(children);
        IInspectable_Release(list);
    }
    IInputInjector_Release(injector);
}

static void CALLBACK verify(HWND window, UINT msg, UINT_PTR id, DWORD time)
{
    IApplicationStatics *statics;
    IApplication *app;

    KillTimer(window, id);
    EnumThreadWindows(GetCurrentThreadId(), find_core_hwnd, (LPARAM)&hwnd);
    check(hwnd != NULL, "the window is there");
    SetForegroundWindow(hwnd);
    pump(200);
    check_before_layout();
    check_spacing();
    check_views();
    check_snapping();
    check_fingers();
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
static HRESULT WINAPI app_GetRuntimeClassName(IApplicationOverrides *iface, HSTRING *name) { *name = hs(L"XamlScroll.App"); return S_OK; }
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
