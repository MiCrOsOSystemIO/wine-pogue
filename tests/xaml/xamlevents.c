/* Event test for wine-pogue's Windows.UI.Xaml: which events the controls raise, in which order, with what, and what an
 * app's Cancel or Handled does
 *
 * Usage: xamlevents.exe. Prints each check and exits 0 when all pass. */
#include <stdarg.h>
#include <locale.h>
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
static const struct slot IFlyoutBase_add_Opening = {{0x723eea0b,0xd12e,0x430d,{0xa9,0xf0,0x9b,0xb3,0x2b,0xbf,0x99,0x13}}, 12};
static const struct slot IUIElement_add_KeyDown = {{0x676d0be9,0xb65c,0x41c6,{0xba,0x40,0x58,0xcf,0x87,0xf2,0x01,0xc1}}, 43};
static const struct slot IKeyRoutedEventArgs_put_Handled = {{0xd4cd3dfe,0x4079,0x42e9,{0xa3,0x9a,0x30,0x95,0xd3,0xf0,0x49,0xc6}}, 9};
static const struct slot IVisualStateGroup_add_CurrentStateChanged = {{0xe4f9d9a4,0xe028,0x44de,{0x9b,0x15,0x49,0x29,0xae,0x0a,0x26,0xc2}}, 10};
static const struct slot IMenuFlyout2_ShowAt = {{0x507c7bad,0xd9d1,0x4c05,{0x9d,0x4b,0xcd,0xa8,0xde,0x9a,0xb2,0x42}}, 6};
static const struct slot ITimeline_put_Duration = {{0x0bc465dc,0xbe4d,0x4d0d,{0x95,0x49,0x22,0x08,0xb7,0x15,0xf4,0x0d}}, 11};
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
static const struct slot ISvgImageSource_add_Opened = {{0x03e1cec3,0x0ca8,0x4a4e,{0x8d,0x7c,0xc8,0x08,0xa0,0x83,0x85,0x86}}, 12};
static const struct slot ISvgImageSource_add_OpenFailed = {{0x03e1cec3,0x0ca8,0x4a4e,{0x8d,0x7c,0xc8,0x08,0xa0,0x83,0x85,0x86}}, 14};
static const struct slot ISvgImageSourceFailedEventArgs_get_Status = {{0x68bb3170,0x3ccc,0x4035,{0xac,0x01,0x98,0x34,0x54,0x3d,0x74,0x4e}}, 6};
static const struct slot ICalendarView_SetDisplayDate = {{0xcd639203,0xdfb5,0x4312,{0xac,0x07,0xc0,0x39,0x18,0x24,0x60,0x7b}}, 110};
static const struct slot ICalendarView_get_SelectedDates = {{0xcd639203,0xdfb5,0x4312,{0xac,0x07,0xc0,0x39,0x18,0x24,0x60,0x7b}}, 26};
static const struct slot ICalendarView_get_DisplayMode = {{0xcd639203,0xdfb5,0x4312,{0xac,0x07,0xc0,0x39,0x18,0x24,0x60,0x7b}}, 12};
static const struct slot ICalendarView_add_SelectedDatesChanged = {{0xcd639203,0xdfb5,0x4312,{0xac,0x07,0xc0,0x39,0x18,0x24,0x60,0x7b}}, 108};
static const struct slot ICalendarView_add_CalendarViewDayItemChanging = {{0xcd639203,0xdfb5,0x4312,{0xac,0x07,0xc0,0x39,0x18,0x24,0x60,0x7b}}, 106};
static const struct slot ICalendarViewDayItemChangingEventArgs_get_Item = {{0x73146666,0x1fb1,0x44f9,{0xb7,0xad,0x4d,0xe8,0x59,0xec,0xc5,0x65}}, 7};
static const struct slot ICalendarViewDayItemChangingEventArgs_get_Phase = {{0x73146666,0x1fb1,0x44f9,{0xb7,0xad,0x4d,0xe8,0x59,0xec,0xc5,0x65}}, 8};
static const struct slot ICalendarViewDayItemChangingEventArgs_RegisterUpdateCallback = {{0x73146666,0x1fb1,0x44f9,{0xb7,0xad,0x4d,0xe8,0x59,0xec,0xc5,0x65}}, 9};
static const struct slot ICalendarViewDayItem_get_Date = {{0x0fdb2dc5,0x32c1,0x4b8f,{0xbe,0xfc,0x01,0x7b,0x55,0x5b,0x32,0xd2}}, 8};
static const struct slot ICalendarViewDayItem_put_IsBlackout = {{0x0fdb2dc5,0x32c1,0x4b8f,{0xbe,0xfc,0x01,0x7b,0x55,0x5b,0x32,0xd2}}, 7};
static const struct slot ICalendarDatePicker_get_Date = {{0x63c9c16f,0x668c,0x4491,{0x94,0x44,0xd4,0x5d,0x8b,0xf4,0xfa,0x29}}, 6};
static const struct slot ICalendarDatePicker_put_IsCalendarOpen = {{0x63c9c16f,0x668c,0x4491,{0x94,0x44,0xd4,0x5d,0x8b,0xf4,0xfa,0x29}}, 9};
static const struct slot ICalendarDatePicker_get_IsCalendarOpen = {{0x63c9c16f,0x668c,0x4491,{0x94,0x44,0xd4,0x5d,0x8b,0xf4,0xfa,0x29}}, 8};
static const struct slot ICalendarDatePicker_add_DateChanged = {{0x63c9c16f,0x668c,0x4491,{0x94,0x44,0xd4,0x5d,0x8b,0xf4,0xfa,0x29}}, 40};
static const struct slot ICalendarDatePicker_add_Opened = {{0x63c9c16f,0x668c,0x4491,{0x94,0x44,0xd4,0x5d,0x8b,0xf4,0xfa,0x29}}, 42};
static const struct slot ICalendarDatePicker_add_Closed = {{0x63c9c16f,0x668c,0x4491,{0x94,0x44,0xd4,0x5d,0x8b,0xf4,0xfa,0x29}}, 44};
static const struct slot ICalendarDatePickerDateChangedEventArgs_get_NewDate = {{0x60d90db2,0x5010,0x46ba,{0x84,0x2d,0xa4,0x15,0x2c,0x65,0x04,0xe7}}, 6};
static const struct slot ICalendarViewSelectedDatesChangedEventArgs_get_AddedDates = {{0xee6069f6,0x13ef,0x4896,{0x8f,0xfc,0x53,0x02,0xb1,0xb1,0x75,0x39}}, 6};
static const struct slot IDatePicker3_add_SelectedDateChanged = {{0x7da12a3b,0xa764,0x5ae1,{0xab,0xae,0x6a,0xff,0xc1,0x42,0x8e,0x1e}}, 8};
static const struct slot IDatePicker3_get_SelectedDate = {{0x7da12a3b,0xa764,0x5ae1,{0xab,0xae,0x6a,0xff,0xc1,0x42,0x8e,0x1e}}, 6};
static const struct slot IDatePicker3_put_SelectedDate = {{0x7da12a3b,0xa764,0x5ae1,{0xab,0xae,0x6a,0xff,0xc1,0x42,0x8e,0x1e}}, 7};
static const struct slot IDatePickerFlyout_ShowAtAsync = {{0xfbf33b1a,0xa3a4,0x4df8,{0x92,0x28,0x23,0xa5,0xac,0x27,0xdf,0x4e}}, 22};
static const struct slot IDatePickerFlyout_add_DatePicked = {{0xfbf33b1a,0xa3a4,0x4df8,{0x92,0x28,0x23,0xa5,0xac,0x27,0xdf,0x4e}}, 20};
static const struct slot IDatePickerFlyout_get_Date = {{0xfbf33b1a,0xa3a4,0x4df8,{0x92,0x28,0x23,0xa5,0xac,0x27,0xdf,0x4e}}, 8};
static const struct slot IDatePickerFlyout_put_Date = {{0xfbf33b1a,0xa3a4,0x4df8,{0x92,0x28,0x23,0xa5,0xac,0x27,0xdf,0x4e}}, 9};
static const struct slot IDatePicker_add_DateChanged = {{0x06da3946,0x08b8,0x4103,{0x8b,0x8a,0x09,0x3e,0xfd,0x6a,0x76,0x57}}, 32};
static const struct slot IDatePicker_get_Date = {{0x06da3946,0x08b8,0x4103,{0x8b,0x8a,0x09,0x3e,0xfd,0x6a,0x76,0x57}}, 12};
static const struct slot IDatePicker_get_MaxYear = {{0x06da3946,0x08b8,0x4103,{0x8b,0x8a,0x09,0x3e,0xfd,0x6a,0x76,0x57}}, 28};
static const struct slot IDatePicker_get_MinYear = {{0x06da3946,0x08b8,0x4103,{0x8b,0x8a,0x09,0x3e,0xfd,0x6a,0x76,0x57}}, 26};
static const struct slot ITimeline_get_Duration = {{0x0bc465dc,0xbe4d,0x4d0d,{0x95,0x49,0x22,0x08,0xb7,0x15,0xf4,0x0d}}, 10};
static const struct slot ITimePicker3_get_SelectedTime = {{0xfa6e4f91,0xac32,0x59a4,{0x94,0xda,0x8b,0x3d,0x64,0x28,0x9e,0xd6}}, 6};
static const struct slot ITimePicker3_put_SelectedTime = {{0xfa6e4f91,0xac32,0x59a4,{0x94,0xda,0x8b,0x3d,0x64,0x28,0x9e,0xd6}}, 7};
static const struct slot IDatePicker_put_Date = {{0x06da3946,0x08b8,0x4103,{0x8b,0x8a,0x09,0x3e,0xfd,0x6a,0x76,0x57}}, 13};
static const struct slot IUIElement_add_GotFocus = {{0x676d0be9,0xb65c,0x41c6,{0xba,0x40,0x58,0xcf,0x87,0xf2,0x01,0xc1}}, 45};
static const struct slot IHub_ScrollToSection = {{0xae692e82,0x7314,0x4f51,{0xab,0x11,0x2a,0xf1,0xed,0x4a,0x19,0xf8}}, 21};
static const struct slot IHub_add_SectionHeaderClick = {{0xae692e82,0x7314,0x4f51,{0xab,0x11,0x2a,0xf1,0xed,0x4a,0x19,0xf8}}, 17};
static const struct slot IHub_add_SectionsInViewChanged = {{0xae692e82,0x7314,0x4f51,{0xab,0x11,0x2a,0xf1,0xed,0x4a,0x19,0xf8}}, 19};
static const struct slot IHub_get_DefaultSectionIndex = {{0xae692e82,0x7314,0x4f51,{0xab,0x11,0x2a,0xf1,0xed,0x4a,0x19,0xf8}}, 12};
static const struct slot IHub_get_SectionHeaders = {{0xae692e82,0x7314,0x4f51,{0xab,0x11,0x2a,0xf1,0xed,0x4a,0x19,0xf8}}, 16};
static const struct slot IHubSection_put_Header = {{0xa4e66cb7,0x7fdd,0x4fe0,{0xab,0x49,0xc2,0x46,0x63,0x9d,0xcc,0xf9}}, 7};
static const struct slot IDatePicker_put_Header = {{0x06da3946,0x08b8,0x4103,{0x8b,0x8a,0x09,0x3e,0xfd,0x6a,0x76,0x57}}, 7};
static const struct slot IHub_get_Sections = {{0xae692e82,0x7314,0x4f51,{0xab,0x11,0x2a,0xf1,0xed,0x4a,0x19,0xf8}}, 14};
static const struct slot IHub_get_SectionsInView = {{0xae692e82,0x7314,0x4f51,{0xab,0x11,0x2a,0xf1,0xed,0x4a,0x19,0xf8}}, 15};
static const struct slot ITimePicker3_add_SelectedTimeChanged = {{0xfa6e4f91,0xac32,0x59a4,{0x94,0xda,0x8b,0x3d,0x64,0x28,0x9e,0xd6}}, 8};
static const struct slot ITimePicker_add_TimeChanged = {{0xe39099f2,0x3aff,0x4792,{0x90,0x9e,0x2d,0x99,0x41,0xec,0x03,0x57}}, 16};
static const struct slot ITimePicker_get_Time = {{0xe39099f2,0x3aff,0x4792,{0x90,0x9e,0x2d,0x99,0x41,0xec,0x03,0x57}}, 14};
static const struct slot ITimePicker_put_Time = {{0xe39099f2,0x3aff,0x4792,{0x90,0x9e,0x2d,0x99,0x41,0xec,0x03,0x57}}, 15};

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

#define TICKS_PER_DAY ((INT64)864000000000)
#define TICKS_2024_06_12 ((INT64)133626240000000000)   /* its midnight, UTC */
static UINT32 day_items;                /* CalendarViewDayItemChanging in phase 0 */
static UINT32 day_updates;              /* and by the callback one of them registered */

/* the day of a DateTime at noon in the test's time zone */
static INT64 days_after(INT64 ticks) { return (ticks - TICKS_2024_06_12 + 100 * TICKS_PER_DAY) / TICKS_PER_DAY - 100; }

static HRESULT day_item_changing(IUnknown *handler, IInspectable *args)
{
    IInspectable *item = NULL;
    UINT32 phase = 99;
    INT64 date = 0;

    call(args, &ICalendarViewDayItemChangingEventArgs_get_Item, &item);
    call(args, &ICalendarViewDayItemChangingEventArgs_get_Phase, &phase);
    if (!item) return S_OK;
    call(item, &ICalendarViewDayItem_get_Date, &date);
    if (phase == 1) day_updates++;
    else day_items++;
    if (!phase && days_after(date) == 1)
    {
        call(item, &ICalendarViewDayItem_put_IsBlackout, (void *)TRUE);
        call(args, &ICalendarViewDayItemChangingEventArgs_RegisterUpdateCallback, handler);
    }
    IInspectable_Release(item);
    return S_OK;
}

static IUIElement *show_again_at;       /* where check_menu_opening's handler shows the menu */

static HRESULT show_menu_again(IInspectable *sender)
{
    typedef HRESULT (WINAPI *fn)(void *iface, IUIElement *target, Point point);
    Point point = { 200, 150 };
    IUnknown *menu;

    if (FAILED(IInspectable_QueryInterface(sender, &IMenuFlyout2_ShowAt.iid, (void **)&menu))) return S_OK;
    ((fn)(*(void ***)menu)[IMenuFlyout2_ShowAt.index])(menu, show_again_at, point);
    IUnknown_Release(menu);
    strcat(events, "ShowAgain");
    return S_OK;
}

static IControl *focus_other;           /* what check_state_handler's handler gives the focus */
static UINT32 focus_other_calls;

static HRESULT WINAPI handler_Invoke(IUnknown *iface, IInspectable *sender, IInspectable *args)
{
    struct handler *handler = (struct handler *)iface;

    if (!strcmp(handler->name, "DayItem")) return day_item_changing(iface, args);
    if (!strcmp(handler->name, "ShowAgain")) return show_menu_again(sender);
    if (!strcmp(handler->name, "FocusOther"))
    {
        boolean ret;
        focus_other_calls++;
        IControl_Focus(focus_other, FocusState_Programmatic, &ret);
        return S_OK;
    }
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
        call(args, &ISvgImageSourceFailedEventArgs_get_Status, &told[0]);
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

static void press_key(WORD vk);

static void check_flyout(void)
{
    IInspectable *object, *flyout, *page, *a, *b;
    IUIElement *content = NULL;
    IFlyout *with_content;
    IFlyoutBase *base;
    IControl *control;
    boolean focused;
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
    IFlyoutBase_Release(base);
    IInspectable_Release(flyout);

    /* Tab goes round in an open flyout, not through the page behind it */
    page = xaml_load(L"<Button" NS L" Content='Behind'/>", &hr);
    show(page);
    hear(page, "Page", &IUIElement_add_GotFocus);
    flyout = xaml_load(L"<Flyout" NS L"><StackPanel><Button x:Name='a' Content='A'/><Button x:Name='b' Content='B'/></StackPanel></Flyout>", &hr);
    IInspectable_QueryInterface(flyout, &IID_IFlyout, (void **)&with_content);
    IFlyout_get_Content(with_content, &content);
    IFlyout_Release(with_content);
    IInspectable_QueryInterface(flyout, &IID_IFlyoutBase, (void **)&base);
    IFlyoutBase_ShowAt(base, fe);
    pump(300);
    a = find((IInspectable *)content, L"a", &IID_IInspectable);
    b = find((IInspectable *)content, L"b", &IID_IInspectable);
    hear(a, "A", &IUIElement_add_GotFocus);
    hear(b, "B", &IUIElement_add_GotFocus);
    if (SUCCEEDED(IInspectable_QueryInterface(a, &IID_IControl, (void **)&control)))
    {
        IControl_Focus(control, FocusState_Keyboard, &focused);
        IControl_Release(control);
    }
    pump(100);
    clear();
    press_key(VK_TAB);
    press_key(VK_TAB);
    raised("B A", "Tab in a flyout");
    IInspectable_Release(a);
    IInspectable_Release(b);
    IUIElement_Release(content);
    IFlyoutBase_Hide(base);
    pump(200);
    IInspectable_Release(page);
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

static void write_file(const WCHAR *name, const char *text)
{
    WCHAR path[MAX_PATH];
    HANDLE file;
    DWORD written;

    GetModuleFileNameW(NULL, path, MAX_PATH);
    wcscpy(wcsrchr(path, '\\') + 1, name);
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, text, strlen(text), &written, NULL);
    CloseHandle(file);
}

#define near_to(color, r, g, b) (abs((int)((color) >> 16) - (r)) < 12 && abs((int)((color) >> 8 & 0xff) - (g)) < 12 && \
                                 abs((int)((color) & 0xff) - (b)) < 12)

static void check_svg(void)
{
    IInspectable *object, *source;
    IFrameworkElement *fe;
    double width, height;
    HRESULT hr;

    /* ten squares of 20: a path, a circle, an arc, a stroke, a gradient, a group's opacity, a use, a mask, a clip, dashes */
    write_file(L"shapes.svg", "<?xml version='1.0'?><!-- shapes --><svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' viewBox='0 0 100 40'>"
        "<defs><linearGradient id='g'><stop offset='0' stop-color='#f00'/><stop offset='1' stop-color='blue'/></linearGradient>"
        "<rect id='r' width='20' height='20' style='fill:rgb(0,128,0)'/>"
        "<mask id='m' maskUnits='userSpaceOnUse'><rect x='40' y='20' width='10' height='20' fill='white'/></mask>"
        "<clipPath id='c'><path d='M60 20h10v20h-10z'/></clipPath></defs>"
        "<path fill='red' d='M0,0 l20 0 0 20-20 0zM5 5v10h10V5z'/>"
        "<circle cx='30' cy='10' r='10' fill='lime'/>"
        "<path d='M40 10a10 10 0 0120 0z' fill='#00f'/>"
        "<line x1='60' y1='10' x2='80' y2='10' stroke='#ff00ff' stroke-width='10'/>"
        "<rect x='80' width='20' height='20' fill='url(#g)'/>"
        "<g opacity='.5'><rect y='20' width='20' height='20'/><rect y='20' width='20' height='20'/></g>"
        "<use xlink:href='#r' transform='translate(20 20)'/>"
        "<rect x='40' y='20' width='20' height='20' fill='red' mask='url(#m)'/>"
        "<rect x='60' y='20' width='20' height='20' fill='red' clip-path='url(#c)'/>"
        "<path d='M80 30H100' stroke='red' stroke-width='20' stroke-dasharray='5'/></svg>");
    write_file(L"broken.svg", "<html>no picture</html>");
    object = xaml_load(L"<StackPanel" NS L" Background='White' HorizontalAlignment='Left' VerticalAlignment='Top' Width='500' Height='500'>"
                       L"<Image x:Name='one' HorizontalAlignment='Left' Width='400'><Image.Source><SvgImageSource x:Name='source' UriSource='ms-appx:///shapes.svg'/></Image.Source></Image>"
                       L"<Image x:Name='natural' HorizontalAlignment='Left' Stretch='None'><Image.Source><SvgImageSource UriSource='ms-appx:///shapes.svg'/></Image.Source></Image>"
                       L"</StackPanel>", &hr);
    if (!object) { check(0, "loads, hr %#lx", hr); return; }
    source = find(object, L"source", &IID_IInspectable);
    clear();
    if (source) { hear(source, "Opened", &ISvgImageSource_add_Opened); hear(source, "Failed", &ISvgImageSource_add_OpenFailed); }
    show(object);
    pump(300);
    raised("Opened", "an SVG picture");
    if (source) IInspectable_Release(source);
    fe = (void *)find(object, L"natural", &IID_IFrameworkElement);
    IFrameworkElement_get_ActualWidth(fe, &width);
    IFrameworkElement_get_ActualHeight(fe, &height);
    IFrameworkElement_Release(fe);
    check(width == 100 && height == 40, "its size is the viewBox's, %.1f x %.1f", width, height);
    snapshot();
    check(near_to(pixel(10, 10), 255, 0, 0) && near_to(pixel(40, 40), 255, 255, 255), "a path with a hole, %06lx, %06lx", pixel(10, 10), pixel(40, 40));
    check(near_to(pixel(120, 40), 0, 255, 0) && near_to(pixel(83, 3), 255, 255, 255), "a circle, %06lx, %06lx", pixel(120, 40), pixel(83, 3));
    check(near_to(pixel(200, 20), 0, 0, 255) && near_to(pixel(200, 60), 255, 255, 255), "an arc, %06lx, %06lx", pixel(200, 20), pixel(200, 60));
    check(near_to(pixel(280, 40), 255, 0, 255) && near_to(pixel(280, 10), 255, 255, 255), "a stroke, %06lx, %06lx", pixel(280, 40), pixel(280, 10));
    check(near_to(pixel(360, 40), 127, 0, 128) && near_to(pixel(322, 40), 249, 0, 6), "a gradient, %06lx, %06lx", pixel(360, 40), pixel(322, 40));
    check(near_to(pixel(40, 120), 127, 127, 127), "the opacity of a group, %06lx", pixel(40, 120));
    check(near_to(pixel(120, 120), 0, 128, 0), "a use, %06lx", pixel(120, 120));
    check(near_to(pixel(180, 120), 255, 0, 0) && near_to(pixel(220, 120), 255, 255, 255), "a mask, %06lx, %06lx", pixel(180, 120), pixel(220, 120));
    check(near_to(pixel(260, 120), 255, 0, 0) && near_to(pixel(300, 120), 255, 255, 255), "a clip, %06lx, %06lx", pixel(260, 120), pixel(300, 120));
    check(near_to(pixel(330, 120), 255, 0, 0) && near_to(pixel(350, 120), 255, 255, 255), "dashes, %06lx, %06lx", pixel(330, 120), pixel(350, 120));
    unload(object);

    /* a color that names itself, a line of a single point, one of none, and dashes too fine to draw */
    write_file(L"odd.svg", "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 40 10'><title>&amp;&lt; & &#x41;</title>"
        "<g color=' currentColor'><rect width='10' height='10' fill=' currentColor'/></g>"
        "<path d='M15 5' stroke='red' stroke-width='4' stroke-linecap='square'/><path d='' stroke='red'/>"
        "<path d='M20 5H30' stroke='red' stroke-width='10' stroke-dasharray='1e-12'/>"
        "<path d='M30 5H40' stroke='lime' stroke-width='10' stroke-dasharray='1e308 1e308'/></svg>");
    object = xaml_load(L"<Image" NS L" Width='400' HorizontalAlignment='Left' VerticalAlignment='Top'><Image.Source>"
                       L"<SvgImageSource UriSource='ms-appx:///odd.svg'/></Image.Source></Image>", &hr);
    if (object)
    {
        show(object);
        pump(300);
        snapshot();
        check(near_to(pixel(50, 50), 0, 0, 0), "currentColor of itself is black, %06lx", pixel(50, 50));
        check(near_to(pixel(150, 50), 255, 0, 0) && near_to(pixel(180, 50), 255, 255, 255), "a point with square ends, %06lx", pixel(150, 50));
        check(near_to(pixel(250, 50), 255, 0, 0) && near_to(pixel(350, 50), 0, 255, 0), "odd dashes, %06lx, %06lx", pixel(250, 50), pixel(350, 50));
        unload(object);
    }

    object = xaml_load(L"<Image" NS L"><Image.Source><SvgImageSource x:Name='broken' UriSource='ms-appx:///broken.svg'/></Image.Source></Image>", &hr);
    source = object ? find(object, L"broken", &IID_IInspectable) : NULL;
    clear();
    if (source) hear(source, "Failed", &ISvgImageSource_add_OpenFailed);
    if (object) show(object);
    pump(200);
    raised("Failed", "one that isn't");
    check(told[0] == 2, "its format is wrong, %ld", told[0]);
    if (source) IInspectable_Release(source);
    if (object) unload(object);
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

static void press_key(WORD vk)
{
    INPUT input[2] = {{ .type = INPUT_KEYBOARD, .ki.wVk = vk }, { .type = INPUT_KEYBOARD, .ki.wVk = vk, .ki.dwFlags = KEYEVENTF_KEYUP }};
    SendInput(2, input, sizeof(*input));
    pump(100);
}

static void click(int x, int y)
{
    mouse_input(x, y, 0);
    mouse_input(x, y, MOUSEEVENTF_LEFTDOWN);
    mouse_input(x, y, MOUSEEVENTF_LEFTUP);
    pump(100);
}

static UINT32 selected_dates(IInspectable *view, INT64 *first)
{
    typedef HRESULT (WINAPI *get_at_fn)(void *iface, UINT32 index, INT64 *value);
    typedef HRESULT (WINAPI *get_size_fn)(void *iface, UINT32 *value);
    IUnknown *dates = NULL;
    UINT32 count = ~0u;

    call(view, &ICalendarView_get_SelectedDates, &dates);
    if (!dates) return count;
    ((get_size_fn)(*(void ***)dates)[7])(dates, &count);
    if (count) ((get_at_fn)(*(void ***)dates)[6])(dates, 0, first);
    IUnknown_Release(dates);
    return count;
}

static HRESULT put_ticks(void *object, const struct slot *slot, INT64 ticks)   /* a DateTime or a TimeSpan */
{
    typedef HRESULT (WINAPI *fn)(void *iface, INT64 value);
    IUnknown *iface;
    HRESULT hr = IUnknown_QueryInterface((IUnknown *)object, &slot->iid, (void **)&iface);

    if (FAILED(hr)) return hr;
    hr = ((fn)(*(void ***)iface)[slot->index])(iface, ticks);
    IUnknown_Release(iface);
    return hr;
}

static void set_display_date(IInspectable *view, INT64 ticks)
{
    put_ticks(view, &ICalendarView_SetDisplayDate, ticks);
}

static void check_calendar(void)
{
    IInspectable *object, *view, *picker;
    IPropertyValue *value = NULL;
    IUnknown *date = NULL;
    SYSTEMTIME now, chosen;
    INT64 ticks = 0;
    FILETIME ft;
    BYTE open = 9;
    INT32 mode = 9;
    UINT32 count;
    HRESULT hr;

    object = xaml_load(L"<Grid" NS L" Background='White'><CalendarView x:Name='view' Width='296' Height='332' FirstDayOfWeek='Sunday'"
                       L" HorizontalAlignment='Left' VerticalAlignment='Top'/><CalendarDatePicker x:Name='picker' Header='Day'"
                       L" Margin='320,0,0,0' Width='200' VerticalAlignment='Top'/></Grid>", &hr);
    if (!object) { check(0, "loads, hr %#lx", hr); return; }
    view = find(object, L"view", &IID_IInspectable);
    picker = find(object, L"picker", &IID_IInspectable);
    hear(view, "SelectedDatesChanged", &ICalendarView_add_SelectedDatesChanged);
    hear(view, "DayItem", &ICalendarView_add_CalendarViewDayItemChanging);
    set_display_date(view, TICKS_2024_06_12 + TICKS_PER_DAY / 2);
    clear();
    show(object);
    pump(300);
    check(day_items == 42 && day_updates == 1, "CalendarViewDayItemChanging for each day, %u, and a later phase, %u", day_items, day_updates);

    /* June 2024 begins on a Saturday: the 12th is in the third row, a Wednesday */
    click(148, 184);
    raised("SelectedDatesChanged", "a day clicked");
    count = selected_dates(view, &ticks);
    check(count == 1 && !days_after(ticks), "SelectedDates has it, %u, %I64d days off", count, days_after(ticks));
    mouse_input(600, 400, 0);
    snapshot();
    check(pixel(129, 170) == 0x0078d7, "with the accent border, %06lx", pixel(129, 170));
    check(near_to(pixel(6, 84), 0xf2, 0xf2, 0xf2) && near_to(pixel(6, 126), 255, 255, 255), "days of another month are shaded, %06lx, %06lx",
          pixel(6, 84), pixel(6, 126));
    clear();
    click(190, 184);
    raised("", "a day the app blacked out");
    click(148, 226);
    count = selected_dates(view, &ticks);
    raised("SelectedDatesChanged", "another day");
    check(count == 1 && days_after(ticks) == 7, "in place of the first, %u, %I64d days off", count, days_after(ticks));
    click(148, 226);
    count = selected_dates(view, &ticks);
    check(!count, "the same again: none, %u", count);
    day_items = 0;
    click(275, 20);
    check(day_items > 30, "the arrow shows the next month, %u other days", day_items);
    click(60, 20);
    call(view, &ICalendarView_get_DisplayMode, &mode);
    check(mode == 1, "the header shows the year, %ld", mode);
    click(37, 80);   /* January */
    call(view, &ICalendarView_get_DisplayMode, &mode);
    check(mode == 0, "and a month in it the month, %ld", mode);

    clear();
    hear(picker, "DateChanged", &ICalendarDatePicker_add_DateChanged);
    hear(picker, "Opened", &ICalendarDatePicker_add_Opened);
    hear(picker, "Closed", &ICalendarDatePicker_add_Closed);
    click(400, 40);
    pump(300);
    raised("Opened", "a date picker clicked");
    call(picker, &ICalendarDatePicker_get_IsCalendarOpen, &open);
    check(open == 1, "IsCalendarOpen, %d", open);
    GetLocalTime(&now);
    press_key(VK_RETURN);
    pump(300);
    raised("Opened DateChanged Closed", "Enter takes the day the calendar opened at");
    call(picker, &ICalendarDatePicker_get_IsCalendarOpen, &open);
    check(!open, "it is closed, %d", open);
    call(picker, &ICalendarDatePicker_get_Date, &date);
    if (date)
    {
        IUnknown_QueryInterface(date, &IID_IPropertyValue, (void **)&value);
        if (value) { IPropertyValue_GetDateTime(value, (DateTime *)&ticks); IPropertyValue_Release(value); }
        IUnknown_Release(date);
    }
    ft.dwLowDateTime = ticks;
    ft.dwHighDateTime = ticks >> 32;
    FileTimeToLocalFileTime(&ft, &ft);
    FileTimeToSystemTime(&ft, &chosen);
    check(date && chosen.wDay == now.wDay && chosen.wMonth == now.wMonth && chosen.wYear == now.wYear, "today, %u-%02u-%02u",
          chosen.wYear, chosen.wMonth, chosen.wDay);
    IInspectable_Release(view);
    IInspectable_Release(picker);
    unload(object);
}

/* what a reference to a DateTime or a TimeSpan holds (it is released), -1 for NULL */
static INT64 reference_ticks(IUnknown *reference)
{
    PropertyType type = PropertyType_Empty;
    IPropertyValue *value;
    INT64 ticks = -2;

    if (!reference) return -1;
    if (SUCCEEDED(IUnknown_QueryInterface(reference, &IID_IPropertyValue, (void **)&value)))
    {
        IPropertyValue_get_Type(value, &type);
        if (type == PropertyType_DateTime) IPropertyValue_GetDateTime(value, (DateTime *)&ticks);
        else if (type == PropertyType_TimeSpan) IPropertyValue_GetTimeSpan(value, (TimeSpan *)&ticks);
        IPropertyValue_Release(value);
    }
    IUnknown_Release(reference);
    return ticks;
}

static INT64 get_ticks(void *object, const struct slot *slot)
{
    INT64 ticks = -3;
    call(object, slot, &ticks);
    return ticks;
}

static INT64 get_reference(void *object, const struct slot *slot)
{
    IUnknown *reference = NULL;
    if (call(object, slot, &reference) != S_OK) return -3;
    return reference_ticks(reference);
}

/* a flyout shown with ShowAtAsync */
static IInspectable *show_at(IInspectable *flyout, const struct slot *slot, IInspectable *target)
{
    typedef HRESULT (WINAPI *fn)(void *iface, void *target, IInspectable **operation);
    IInspectable *operation = NULL;
    IFrameworkElement *fe;
    IUnknown *iface;
    HRESULT hr;

    IInspectable_QueryInterface(flyout, &slot->iid, (void **)&iface);
    IInspectable_QueryInterface(target, &IID_IFrameworkElement, (void **)&fe);
    hr = ((fn)(*(void ***)iface)[slot->index])(iface, fe, &operation);
    check(hr == S_OK && operation, "ShowAtAsync, hr %#lx", hr);
    IFrameworkElement_Release(fe);
    IUnknown_Release(iface);
    pump(300);
    return operation;
}

static AsyncStatus status_of(IInspectable *operation, BOOL cancel)
{
    AsyncStatus status = 99;
    IAsyncInfo *info;

    if (!operation || FAILED(IInspectable_QueryInterface(operation, &IID_IAsyncInfo, (void **)&info))) return status;
    if (cancel) IAsyncInfo_Cancel(info);
    IAsyncInfo_get_Status(info, &status);
    IAsyncInfo_Release(info);
    return status;
}

static void check_pickers(void)
{
    typedef HRESULT (WINAPI *results_fn)(void *iface, IUnknown **result);
    const INT64 noon = TICKS_2024_06_12 + TICKS_PER_DAY / 2, minute = 600000000;
    IInspectable *object, *date, *time, *flyout, *operation;
    IUnknown *result = NULL;
    INT64 ticks, picked;
    HRESULT hr;

    object = xaml_load(L"<StackPanel" NS L" Background='White' Padding='20' Spacing='20'><DatePicker x:Name='date' Header='Born'/>"
                       L"<TimePicker x:Name='time' Header='Alarm' MinuteIncrement='5' ClockIdentifier='24HourClock'/></StackPanel>", &hr);
    if (!object) { check(0, "loads, hr %#lx", hr); return; }
    date = find(object, L"date", &IID_IInspectable);
    time = find(object, L"time", &IID_IInspectable);
    hear(date, "DateChanged", &IDatePicker_add_DateChanged);
    hear(date, "SelectedDateChanged", &IDatePicker3_add_SelectedDateChanged);
    hear(time, "TimeChanged", &ITimePicker_add_TimeChanged);
    hear(time, "SelectedTimeChanged", &ITimePicker3_add_SelectedTimeChanged);
    check(get_reference(date, &IDatePicker3_get_SelectedDate) == -1, "no SelectedDate at first");
    ticks = (get_ticks(date, &IDatePicker_get_MaxYear) - get_ticks(date, &IDatePicker_get_MinYear)) / TICKS_PER_DAY;
    check(ticks > 200 * 365 && ticks < 201 * 366, "MinYear to MaxYear are 200 years, %I64d days", ticks);

    clear();
    put_ticks(date, &IDatePicker_put_Date, noon);
    raised("DateChanged SelectedDateChanged", "Date set");
    check(get_reference(date, &IDatePicker3_get_SelectedDate) == noon, "it is the SelectedDate");
    clear();
    put_ticks(date, &IDatePicker_put_Date, noon);
    raised("", "the same Date again");
    call(date, &IDatePicker3_put_SelectedDate, NULL);
    raised("DateChanged SelectedDateChanged", "SelectedDate cleared");
    check(!get_ticks(date, &IDatePicker_get_Date), "Date is the empty one, %I64d", get_ticks(date, &IDatePicker_get_Date));

    put_ticks(time, &ITimePicker_put_Time, 13 * 60 * minute + 30 * minute);
    clear();
    put_ticks(time, &ITimePicker_put_Time, 14 * 60 * minute + 30 * minute);
    raised("TimeChanged SelectedTimeChanged", "Time set");
    check(get_reference(time, &ITimePicker3_get_SelectedTime) == (14 * 60 + 30) * minute, "it is the SelectedTime");

    /* the button opens a flyout: the row two below the middle one, then the tick */
    put_ticks(date, &IDatePicker_put_Date, noon);
    show(object);
    pump(500);
    click(100, 65);
    pump(400);
    clear();
    click(60, 297);
    raised("", "a row clicked");
    click(80, 385);
    raised("DateChanged SelectedDateChanged", "the date accepted");
    ticks = (get_ticks(date, &IDatePicker_get_Date) - noon) / TICKS_PER_DAY;
    check(ticks == 2, "it is %I64d days later", ticks);
    clear();
    click(100, 65);
    pump(400);
    click(60, 297);
    click(220, 385);
    raised("", "the flyout dismissed");
    check((get_ticks(date, &IDatePicker_get_Date) - noon) / TICKS_PER_DAY == 2, "the date is what it was");

    click(100, 135);
    pump(400);
    press_key(VK_DOWN);     /* hours */
    press_key(VK_TAB);
    press_key(VK_DOWN);     /* minutes, by five */
    raised("", "rows chosen by keys");
    press_key(VK_RETURN);
    raised("TimeChanged SelectedTimeChanged", "Enter accepts");
    ticks = get_ticks(time, &ITimePicker_get_Time) / minute;
    check(ticks == 15 * 60 + 35, "15:35, %I64d minutes", ticks);
    clear();
    press_key(VK_SPACE);
    pump(400);
    press_key(VK_UP);
    press_key(VK_RETURN);
    raised("TimeChanged SelectedTimeChanged", "the focus is back on the button, which opens it again");
    put_ticks(date, &IDatePicker_put_Date, noon - 4 * 60 * minute);
    clear();
    click(100, 65);
    pump(400);
    click(80, 385);
    raised("", "accepted without a choice");
    check(get_ticks(date, &IDatePicker_get_Date) == noon - 4 * 60 * minute, "the date keeps its time of day");

    /* the flyouts on their own */
    flyout = xaml_load(L"<DatePickerFlyout" NS L"/>", &hr);
    if (!flyout) { check(0, "DatePickerFlyout loads, hr %#lx", hr); return; }
    hear(flyout, "DatePicked", &IDatePickerFlyout_add_DatePicked);
    put_ticks(flyout, &IDatePickerFlyout_put_Date, noon);
    clear();
    operation = show_at(flyout, &IDatePickerFlyout_ShowAtAsync, date);
    check(status_of(operation, FALSE) == Started, "ShowAtAsync goes on while it is open, %d", status_of(operation, FALSE));
    press_key(VK_DOWN);
    press_key(VK_RETURN);
    raised("DatePicked", "Enter in the flyout");
    check(status_of(operation, FALSE) == Completed, "then it completes, %d", status_of(operation, FALSE));
    if (operation) ((results_fn)(*(void ***)operation)[8])(operation, &result);
    picked = reference_ticks(result);
    check(picked == get_ticks(flyout, &IDatePickerFlyout_get_Date) && picked > noon, "with the date");
    if (operation) IInspectable_Release(operation);
    pump(300);

    clear();
    result = (IUnknown *)0xdeadbeef;
    operation = show_at(flyout, &IDatePickerFlyout_ShowAtAsync, date);
    press_key(VK_ESCAPE);
    pump(300);
    raised("", "Escape in the flyout");
    check(status_of(operation, FALSE) == Completed, "it completes, %d", status_of(operation, FALSE));
    if (operation) ((results_fn)(*(void ***)operation)[8])(operation, &result);
    check(!result, "with nothing");
    if (operation) IInspectable_Release(operation);

    operation = show_at(flyout, &IDatePickerFlyout_ShowAtAsync, date);
    check(status_of(operation, TRUE) == Canceled, "cancelled, %d", status_of(operation, FALSE));
    pump(300);
    if (operation) IInspectable_Release(operation);
    IInspectable_Release(flyout);
    IInspectable_Release(date);
    IInspectable_Release(time);
    unload(object);
}

static INT32 collection_size(IInspectable *object, const struct slot *slot)
{
    typedef HRESULT (WINAPI *get_size_fn)(void *iface, UINT32 *value);
    IUnknown *vector = NULL;
    UINT32 count = ~0u;

    call(object, slot, &vector);
    if (!vector) return -1;
    ((get_size_fn)(*(void ***)vector)[7])(vector, &count);
    IUnknown_Release(vector);
    return count;
}

/* a Header set once the picker is shown moves its button down, and up again when it is taken away */
static void check_late_header(void)
{
    IInspectable *object, *date, *text;
    IFrameworkElement *fe;
    double plain = 0, with = 0, without = 0;
    HRESULT hr;

    object = xaml_load(L"<StackPanel" NS L" Background='White'><DatePicker x:Name='date' HorizontalAlignment='Left'/>"
                       L"<TextBlock x:Name='text' Text='Born'/></StackPanel>", &hr);
    if (!object) { check(0, "loads, hr %#lx", hr); return; }
    date = find(object, L"date", &IID_IInspectable);
    text = find(object, L"text", &IID_IInspectable);
    fe = find(object, L"date", &IID_IFrameworkElement);
    show(object);
    pump(300);
    IFrameworkElement_get_ActualHeight(fe, &plain);
    call(date, &IDatePicker_put_Header, text);
    call(date, &IDatePicker_put_Header, NULL);
    pump(300);
    IFrameworkElement_get_ActualHeight(fe, &without);
    check(without == plain, "no header takes no room, %d instead of %d", (int)without, (int)plain);
    IInspectable_Release(text);
    if ((text = xaml_load(L"<TextBlock" NS L" Text='Born'/>", &hr)))
    {
        call(date, &IDatePicker_put_Header, text);
        pump(300);
        IFrameworkElement_get_ActualHeight(fe, &with);
        check(with > plain + 10, "a header set later is shown, %d and %d high", (int)plain, (int)with);
        IInspectable_Release(text);
    }
    IFrameworkElement_Release(fe);
    IInspectable_Release(date);
    unload(object);
}

/* a time in markup: days, or [days.]hours:minutes[:seconds] */
static void check_times(void)
{
    static const struct { const WCHAR *text; double seconds; } times[] =
    {
        { L"0:3", 180 }, { L"14:30", 52200 }, { L"5", 432000 }, { L"0:0:5", 5 }, { L"0:0:1.5", 1.5 }, { L"1.2:3:4", 93784 },
        { L"-0:0:1", -1 }, { L" 0:0:2 ", 2 }, { L"0:0:.5", 0.5 }, { L"0:0:5.", 5 },
    };
    struct { INT64 ticks; INT32 type; } duration;
    IInspectable *object;
    WCHAR markup[512];
    HRESULT hr;
    UINT32 i;

    for (i = 0; i < sizeof(times) / sizeof(times[0]); i++)
    {
        swprintf(markup, 512, L"<Storyboard%ls Duration='%ls'/>", NS, times[i].text);
        duration.ticks = duration.type = 0;
        if ((object = xaml_load(markup, &hr)))
        {
            call(object, &ITimeline_get_Duration, &duration);
            IInspectable_Release(object);
        }
        check(duration.type == 1 && duration.ticks == (INT64)(times[i].seconds * 10000000), "Duration \"%ls\" is %d ms", times[i].text,
              (int)(duration.ticks / 10000));
    }
}

/* no SelectedTime is no time, not midnight */
static void check_cleared_time(void)
{
    IInspectable *object, *picker, *value = NULL;
    INT64 ticks = 0;
    HRESULT hr;

    object = xaml_load(L"<Grid" NS L"><TimePicker x:Name='time' SelectedTime='14:30:00'/></Grid>", &hr);
    if (!object) { check(0, "loads, hr %#lx", hr); return; }
    picker = find(object, L"time", &IID_IInspectable);
    call(picker, &ITimePicker3_get_SelectedTime, &value);
    check(!!value, "SelectedTime from markup");
    if (value) IInspectable_Release(value);
    value = NULL;
    call(picker, &ITimePicker3_put_SelectedTime, NULL);
    call(picker, &ITimePicker3_get_SelectedTime, &value);
    check(!value, "SelectedTime cleared is none");
    if (value) IInspectable_Release(value);
    IInspectable_Release(picker);
    unload(object);

    object = xaml_load(L"<Grid" NS L"><TimePicker x:Name='time' Time='14:30'/></Grid>", &hr);
    if (!object) { check(0, "loads, hr %#lx", hr); return; }
    picker = find(object, L"time", &IID_IInspectable);
    call(picker, &ITimePicker_get_Time, &ticks);
    check(ticks == (14 * 60 + 30) * 600000000ll, "Time from markup, %I64d minutes", ticks / 600000000);
    IInspectable_Release(picker);
    unload(object);
}

/* TimeSpan.MaxValue, which apps use for "never", stays a time */
static void check_longest_time(void)
{
    struct { INT64 ticks; INT32 type; } duration = { MAXLONGLONG, 1 };
    IInspectable *object;
    HRESULT hr;

    if (!(object = xaml_load(L"<Storyboard" NS L"/>", &hr))) { check(0, "loads, hr %#lx", hr); return; }
    call(object, &ITimeline_put_Duration, &duration);   /* a structure this large goes by its address */
    duration.ticks = duration.type = 0;
    call(object, &ITimeline_get_Duration, &duration);
    check(duration.type == 1 && duration.ticks > MAXLONGLONG - 100000, "the longest Duration, type %ld, %I64d", (long)duration.type, duration.ticks);
    IInspectable_Release(object);
    if ((object = xaml_load(L"<Storyboard" NS L" Duration='10675199.02:48:05.4775807'/>", &hr)))
    {
        duration.ticks = duration.type = 0;
        call(object, &ITimeline_get_Duration, &duration);
        IInspectable_Release(object);
        check(duration.type == 1 && duration.ticks > MAXLONGLONG - 100000, "and from markup, %I64d", duration.ticks);
    }
    else check(0, "the longest Duration loads, hr %#lx", hr);
    if ((object = xaml_load(L"<Grid" NS L"><Grid.Resources><Duration x:Key='Never'>10675199.02:48:05.4775807</Duration><Duration x:Key='Short'>0:0:0.3</Duration>"
                            L"<Storyboard x:Name='board' Duration='{StaticResource Never}'/><Storyboard x:Name='short' Duration='{StaticResource Short}'/></Grid.Resources></Grid>", &hr)))
    {
        IInspectable *board = find(object, L"board", &IID_IInspectable);

        duration.ticks = duration.type = 0;
        if (board) { call(board, &ITimeline_get_Duration, &duration); IInspectable_Release(board); }
        check(duration.type == 1 && duration.ticks > MAXLONGLONG - 100000, "and from a resource, %I64d", duration.ticks);
        board = find(object, L"short", &IID_IInspectable);
        duration.ticks = duration.type = 0;
        if (board) { call(board, &ITimeline_get_Duration, &duration); IInspectable_Release(board); }
        check(duration.type == 1 && duration.ticks == 3000000, "a short one from a resource, %I64d", duration.ticks);
        IInspectable_Release(object);
    }
    else check(0, "the longest Duration as a resource loads, hr %#lx", hr);
}

/* numbers in markup have a point, whatever language the app gave the C runtime */
static void check_language(void)
{
    struct { INT64 ticks; INT32 type; } duration = {0};
    IInspectable *object;
    IFrameworkElement *fe;
    double width = 0;
    HRESULT hr;

    if (!setlocale(LC_ALL, "de-DE") || localeconv()->decimal_point[0] != ',') { check(0, "German is there"); return; }
    if ((object = xaml_load(L"<Border" NS L" Width='10.5'/>", &hr)))
    {
        IInspectable_QueryInterface(object, &IID_IFrameworkElement, (void **)&fe);
        IFrameworkElement_get_Width(fe, &width);
        IFrameworkElement_Release(fe);
        IInspectable_Release(object);
    }
    check(width == 10.5, "Width in a German app, %d tenths", (int)(width * 10));
    if ((object = xaml_load(L"<Storyboard" NS L" Duration='0:0:0.3'/>", &hr)))
    {
        call(object, &ITimeline_get_Duration, &duration);
        check(duration.ticks == 3000000, "and Duration, %d ms", (int)(duration.ticks / 10000));
        IInspectable_Release(object);
    }
    else check(0, "a storyboard loads, hr %#lx", hr);
    setlocale(LC_ALL, "C");
}

static void send_key(WORD vk, DWORD flags)
{
    INPUT input = { .type = INPUT_KEYBOARD, .ki.wVk = vk, .ki.dwFlags = flags };
    SendInput(1, &input, sizeof(input));
    pump(100);
}

static void focus(IControl *control)
{
    boolean ret = FALSE;
    IControl_Focus(control, FocusState_Keyboard, &ret);
    pump(50);
    check(ret, "takes the focus");
}

/* Space held while the focus goes elsewhere, or used by the app */
static void check_held_space(void)
{
    IControl *button, *picker;
    IInspectable *object;
    IButtonBase *base;
    boolean pressed = 9;
    HRESULT hr;

    object = xaml_load(L"<StackPanel" NS L" Background='White'><Button x:Name='button' Content='One'/>"
                       L"<CalendarDatePicker x:Name='picker'/></StackPanel>", &hr);
    if (!object) { check(0, "loads, hr %#lx", hr); return; }
    button = find(object, L"button", &IID_IControl);
    base = find(object, L"button", &IID_IButtonBase);
    picker = find(object, L"picker", &IID_IControl);
    show(object);
    pump(300);
    hear(picker, "Opened", &ICalendarDatePicker_add_Opened);
    hear(picker, "KeyDown", &IUIElement_add_KeyDown);

    focus(button);
    send_key(VK_SPACE, 0);
    IButtonBase_get_IsPressed(base, &pressed);
    check(pressed == 1, "Space held presses a button, %d", pressed);
    focus(picker);
    IButtonBase_get_IsPressed(base, &pressed);
    check(!pressed, "until the focus leaves it, %d", pressed);
    send_key(VK_SPACE, KEYEVENTF_KEYUP);

    send_key(VK_SPACE, 0);
    focus(button);
    send_key(VK_SPACE, KEYEVENTF_KEYUP);
    focus(picker);
    clear();
    answer("KeyDown", &IKeyRoutedEventArgs_put_Handled);
    press_key(VK_SPACE);
    pump(200);
    raised("KeyDown", "a press the app used doesn't open a date picker");
    clear();
    IControl_put_IsEnabled(picker, FALSE);
    press_key(VK_SPACE);
    pump(200);
    check(!strstr(events, "Opened"), "nor does one while it is disabled: \"%s\"", events);
    IControl_put_IsEnabled(picker, TRUE);
    focus(picker);
    clear();
    press_key(VK_SPACE);
    pump(300);
    raised("KeyDown Opened", "another does");
    press_key(VK_ESCAPE);
    pump(200);
    IControl_put_IsTabStop(picker, FALSE);
    clear();
    click(30, 48);
    pump(300);
    raised("Opened", "a click opens one that isn't a tab stop");
    press_key(VK_ESCAPE);
    pump(200);
    focus(button);
    send_key(VK_SPACE, 0);
    IButtonBase_get_IsPressed(base, &pressed);
    check(pressed == 1, "Space held again, %d", pressed);
    IVector_UIElement_Clear(children);
    pump(100);
    IButtonBase_get_IsPressed(base, &pressed);
    check(!pressed, "until the button is taken out, %d", pressed);
    send_key(VK_SPACE, KEYEVENTF_KEYUP);
    IButtonBase_Release(base);
    IControl_Release(button);
    IControl_Release(picker);
    unload(object);
}

/* a button held with Space is taken out, and a handler of its visual states focuses another one that goes with it */
static void check_state_handler(void)
{
    typedef HRESULT (WINAPI *get_at)(void *iface, UINT32 index, IInspectable **out);
    IVisualStateManagerStatics *states;
    IVisualTreeHelperStatics *helper;
    IInspectable *object, *groups = NULL, *group = NULL;
    IDependencyObject *dobj, *root = NULL;
    FocusState state = 9;
    IFrameworkElement *fe;
    IControl *button;
    HRESULT hr;

    object = xaml_load(L"<StackPanel" NS L" Background='White'><Button x:Name='button'><Button.Template><ControlTemplate TargetType='Button'>"
                       L"<Grid Background='Red' Width='50' Height='30'><VisualStateManager.VisualStateGroups><VisualStateGroup x:Name='CommonStates'>"
                       L"<VisualState x:Name='Normal'/><VisualState x:Name='Pressed'/></VisualStateGroup></VisualStateManager.VisualStateGroups></Grid>"
                       L"</ControlTemplate></Button.Template></Button><Button x:Name='other' Content='Two'/></StackPanel>", &hr);
    if (!object) { check(0, "loads, hr %#lx", hr); return; }
    button = find(object, L"button", &IID_IControl);
    focus_other = find(object, L"other", &IID_IControl);
    show(object);
    pump(300);
    helper = get_factory(L"Windows.UI.Xaml.Media.VisualTreeHelper", &IID_IVisualTreeHelperStatics);
    states = get_factory(L"Windows.UI.Xaml.VisualStateManager", &IID_IVisualStateManagerStatics);
    IControl_QueryInterface(button, &IID_IDependencyObject, (void **)&dobj);
    IVisualTreeHelperStatics_GetChild(helper, dobj, 0, &root);
    IDependencyObject_Release(dobj);
    if (root && SUCCEEDED(IDependencyObject_QueryInterface(root, &IID_IFrameworkElement, (void **)&fe)))
    {
        IVisualStateManagerStatics_GetVisualStateGroups(states, fe, (void *)&groups);
        IFrameworkElement_Release(fe);
    }
    if (groups) ((get_at)(*(void ***)groups)[6])(groups, 0, &group);
    check(!!group, "the template's states");
    if (group)
    {
        focus(button);
        send_key(VK_SPACE, 0);
        pump(50);
        focus_other_calls = 0;
        hear(group, "FocusOther", &IVisualStateGroup_add_CurrentStateChanged);
        IVector_UIElement_Clear(children);
        IControl_get_FocusState(focus_other, &state);
        check(state == FocusState_Unfocused, "nothing taken out has the focus, %d", state);
        pump(100);
        IControl_get_FocusState(focus_other, &state);
        check(focus_other_calls == 1, "the button's state changes once, %u", focus_other_calls);
        check(state == FocusState_Unfocused, "still nothing has, %d", state);
        send_key(VK_SPACE, KEYEVENTF_KEYUP);
        IInspectable_Release(group);
    }
    if (groups) IInspectable_Release(groups);
    if (root) IDependencyObject_Release(root);
    IVisualTreeHelperStatics_Release(helper);
    IVisualStateManagerStatics_Release(states);
    IControl_Release(button);
    unload(object);
    IControl_Release(focus_other);
}

/* what isn't white, in the picture taken last */
static RECT drawn(void)
{
    RECT rect = { 9999, 9999, -1, -1 };
    int x, y;

    snapshot();
    for (y = 60; y < 600; y += 2) for (x = 0; x < 900; x += 2) if (pixel(x, y) != 0xffffff)
    {
        rect.left = min(rect.left, x); rect.top = min(rect.top, y);
        rect.right = max(rect.right, x); rect.bottom = max(rect.bottom, y);
    }
    return rect;
}

/* ShowAt in an Opening handler changes nothing about the menu that is opening */
static void check_menu_opening(void)
{
    IInspectable *object, *flyout;
    IFlyoutBase *base;
    IFrameworkElement *fe;
    RECT plain, again;
    HRESULT hr;

    object = xaml_load(L"<Grid" NS L" Background='White'><Border x:Name='target' Width='100' Height='50' Background='White'"
                       L" HorizontalAlignment='Left' VerticalAlignment='Top'/></Grid>", &hr);
    if (!object) { check(0, "loads, hr %#lx", hr); return; }
    flyout = xaml_load(L"<MenuFlyout" NS L"><MenuFlyoutItem Text='One'/><MenuFlyoutItem Text='Two'/></MenuFlyout>", &hr);
    if (!flyout) { check(0, "loads, hr %#lx", hr); IInspectable_Release(object); return; }
    fe = find(object, L"target", &IID_IFrameworkElement);
    show_again_at = find(object, L"target", &IID_IUIElement);
    show(object);
    pump(300);
    IInspectable_QueryInterface(flyout, &IID_IFlyoutBase, (void **)&base);
    IFlyoutBase_ShowAt(base, fe);
    pump(500);
    plain = drawn();
    IFlyoutBase_Hide(base);
    pump(300);
    hear(flyout, "ShowAgain", &IFlyoutBase_add_Opening);
    clear();
    IFlyoutBase_ShowAt(base, fe);
    pump(500);
    again = drawn();
    raised("ShowAgain", "Opening");
    check(plain.right > plain.left && EqualRect(&plain, &again), "the menu is where it was asked for, %ld,%ld and %ld,%ld",
          plain.left, plain.top, again.left, again.top);
    IFlyoutBase_Hide(base);
    IFlyoutBase_Release(base);
    IFrameworkElement_Release(fe);
    IUIElement_Release(show_again_at);
    IInspectable_Release(flyout);
    unload(object);
}

/* SelectedValue is the property of the selected item that SelectedValuePath names, and selects by it */
static void check_selected_value(void)
{
    static const WCHAR *const values[] = { L"three", L"none", L"one" };
    static const INT32 expected[] = { 2, -1, 0 };
    IPropertyValueStatics *statics = get_factory(L"Windows.Foundation.PropertyValue", &IID_IPropertyValueStatics);
    IInspectable *object, *value = NULL;
    IPropertyValue *pv;
    ISelector *list;
    HSTRING str = NULL;
    INT32 index;
    HRESULT hr;
    UINT32 i;

    object = xaml_load(L"<Grid" NS L"><ListView x:Name='list' SelectedValuePath='Tag'><ListViewItem Tag='one' Content='1'/>"
                       L"<ListViewItem Tag='two' Content='2'/><ListViewItem Tag='three' Content='3'/></ListView></Grid>", &hr);
    if (!object || !statics || !(list = find(object, L"list", &IID_ISelector))) { check(0, "loads, hr %#lx", hr); return; }
    show(object);
    pump(200);
    ISelector_get_SelectedValue(list, &value);
    check(!value, "nothing is selected");
    ISelector_put_SelectedIndex(list, 1);
    ISelector_get_SelectedValue(list, &value);
    if (value && SUCCEEDED(IInspectable_QueryInterface(value, &IID_IPropertyValue, (void **)&pv)))
    {
        IPropertyValue_GetString(pv, &str);
        IPropertyValue_Release(pv);
    }
    if (value) IInspectable_Release(value);
    check(!wcscmp(WindowsGetStringRawBuffer(str, NULL), L"two"), "the second item's Tag, \"%ls\"", WindowsGetStringRawBuffer(str, NULL));
    WindowsDeleteString(str);
    for (i = 0; i < sizeof(values) / sizeof(values[0]); i++)
    {
        str = hs(values[i]);
        IPropertyValueStatics_CreateString(statics, str, &value);
        WindowsDeleteString(str);
        ISelector_put_SelectedValue(list, value);
        IInspectable_Release(value);
        index = -2;
        ISelector_get_SelectedIndex(list, &index);
        check(index == expected[i], "SelectedValue \"%ls\" selects %d", values[i], index);
    }
    ISelector_Release(list);
    IPropertyValueStatics_Release(statics);
    unload(object);
}

static void check_hub(void)
{
    IInspectable *object, *hub, *third, *headers = NULL;
    IVector_IInspectable *vector;
    UINT32 count = 0;
    INT32 index = 0;
    HRESULT hr;

    object = xaml_load(L"<Grid" NS L" Background='White'><Hub x:Name='hub' Header='Top' Width='600' Height='300' HorizontalAlignment='Left'"
                       L" VerticalAlignment='Top'><HubSection Header='One' Width='400' IsHeaderInteractive='True'><DataTemplate>"
                       L"<Border Background='#ff0000' Height='50'/></DataTemplate></HubSection><HubSection Header='Two' Width='400'/>"
                       L"<HubSection x:Name='third' Header='Three' Width='400'/></Hub></Grid>", &hr);
    if (!object) { check(0, "loads, hr %#lx", hr); return; }
    hub = find(object, L"hub", &IID_IInspectable);
    hear(hub, "SectionsInViewChanged", &IHub_add_SectionsInViewChanged);
    hear(hub, "SectionHeaderClick", &IHub_add_SectionHeaderClick);
    call(hub, &IHub_get_DefaultSectionIndex, &index);
    check(index == -1, "DefaultSectionIndex %d", index);
    check(collection_size(hub, &IHub_get_Sections) == 3, "sections from markup, %d", collection_size(hub, &IHub_get_Sections));
    check(!collection_size(hub, &IHub_get_SectionsInView), "none is in view yet, %d", collection_size(hub, &IHub_get_SectionsInView));
    clear();
    show(object);
    pump(500);
    raised("SectionsInViewChanged", "the Hub shown");
    check(collection_size(hub, &IHub_get_SectionsInView) == 2, "two in view, %d", collection_size(hub, &IHub_get_SectionsInView));
    snapshot();
    for (index = 60; index < 299 && pixel(100, index) != 0xff0000; index++) ;
    check(pixel(100, index + 40) == 0xff0000, "a section shows its ContentTemplate, %d", index);

    clear();
    for (index -= 8; index > 40 && !strcmp(events, ""); index -= 12) click(30, index);
    raised("SectionHeaderClick", "a header clicked");
    clear();
    if ((third = find(object, L"third", &IID_IInspectable)))
    {
        hr = call(hub, &IHub_ScrollToSection, third);
        pump(1000);
        check(hr == S_OK, "ScrollToSection, hr %#lx", hr);
        raised("SectionsInViewChanged", "scrolled to the last section");
        clear();
        call(third, &IHubSection_put_Header, NULL);
        pump(300);
        raised("", "a header taken away, which leaves the sections where they are");
        call(hub, &IHub_get_SectionHeaders, &headers);
        if (headers && SUCCEEDED(IInspectable_QueryInterface(headers, &IID_IVector_IInspectable, (void **)&vector)))
        {
            IVector_IInspectable_get_Size(vector, &count);
            IVector_IInspectable_Release(vector);
        }
        check(count == 3, "each section has its header in SectionHeaders, %u", count);
        if (headers) IInspectable_Release(headers);
        IInspectable_Release(third);
    }
    IInspectable_Release(hub);
    unload(object);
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
    check_svg();
    check_calendar();
    check_pickers();
    check_late_header();
    check_hub();
    check_selected_value();
    check_cleared_time();
    check_times();
    check_longest_time();
    check_language();
    check_held_space();
    check_state_handler();
    check_menu_opening();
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
