/* Event test for wine-pogue's Windows.UI.Xaml: which events the controls raise, in which order, with what, and what an
 * app's Cancel or Handled does
 *
 * Usage: xamlevents.exe. Prints each check and exits 0 when all pass. */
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
#define WIDL_using_Windows_UI_Xaml_Interop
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


/* a member of an interface by its place in the vtable: the newer ones are in no public header */
struct slot { GUID iid; int index; };

static const struct slot ITextBox2_add_Paste = {{0xf7168c00,0x1432,0x462a,{0x94,0x05,0x38,0xf3,0x85,0xbf,0xc3,0x7c}}, 18};
static const struct slot ITextBox6_add_CopyingToClipboard = {{0x41ff2d07,0x5085,0x4e52,{0xa5,0x1c,0xf9,0x4b,0x06,0xcd,0x55,0x8b}}, 12};
static const struct slot ITextBox6_add_CuttingToClipboard = {{0x41ff2d07,0x5085,0x4e52,{0xa5,0x1c,0xf9,0x4b,0x06,0xcd,0x55,0x8b}}, 14};
static const struct slot ITextBox8_add_SelectionChanging = {{0x1eb6d027,0x0317,0x5c37,{0x8a,0xea,0xf7,0x47,0xae,0x7f,0x04,0x63}}, 14};
static const struct slot ITextBox_add_SelectionChanged = {{0xe48f5a8b,0x1dff,0x4352,{0xa1,0xf4,0xe5,0x16,0x51,0x4e,0xc8,0x82}}, 32};
static const struct slot ITextBox_add_TextChanged = {{0xe48f5a8b,0x1dff,0x4352,{0xa1,0xf4,0xe5,0x16,0x51,0x4e,0xc8,0x82}}, 30};
static const struct slot ITextBox3_add_TextChanging = {{0x7df18c3c,0x2826,0x425e,{0x9a,0x94,0x00,0xb7,0xf7,0x3f,0x37,0x56}}, 18};
static const struct slot ITextBox8_PasteFromClipboard = {{0x1eb6d027,0x0317,0x5c37,{0x8a,0xea,0xf7,0x47,0xae,0x7f,0x04,0x63}}, 18};
static const struct slot ITextBox8_CopySelectionToClipboard = {{0x1eb6d027,0x0317,0x5c37,{0x8a,0xea,0xf7,0x47,0xae,0x7f,0x04,0x63}}, 19};
static const struct slot ITextBox8_CutSelectionToClipboard = {{0x1eb6d027,0x0317,0x5c37,{0x8a,0xea,0xf7,0x47,0xae,0x7f,0x04,0x63}}, 20};
static const struct slot ITextBox_SelectAll = {{0xe48f5a8b,0x1dff,0x4352,{0xa1,0xf4,0xe5,0x16,0x51,0x4e,0xc8,0x82}}, 37};
static const struct slot IPasswordBox4_add_PasswordChanging = {{0x569f4343,0x8e6c,0x44bf,{0x80,0x8d,0x0e,0x03,0x96,0x4e,0xd3,0x2f}}, 6};
static const struct slot IPasswordBox_add_PasswordChanged = {{0x02b9aa11,0x0b47,0x4e7d,{0xad,0x91,0x3a,0x41,0x68,0xed,0x23,0x0d}}, 14};
static const struct slot IPasswordBox_put_Password = {{0x02b9aa11,0x0b47,0x4e7d,{0xad,0x91,0x3a,0x41,0x68,0xed,0x23,0x0d}}, 7};
static const struct slot IAppBar_add_Opened = {{0x7b0fc253,0x86a5,0x4b43,{0x98,0x72,0x0b,0x8a,0x62,0x34,0xb7,0x4b}}, 10};
static const struct slot IAppBar_add_Closed = {{0x7b0fc253,0x86a5,0x4b43,{0x98,0x72,0x0b,0x8a,0x62,0x34,0xb7,0x4b}}, 12};
static const struct slot IAppBar3_add_Opening = {{0x982b001f,0x752e,0x4e7a,{0xb0,0x55,0x54,0x80,0x2c,0x9e,0xa7,0x49}}, 7};
static const struct slot IAppBar3_add_Closing = {{0x982b001f,0x752e,0x4e7a,{0xb0,0x55,0x54,0x80,0x2c,0x9e,0xa7,0x49}}, 9};
static const struct slot IAppBar_put_IsOpen = {{0x7b0fc253,0x86a5,0x4b43,{0x98,0x72,0x0b,0x8a,0x62,0x34,0xb7,0x4b}}, 7};
static const struct slot IPivot_add_PivotItemLoading = {{0x103e9b13,0x3400,0x4a16,{0x90,0xb9,0x69,0x12,0xbf,0x06,0x97,0x4e}}, 20};
static const struct slot IPivot_add_PivotItemLoaded = {{0x103e9b13,0x3400,0x4a16,{0x90,0xb9,0x69,0x12,0xbf,0x06,0x97,0x4e}}, 22};
static const struct slot IPivot_add_PivotItemUnloading = {{0x103e9b13,0x3400,0x4a16,{0x90,0xb9,0x69,0x12,0xbf,0x06,0x97,0x4e}}, 24};
static const struct slot IPivot_add_PivotItemUnloaded = {{0x103e9b13,0x3400,0x4a16,{0x90,0xb9,0x69,0x12,0xbf,0x06,0x97,0x4e}}, 26};
static const struct slot IPivot_add_SelectionChanged = {{0x103e9b13,0x3400,0x4a16,{0x90,0xb9,0x69,0x12,0xbf,0x06,0x97,0x4e}}, 18};
static const struct slot IPivot_put_SelectedIndex = {{0x103e9b13,0x3400,0x4a16,{0x90,0xb9,0x69,0x12,0xbf,0x06,0x97,0x4e}}, 13};
static const struct slot ISemanticZoom_add_ViewChangeStarted = {{0x019fff21,0xece6,0x4fbc,{0xbf,0x40,0x89,0x38,0xd4,0x81,0x3e,0x27}}, 14};
static const struct slot ISemanticZoom_add_ViewChangeCompleted = {{0x019fff21,0xece6,0x4fbc,{0xbf,0x40,0x89,0x38,0xd4,0x81,0x3e,0x27}}, 16};
static const struct slot ISemanticZoom_ToggleActiveView = {{0x019fff21,0xece6,0x4fbc,{0xbf,0x40,0x89,0x38,0xd4,0x81,0x3e,0x27}}, 18};
static const struct slot IFlyoutBase2_add_Closing = {{0xf82b435e,0x65b3,0x41c6,{0xa9,0xe2,0x77,0xb6,0x7b,0xc4,0xc0,0x0c}}, 15};
static const struct slot IFlyoutBase_add_Closed = {{0x723eea0b,0xd12e,0x430d,{0xa9,0xf0,0x9b,0xb3,0x2b,0xbf,0x99,0x13}}, 10};
static const struct slot IFlyoutBase_Hide = {{0x723eea0b,0xd12e,0x430d,{0xa9,0xf0,0x9b,0xb3,0x2b,0xbf,0x99,0x13}}, 15};
static const struct slot IFrame_add_NavigationStopped = {{0x68ea500b,0x3fe9,0x4735,{0xb6,0xa0,0xe7,0x60,0x19,0x33,0xb0,0x89}}, 20};
static const struct slot IFrame_add_Navigating = {{0x68ea500b,0x3fe9,0x4735,{0xb6,0xa0,0xe7,0x60,0x19,0x33,0xb0,0x89}}, 16};
static const struct slot IFrame_add_Navigated = {{0x68ea500b,0x3fe9,0x4735,{0xb6,0xa0,0xe7,0x60,0x19,0x33,0xb0,0x89}}, 14};
static const struct slot IFrame_Navigate = {{0x68ea500b,0x3fe9,0x4735,{0xb6,0xa0,0xe7,0x60,0x19,0x33,0xb0,0x89}}, 24};
static const struct slot ICollectionViewSource_put_Source = {{0xa66a1146,0xd2fb,0x4ead,{0xbe,0x9f,0x35,0x78,0xa4,0x66,0xdc,0xfe}}, 7};
static const struct slot ICollectionViewSource_get_View = {{0xa66a1146,0xd2fb,0x4ead,{0xbe,0x9f,0x35,0x78,0xa4,0x66,0xdc,0xfe}}, 8};
static const struct slot ICollectionView_add_CurrentChanging = {{0x8be8bfe4,0xdbef,0x44df,{0x81,0x26,0xa3,0x1a,0x89,0x12,0x1d,0xdc}}, 14};
static const struct slot ICollectionView_add_CurrentChanged = {{0x8be8bfe4,0xdbef,0x44df,{0x81,0x26,0xa3,0x1a,0x89,0x12,0x1d,0xdc}}, 12};
static const struct slot ICollectionView_MoveCurrentToPosition = {{0x8be8bfe4,0xdbef,0x44df,{0x81,0x26,0xa3,0x1a,0x89,0x12,0x1d,0xdc}}, 17};
static const struct slot IItemContainerGenerator_add_ItemsChanged = {{0x40765f00,0x83f0,0x4d7f,{0xb1,0xb8,0xf1,0x9d,0xe4,0xf1,0xd5,0xda}}, 6};
static const struct slot IListViewBase_add_DragItemsStarting = {{0x3d0813ba,0x6890,0x4537,{0xbf,0xe5,0x79,0x6d,0x94,0x58,0xed,0xd6}}, 25};
static const struct slot IListViewBase4_add_DragItemsCompleted = {{0x18b7792b,0x11dc,0x4eb6,{0xa7,0xbc,0x74,0x1a,0xdb,0x3e,0xeb,0x79}}, 9};
static const struct slot ITextBlock6_add_IsTextTrimmedChanged = {{0x31816cd9,0x0404,0x410f,{0x91,0xec,0x33,0xb0,0xa0,0xbb,0x92,0xb2}}, 10};
static const struct slot ITextBlock6_get_IsTextTrimmed = {{0x31816cd9,0x0404,0x410f,{0x91,0xec,0x33,0xb0,0xa0,0xbb,0x92,0xb2}}, 6};
static const struct slot ICommandBar_get_PrimaryCommands = {{0x98bc4280,0x4a3d,0x4cee,{0xbd,0x07,0x22,0xce,0x94,0xc5,0xaf,0x76}}, 6};
static const struct slot INavigatingCancelEventArgs_put_Cancel = {{0xfd1d67ae,0xeafb,0x4079,{0xbe,0x80,0x6d,0xc9,0x2a,0x03,0xae,0xdf}}, 7};
static const struct slot ICurrentChangingEventArgs_put_Cancel = {{0xf9891e29,0x51cc,0x47dd,{0xa5,0xb9,0x35,0xdc,0x49,0x14,0xaf,0x69}}, 7};
static const struct slot IFlyoutBaseClosingEventArgs_put_Cancel = {{0xd075852d,0xb09a,0x4fd1,{0xb0,0x05,0xdb,0x2b,0xa0,0x12,0x06,0xfb}}, 7};
static const struct slot ITextBoxSelectionChangingEventArgs_put_Cancel = {{0x847a24dd,0x9abe,0x52df,{0xa8,0x0a,0x0c,0xce,0x4b,0x49,0x66,0x32}}, 9};
static const struct slot ITextBoxSelectionChangingEventArgs_get_SelectionStart = {{0x847a24dd,0x9abe,0x52df,{0xa8,0x0a,0x0c,0xce,0x4b,0x49,0x66,0x32}}, 6};
static const struct slot ITextBoxSelectionChangingEventArgs_get_SelectionLength = {{0x847a24dd,0x9abe,0x52df,{0xa8,0x0a,0x0c,0xce,0x4b,0x49,0x66,0x32}}, 7};
static const struct slot ITextControlPasteEventArgs_put_Handled = {{0x4bd1d625,0x221a,0x477e,{0xbb,0x2c,0xad,0x0c,0x1e,0xd1,0x25,0xe7}}, 7};
static const struct slot ITextControlCopyingToClipboardEventArgs_put_Handled = {{0xe405ef19,0xd0df,0x43da,{0xac,0xe6,0x16,0xf9,0x11,0x38,0x68,0xc3}}, 7};
static const struct slot IDragItemsCompletedEventArgs_get_DropResult = {{0xaf05f22f,0x9e78,0x4b21,{0x9a,0x8e,0x41,0xc2,0xd1,0x36,0x7a,0x2a}}, 7};
static const struct slot IItemsChangedEventArgs_get_Action = {{0xe8b45568,0x7d10,0x421e,{0xbe,0x29,0x81,0x83,0x9a,0x91,0xde,0x20}}, 6};
static const struct slot IItemsChangedEventArgs_get_ItemCount = {{0xe8b45568,0x7d10,0x421e,{0xbe,0x29,0x81,0x83,0x9a,0x91,0xde,0x20}}, 9};

/* ---- handlers: each adds its event's name to the log, and may answer through the arguments ---- */

static char events[1024];
static const char *answer_to;           /* the event whose arguments get TRUE for Cancel or Handled */
static struct slot answer_with;
static INT32 told[2];                   /* what the arguments said last */

struct handler
{
    const void *const *lpVtbl;
    const char *name;
};

static HRESULT WINAPI handler_QueryInterface(IUnknown *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IMarshal)) { *out = NULL; return E_NOINTERFACE; }
    *out = iface;
    return S_OK;
}
static ULONG WINAPI handler_AddRef(IUnknown *iface) { return 2; }
static ULONG WINAPI handler_Release(IUnknown *iface) { return 1; }

static HRESULT call(void *object, const struct slot *slot, void *arg)
{
    typedef HRESULT (WINAPI *fn)(void *iface, void *arg);
    IUnknown *iface = NULL;
    HRESULT hr = IUnknown_QueryInterface((IUnknown *)object, &slot->iid, (void **)&iface);

    if (FAILED(hr)) return hr;
    hr = ((fn)(*(void ***)iface)[slot->index])(iface, arg);
    IUnknown_Release(iface);
    return hr;
}

static HRESULT WINAPI handler_Invoke(IUnknown *iface, IInspectable *sender, IInspectable *args)
{
    struct handler *handler = (struct handler *)iface;

    if (events[0]) strcat(events, " ");
    if (strlen(events) + strlen(handler->name) < sizeof(events) - 2) strcat(events, handler->name);
    if (!sender) strcat(events, "(no sender)");
    if (args)
    {
        if (call(args, &ITextBoxSelectionChangingEventArgs_get_SelectionStart, &told[0]) == S_OK)
            call(args, &ITextBoxSelectionChangingEventArgs_get_SelectionLength, &told[1]);
        if (call(args, &IItemsChangedEventArgs_get_Action, &told[0]) == S_OK)
            call(args, &IItemsChangedEventArgs_get_ItemCount, &told[1]);
        call(args, &IDragItemsCompletedEventArgs_get_DropResult, &told[0]);
    }
    if (answer_to && !strcmp(answer_to, handler->name)) call(args, &answer_with, (void *)TRUE);
    return S_OK;
}

static const void *const handler_vtbl[] = { handler_QueryInterface, handler_AddRef, handler_Release, handler_Invoke };

static void hear(void *object, const char *name, const struct slot *slot)
{
    typedef HRESULT (WINAPI *fn)(void *iface, void *handler, EventRegistrationToken *token);
    struct handler *handler = calloc(1, sizeof(*handler));
    EventRegistrationToken token;
    IUnknown *iface = NULL;
    HRESULT hr;

    handler->lpVtbl = handler_vtbl;
    handler->name = name;
    if (SUCCEEDED(hr = IUnknown_QueryInterface((IUnknown *)object, &slot->iid, (void **)&iface)))
    {
        hr = ((fn)(*(void ***)iface)[slot->index])(iface, handler, &token);
        IUnknown_Release(iface);
    }
    if (hr != S_OK) check(0, "add_%s, hr %#lx", name, hr);
}

static void clear(void)
{
    events[0] = 0;
    answer_to = NULL;
    told[0] = told[1] = -1;
}

#define raised(expected, what) check(!strcmp(events, expected), "%s: \"%s\"", what, events)

static void answer(const char *name, const struct slot *slot)
{
    answer_to = name;
    answer_with = *slot;
}

static void unload(IInspectable *object)
{
    IVector_UIElement_Clear(children);
    pump(100);
    IInspectable_Release(object);
}

static void set_clipboard(const WCHAR *text)
{
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (wcslen(text) + 1) * sizeof(WCHAR));

    wcscpy(GlobalLock(mem), text);
    GlobalUnlock(mem);
    OpenClipboard(NULL);
    EmptyClipboard();
    SetClipboardData(CF_UNICODETEXT, mem);
    CloseClipboard();
}

static BOOL text_is(ITextBox *box, const WCHAR *expected)
{
    HSTRING str = NULL;
    BOOL ret;

    ITextBox_get_Text(box, &str);
    ret = !wcscmp(WindowsGetStringRawBuffer(str, NULL), expected);
    WindowsDeleteString(str);
    return ret;
}

static void check_text(void)
{
    IInspectable *object;
    ITextBox *box;
    HSTRING str;
    HRESULT hr;
    INT32 value;

    object = xaml_load(L"<TextBox" NS L" Text='one two' Width='200' Height='40'/>", &hr);
    IInspectable_QueryInterface(object, &IID_ITextBox, (void **)&box);
    show(object);
    pump(200);
    hear(box, "SelectionChanging", &ITextBox8_add_SelectionChanging);
    hear(box, "SelectionChanged", &ITextBox_add_SelectionChanged);
    hear(box, "TextChanging", &ITextBox3_add_TextChanging);
    hear(box, "TextChanged", &ITextBox_add_TextChanged);
    hear(box, "Paste", &ITextBox2_add_Paste);
    hear(box, "Copying", &ITextBox6_add_CopyingToClipboard);
    hear(box, "Cutting", &ITextBox6_add_CuttingToClipboard);

    clear();
    ITextBox_Select(box, 4, 3);
    pump(100);
    raised("SelectionChanging SelectionChanged", "a selection");
    check(told[0] == 4 && told[1] == 3, "SelectionChanging tells of the one to come, %ld, %ld", told[0], told[1]);
    clear();
    answer("SelectionChanging", &ITextBoxSelectionChangingEventArgs_put_Cancel);
    ITextBox_SelectAll(box);
    pump(100);
    raised("SelectionChanging", "a selection cancelled");
    ITextBox_get_SelectionStart(box, &value);
    check(value == 4, "the selection stays, %ld", value);

    set_clipboard(L"three");
    clear();
    answer("Copying", &ITextControlCopyingToClipboardEventArgs_put_Handled);
    call(box, &ITextBox8_CopySelectionToClipboard, NULL);
    raised("Copying", "a copy the app handles");
    check(IsClipboardFormatAvailable(CF_UNICODETEXT), "leaves the clipboard as it was");
    clear();
    answer("Paste", &ITextControlPasteEventArgs_put_Handled);
    call(box, &ITextBox8_PasteFromClipboard, NULL);
    pump(100);
    raised("Paste", "a paste the app handles");
    check(text_is(box, L"one two"), "changes nothing");
    clear();
    call(box, &ITextBox8_PasteFromClipboard, NULL);
    pump(100);
    check(strstr(events, "Paste") == events && strstr(events, "TextChanging") && strstr(events, "TextChanged") &&
          strstr(events, "TextChanging") < strstr(events, "TextChanged"), "a paste: \"%s\"", events);
    check(text_is(box, L"one three"), "pastes");
    ITextBox_Select(box, 0, 4);
    pump(100);
    clear();
    call(box, &ITextBox8_CutSelectionToClipboard, NULL);
    pump(100);
    check(strstr(events, "Cutting") == events && text_is(box, L"three"), "a cut: \"%s\"", events);
    ITextBox_Release(box);
    unload(object);

    object = xaml_load(L"<TextBox" NS L" CharacterCasing='Upper'/>", &hr);
    IInspectable_QueryInterface(object, &IID_ITextBox, (void **)&box);
    show(object);
    pump(200);
    call(box, &ITextBox8_PasteFromClipboard, NULL);
    check(text_is(box, L"ONE "), "CharacterCasing holds for what is pasted");
    str = hs(L"set");
    ITextBox_put_Text(box, str);
    WindowsDeleteString(str);
    check(text_is(box, L"set"), "and not for what the app sets");
    ITextBox_Release(box);
    unload(object);

    object = xaml_load(L"<PasswordBox" NS L"/>", &hr);
    show(object);
    pump(100);
    hear(object, "PasswordChanging", &IPasswordBox4_add_PasswordChanging);
    hear(object, "PasswordChanged", &IPasswordBox_add_PasswordChanged);
    clear();
    str = hs(L"secret");
    call(object, &IPasswordBox_put_Password, str);
    WindowsDeleteString(str);
    pump(100);
    raised("PasswordChanging PasswordChanged", "a password");
    unload(object);
}

static void check_navigation(void)
{
    typedef HRESULT (WINAPI *navigate_fn)(void *iface, TypeName type, IInspectable *parameter, boolean *value);
    IInspectable *object;
    TypeName type;
    IFrame *frame;
    boolean ret = 2;
    HRESULT hr;

    object = xaml_load(L"<Frame" NS L"/>", &hr);
    IInspectable_QueryInterface(object, &IID_IFrame, (void **)&frame);
    hear(frame, "Navigating", &IFrame_add_Navigating);
    hear(frame, "Navigated", &IFrame_add_Navigated);
    hear(frame, "NavigationStopped", &IFrame_add_NavigationStopped);
    type.Name = hs(L"Windows.UI.Xaml.Controls.Page");
    type.Kind = TypeKind_Metadata;
    clear();
    answer("Navigating", &INavigatingCancelEventArgs_put_Cancel);
    hr = ((navigate_fn)(*(void ***)frame)[IFrame_Navigate.index])(frame, type, NULL, &ret);
    check(hr == S_OK && ret == 1, "a navigation cancelled, hr %#lx, %d", hr, ret);
    raised("Navigating NavigationStopped", "it");
    clear();
    hr = ((navigate_fn)(*(void ***)frame)[IFrame_Navigate.index])(frame, type, NULL, &ret);
    check(hr == S_OK && ret, "a navigation, hr %#lx, %d", hr, ret);
    raised("Navigating Navigated", "it");
    WindowsDeleteString(type.Name);
    IFrame_Release(frame);
    IInspectable_Release(object);
}

static IInspectable *new_items(UINT32 count)   /* an ItemsControl with that many strings */
{
    WCHAR text[1024];
    HRESULT hr;
    UINT32 i;

    wcscpy(text, L"<ListView" NS L" Width='200' Height='300' VerticalAlignment='Top' HorizontalAlignment='Left'>");
    for (i = 0; i < count; i++) swprintf(text + wcslen(text), 64, L"<x:String>%u</x:String>", i);
    wcscat(text, L"</ListView>");
    return xaml_load(text, &hr);
}

static void check_views(void)
{
    typedef HRESULT (WINAPI *move_fn)(void *iface, INT32 index, boolean *value);
    IActivationFactory *factory = get_factory(L"Windows.UI.Xaml.Data.CollectionViewSource", &IID_IActivationFactory);
    IObservableVector_IInspectable *items;
    IInspectable *source, *list = new_items(3);
    IItemsControl *control;
    IUnknown *view = NULL, *iface;
    boolean ret;

    IActivationFactory_ActivateInstance(factory, &source);
    IActivationFactory_Release(factory);
    IInspectable_QueryInterface(list, &IID_IItemsControl, (void **)&control);
    IItemsControl_get_Items(control, &items);
    call(source, &ICollectionViewSource_put_Source, items);
    call(source, &ICollectionViewSource_get_View, &view);
    if (view && SUCCEEDED(IUnknown_QueryInterface(view, &ICollectionView_MoveCurrentToPosition.iid, (void **)&iface)))
    {
        hear(view, "CurrentChanging", &ICollectionView_add_CurrentChanging);
        hear(view, "CurrentChanged", &ICollectionView_add_CurrentChanged);
        clear();
        ((move_fn)(*(void ***)iface)[ICollectionView_MoveCurrentToPosition.index])(iface, 1, &ret);
        raised("CurrentChanging CurrentChanged", "another current item");
        clear();
        answer("CurrentChanging", &ICurrentChangingEventArgs_put_Cancel);
        ((move_fn)(*(void ***)iface)[ICollectionView_MoveCurrentToPosition.index])(iface, 2, &ret);
        raised("CurrentChanging", "a change cancelled");
        IUnknown_Release(iface);
    }
    else check(0, "no view");
    if (view) IUnknown_Release(view);
    IObservableVector_IInspectable_Release(items);
    IItemsControl_Release(control);
    IInspectable_Release(source);
    IInspectable_Release(list);
}

static void check_items(void)
{
    IInspectable *list = new_items(3), *item;
    IItemContainerGenerator *generator = NULL;
    IItemsControl *control;
    IObservableVector_IInspectable *collection;
    IVector_IInspectable *items;

    show(list);
    pump(200);
    IInspectable_QueryInterface(list, &IID_IItemsControl, (void **)&control);
    IItemsControl_get_ItemContainerGenerator(control, &generator);
    IItemsControl_get_Items(control, &collection);
    IObservableVector_IInspectable_QueryInterface(collection, &IID_IVector_IInspectable, (void **)&items);
    hear(generator, "ItemsChanged", &IItemContainerGenerator_add_ItemsChanged);
    IVector_IInspectable_GetAt(items, 0, &item);
    clear();
    IVector_IInspectable_Append(items, item);
    check(told[0] == 1 && told[1] == 1, "an item added: \"%s\", action %ld, %ld items", events, told[0], told[1]);
    clear();
    IVector_IInspectable_RemoveAt(items, 1);
    check(told[0] == 2 && told[1] == 1, "one removed: \"%s\", action %ld, %ld items", events, told[0], told[1]);
    clear();
    IVector_IInspectable_SetAt(items, 0, item);
    raised("", "one replaced");
    clear();
    IVector_IInspectable_Clear(items);
    check(!told[0] && !told[1], "all gone: \"%s\", action %ld, %ld items", events, told[0], told[1]);
    IInspectable_Release(item);
    IVector_IInspectable_Release(items);
    IObservableVector_IInspectable_Release(collection);
    IItemContainerGenerator_Release(generator);
    IItemsControl_Release(control);
    unload(list);
}

static void check_bars(void)
{
    IObservableVector_ICommandBarElement *commands = NULL;
    IVector_ICommandBarElement *vector;
    ICommandBarElement *element;
    IInspectable *object, *button;
    HRESULT hr;

    object = xaml_load(L"<CommandBar" NS L" VerticalAlignment='Top'><AppBarButton Label='one'/></CommandBar>", &hr);
    show(object);
    pump(200);
    hear(object, "Opening", &IAppBar3_add_Opening);
    hear(object, "Opened", &IAppBar_add_Opened);
    hear(object, "Closing", &IAppBar3_add_Closing);
    hear(object, "Closed", &IAppBar_add_Closed);
    clear();
    call(object, &IAppBar_put_IsOpen, (void *)TRUE);
    pump(500);
    raised("Opening Opened", "a bar opens");
    clear();
    call(object, &IAppBar_put_IsOpen, (void *)FALSE);
    pump(500);
    raised("Closing Closed", "and closes");

    call(object, &ICommandBar_get_PrimaryCommands, &commands);
    if (commands)
    {
        static const struct slot changed = {{0},6};
        struct slot slot = changed;

        slot.iid = IID_IObservableVector_ICommandBarElement;
        hear(commands, "VectorChanged", &slot);
        button = xaml_load(L"<AppBarButton" NS L" Label='two'/>", &hr);
        IInspectable_QueryInterface(button, &IID_ICommandBarElement, (void **)&element);
        IObservableVector_ICommandBarElement_QueryInterface(commands, &IID_IVector_ICommandBarElement, (void **)&vector);
        clear();
        IVector_ICommandBarElement_Append(vector, element);
        raised("VectorChanged", "a command added");
        IVector_ICommandBarElement_Release(vector);
        ICommandBarElement_Release(element);
        IInspectable_Release(button);
        IObservableVector_ICommandBarElement_Release(commands);
    }
    unload(object);
}

static void check_pivot(void)
{
    IInspectable *object;
    HRESULT hr;

    object = xaml_load(L"<Pivot" NS L" Title='title'><PivotItem Header='a'><Grid/></PivotItem><PivotItem Header='b'><Grid/></PivotItem></Pivot>", &hr);
    hear(object, "Loading", &IPivot_add_PivotItemLoading);
    hear(object, "Loaded", &IPivot_add_PivotItemLoaded);
    hear(object, "Unloading", &IPivot_add_PivotItemUnloading);
    hear(object, "Unloaded", &IPivot_add_PivotItemUnloaded);
    hear(object, "SelectionChanged", &IPivot_add_SelectionChanged);
    clear();
    show(object);
    pump(300);
    raised("Loading SelectionChanged Loaded", "a Pivot shows");
    clear();
    call(object, &IPivot_put_SelectedIndex, (void *)1);
    pump(300);
    raised("Unloading Loading SelectionChanged Loaded Unloaded", "another item from code");
    unload(object);
}

static void check_zoom(void)
{
    IInspectable *object;
    HRESULT hr;

    object = xaml_load(L"<SemanticZoom" NS L"><SemanticZoom.ZoomedInView><ListView/></SemanticZoom.ZoomedInView>"
                       L"<SemanticZoom.ZoomedOutView><ListView/></SemanticZoom.ZoomedOutView></SemanticZoom>", &hr);
    show(object);
    pump(200);
    hear(object, "Started", &ISemanticZoom_add_ViewChangeStarted);
    hear(object, "Completed", &ISemanticZoom_add_ViewChangeCompleted);
    clear();
    call(object, &ISemanticZoom_ToggleActiveView, NULL);
    pump(500);
    raised("Started Completed", "the other view");
    unload(object);
}

static void check_flyout(void)
{
    IInspectable *object, *flyout;
    IFlyoutBase *base;
    IFrameworkElement *fe;
    HRESULT hr;

    object = xaml_load(L"<Grid" NS L" Background='White'/>", &hr);
    flyout = xaml_load(L"<Flyout" NS L"><Grid Width='50' Height='50'/></Flyout>", &hr);
    show(object);
    pump(100);
    hear(flyout, "Closing", &IFlyoutBase2_add_Closing);
    hear(flyout, "Closed", &IFlyoutBase_add_Closed);
    IInspectable_QueryInterface(flyout, &IID_IFlyoutBase, (void **)&base);
    IInspectable_QueryInterface(object, &IID_IFrameworkElement, (void **)&fe);
    IFlyoutBase_ShowAt(base, fe);
    pump(300);
    clear();
    answer("Closing", &IFlyoutBaseClosingEventArgs_put_Cancel);
    IFlyoutBase_Hide(base);
    pump(300);
    raised("Closing", "a flyout the app keeps open");
    clear();
    IFlyoutBase_Hide(base);
    pump(300);
    raised("Closing Closed", "a flyout closes");
    IFrameworkElement_Release(fe);
    IFlyoutBase_Release(base);
    IInspectable_Release(flyout);
    unload(object);
}

static void check_trimming(void)
{
    IInspectable *object, *text;
    IFrameworkElement *fe;
    boolean trimmed = 2;
    double width1, height1;
    HRESULT hr;

    object = xaml_load(L"<StackPanel" NS L" HorizontalAlignment='Left'><TextBlock x:Name='line' Width='400' TextTrimming='CharacterEllipsis' Text='a line of text that is not short'/>"
                       L"<TextBlock x:Name='lines' Width='60' TextWrapping='Wrap' Text='several words that take many lines in so little room'/>"
                       L"<TextBlock x:Name='two' Width='60' TextWrapping='Wrap' TextTrimming='WordEllipsis' MaxLines='2' Text='several words that take many lines in so little room'/>"
                       L"<TextBlock x:Name='tight' Width='60' TextLineBounds='Tight' Text='one'/></StackPanel>", &hr);
    show(object);
    pump(200);
    text = find(object, L"line", &IID_IInspectable);
    hear(text, "IsTextTrimmedChanged", &ITextBlock6_add_IsTextTrimmedChanged);
    call(text, &ITextBlock6_get_IsTextTrimmed, &trimmed);
    check(trimmed == 0, "a text with room isn't trimmed, %d", trimmed);
    clear();
    IInspectable_QueryInterface(text, &IID_IFrameworkElement, (void **)&fe);
    IFrameworkElement_put_Width(fe, 50);
    pump(200);
    raised("IsTextTrimmedChanged", "less room");
    call(text, &ITextBlock6_get_IsTextTrimmed, &trimmed);
    check(trimmed == 1, "it is trimmed, %d", trimmed);
    IFrameworkElement_Release(fe);
    IInspectable_Release(text);

    fe = (void *)find(object, L"lines", &IID_IFrameworkElement);
    IFrameworkElement_get_ActualHeight(fe, &height1);
    IFrameworkElement_Release(fe);
    fe = (void *)find(object, L"two", &IID_IFrameworkElement);
    IFrameworkElement_get_ActualHeight(fe, &width1);
    trimmed = 2;
    call(fe, &ITextBlock6_get_IsTextTrimmed, &trimmed);
    IFrameworkElement_Release(fe);
    check(width1 > 25 && width1 < 45 && height1 > 2 * width1, "MaxLines is two lines, %.1f of %.1f", width1, height1);
    check(trimmed == 1, "and the rest is trimmed, %d", trimmed);
    fe = (void *)find(object, L"tight", &IID_IFrameworkElement);
    IFrameworkElement_get_ActualHeight(fe, &height1);
    IFrameworkElement_Release(fe);
    check(height1 > 7 && height1 < 14, "TextLineBounds leaves out what is above and below the letters, %.1f", height1);
    unload(object);
}

static void check_drawing(void)
{
    IInspectable *object;
    IFrameworkElement *fe;
    DWORD inner, outer;
    double height;
    int x, y, green = 0;
    HRESULT hr;

    object = xaml_load(L"<StackPanel" NS L" Background='White' HorizontalAlignment='Left' VerticalAlignment='Top' Width='300' Height='400'>"
                       L"<Border Width='100' Height='100' HorizontalAlignment='Left' BorderThickness='20' BorderBrush='#800000FF' Background='Red' BackgroundSizing='InnerBorderEdge'/>"
                       L"<Border Width='100' Height='100' HorizontalAlignment='Left' BorderThickness='20' BorderBrush='#800000FF' Background='Red' BackgroundSizing='OuterBorderEdge'/>"
                       L"<TextBox Width='200' Height='50' FontSize='28' PlaceholderText='MMMMMM' PlaceholderForeground='#00FF00'/>"
                       L"<ContentPresenter x:Name='wrapped' Width='60' TextWrapping='Wrap' MaxLines='2' Content='several words that take many lines in so little room'/>"
                       L"</StackPanel>", &hr);
    if (!object) { check(0, "loads, hr %#lx", hr); return; }
    show(object);
    pump(300);
    snapshot();
    inner = pixel(10, 50);
    outer = pixel(10, 150);
    check(pixel(50, 50) == 0xff0000 && pixel(50, 150) == 0xff0000, "both have their background, %06lx, %06lx", pixel(50, 50), pixel(50, 150));
    check(((inner >> 8) & 0xff) > 0x70 && (inner & 0xff) == 0xff, "with InnerBorderEdge the background ends at the border, %06lx", inner);
    check(((outer >> 8) & 0xff) < 0x10 && ((outer >> 16) & 0xff) > 0x70, "with OuterBorderEdge it goes on under it, %06lx", outer);
    for (y = 205; y < 245; y++) for (x = 5; x < 195; x++) if (pixel(x, y) == 0x00ff00) green++;
    check(green > 50, "the placeholder has its own colour, %d pixels", green);
    fe = (void *)find(object, L"wrapped", &IID_IFrameworkElement);
    IFrameworkElement_get_ActualHeight(fe, &height);
    IFrameworkElement_Release(fe);
    check(height > 25 && height < 45, "a ContentPresenter wraps its text to MaxLines, %.1f", height);
    unload(object);
}

static POINT screen_point(int x, int y)
{
    POINT pt = { x, y };
    ClientToScreen(hwnd, &pt);
    return pt;
}

static void mouse_input(int x, int y, DWORD flags)
{
    POINT pt = screen_point(x, y);
    INPUT input = { INPUT_MOUSE };
    int sw = GetSystemMetrics(SM_CXVIRTUALSCREEN) - 1, sh = GetSystemMetrics(SM_CYVIRTUALSCREEN) - 1;

    input.mi.dx = MulDiv(pt.x - GetSystemMetrics(SM_XVIRTUALSCREEN), 65535, sw);
    input.mi.dy = MulDiv(pt.y - GetSystemMetrics(SM_YVIRTUALSCREEN), 65535, sh);
    input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | flags;
    SendInput(1, &input, sizeof(input));
    pump(60);
}


static void drag_mouse(int x0, int y0, int x1, int y1)
{
    int i;

    mouse_input(x0, y0, 0);
    mouse_input(x0, y0, MOUSEEVENTF_LEFTDOWN);
    for (i = 1; i <= 8; i++) mouse_input(x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * i / 8, 0);
    mouse_input(x1, y1, MOUSEEVENTF_LEFTUP);
    pump(200);
}

static void item_middle(IInspectable *list, INT32 index, int *x, int *y)
{
    IItemContainerMapping *mapping;
    IDependencyObject *container = NULL;
    IGeneralTransform *transform;
    Point at = { 0, 0 }, to = { 0, 0 };
    IFrameworkElement *fe;
    IUIElement *ui;
    double height;

    *x = *y = 0;
    IInspectable_QueryInterface(list, &IID_IItemContainerMapping, (void **)&mapping);
    IItemContainerMapping_ContainerFromIndex(mapping, index, &container);
    IItemContainerMapping_Release(mapping);
    if (!container) { check(0, "item %d has no container", index); return; }
    IDependencyObject_QueryInterface(container, &IID_IUIElement, (void **)&ui);
    IDependencyObject_QueryInterface(container, &IID_IFrameworkElement, (void **)&fe);
    IFrameworkElement_get_ActualHeight(fe, &height);
    IUIElement_TransformToVisual(ui, NULL, &transform);
    IGeneralTransform_TransformPoint(transform, at, &to);
    IGeneralTransform_Release(transform);
    IFrameworkElement_Release(fe);
    IUIElement_Release(ui);
    IDependencyObject_Release(container);
    *x = to.X + 40;
    *y = to.Y + height / 2;
}

static WCHAR order_buffer[32];

static const WCHAR *order(IInspectable *list)
{
    IVector_IInspectable *items;
    IObservableVector_IInspectable *collection;
    IItemsControl *control;
    IPropertyValue *value;
    IInspectable *item;
    UINT32 i, size;
    HSTRING str;

    order_buffer[0] = 0;
    IInspectable_QueryInterface(list, &IID_IItemsControl, (void **)&control);
    IItemsControl_get_Items(control, &collection);
    IObservableVector_IInspectable_QueryInterface(collection, &IID_IVector_IInspectable, (void **)&items);
    IVector_IInspectable_get_Size(items, &size);
    for (i = 0; i < size && i < 30; i++)
    {
        IVector_IInspectable_GetAt(items, i, &item);
        IInspectable_QueryInterface(item, &IID_IPropertyValue, (void **)&value);
        IPropertyValue_GetString(value, &str);
        wcscat(order_buffer, WindowsGetStringRawBuffer(str, NULL));
        WindowsDeleteString(str);
        IPropertyValue_Release(value);
        IInspectable_Release(item);
    }
    IVector_IInspectable_Release(items);
    IObservableVector_IInspectable_Release(collection);
    IItemsControl_Release(control);
    return order_buffer;
}

static void check_drags(void)
{
    IInspectable *list = new_items(5);
    IListViewBase *base;
    IUIElement *ui;
    int x0, y0, x1, y1;

    show(list);
    pump(200);
    IInspectable_QueryInterface(list, &IID_IListViewBase, (void **)&base);
    IInspectable_QueryInterface(list, &IID_IUIElement, (void **)&ui);
    hear(list, "DragItemsStarting", &IListViewBase_add_DragItemsStarting);
    hear(list, "DragItemsCompleted", &IListViewBase4_add_DragItemsCompleted);
    item_middle(list, 0, &x0, &y0);
    item_middle(list, 2, &x1, &y1);
    clear();
    drag_mouse(x0, y0, x1, y1 + 8);
    raised("", "items stay where they are");
    IListViewBase_put_CanDragItems(base, TRUE);
    clear();
    drag_mouse(x0, y0, x1, y1 + 8);
    raised("DragItemsStarting DragItemsCompleted", "an item dragged");
    check(told[0] == 0, "and dropped on nothing that takes it, %ld", told[0]);
    IListViewBase_put_CanReorderItems(base, TRUE);
    IUIElement_put_AllowDrop(ui, TRUE);
    clear();
    drag_mouse(x0, y0, x1, y1 + 8);
    raised("DragItemsStarting DragItemsCompleted", "an item moved");
    check(!wcscmp(order(list), L"12034"), "after the third, %ls", order_buffer);
    pump(200);
    drag_mouse(x1, y1, x0, y0 - 8);
    check(!wcscmp(order(list), L"01234"), "and back, %ls", order_buffer);
    IUIElement_Release(ui);
    IListViewBase_Release(base);
    unload(list);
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
    check_text();
    check_navigation();
    check_views();
    check_items();
    check_bars();
    check_pivot();
    check_zoom();
    check_flyout();
    check_trimming();
    check_drawing();
    check_drags();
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
static HRESULT WINAPI app_GetRuntimeClassName(IApplicationOverrides *iface, HSTRING *name) { *name = hs(L"XamlEvents.App"); return S_OK; }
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
