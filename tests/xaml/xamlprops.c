/* Dependency properties of wine-pogue's Windows.UI.Xaml: what GetValue gives for one nobody set, the type its value is
 * boxed as, and the RegisterPropertyChangedCallback handlers of a property set in each of the ways it can be. */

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

static IDependencyProperty *get_dp(const WCHAR *class_name, REFIID iid, UINT32 slot)
{
    IDependencyProperty *dp = NULL;
    IInspectable *statics = get_factory(class_name, iid);

    if (!statics) return NULL;
    ((HRESULT (WINAPI *)(IInspectable *, IDependencyProperty **))((void **)statics->lpVtbl)[slot])(statics, &dp);
    IInspectable_Release(statics);
    return dp;
}
#define DP(class, iface, name) get_dp(L"Windows.UI.Xaml." class, &IID_ ## iface, \
                                      offsetof(iface ## Vtbl, get_ ## name ## Property) / sizeof(void *))

static IVector_UIElement *children;   /* of the window's Grid */

static void show(IInspectable *object)
{
    IUIElement *ui;

    IInspectable_QueryInterface(object, &IID_IUIElement, (void **)&ui);
    IVector_UIElement_Append(children, ui);
    IUIElement_Release(ui);
}

static IInspectable *get_value(IDependencyObject *object, IDependencyProperty *dp)
{
    IInspectable *value = NULL;
    HRESULT hr = IDependencyObject_GetValue(object, dp, &value);
    if (hr != S_OK) check(0, "GetValue, hr %#lx", hr);
    return value;
}

/* what a value is, and its number or the bytes in it, as text */
static const char *describe(IInspectable *value)
{
    static char buf[4][400];
    static int next;
    char *out = buf[next++ & 3];
    PropertyType type = 0;
    IPropertyValue *pv;
    HSTRING name = NULL;

    if (!value) return "null";
    IInspectable_GetRuntimeClassName(value, &name);
    snprintf(out, 400, "%ls", WindowsGetStringRawBuffer(name, NULL));
    WindowsDeleteString(name);
    if (FAILED(IInspectable_QueryInterface(value, &IID_IPropertyValue, (void **)&pv))) return out;
    IPropertyValue_get_Type(pv, &type);
    if (type == PropertyType_Boolean) { boolean b; IPropertyValue_GetBoolean(pv, &b); sprintf(out, "Boolean %d", b); }
    else if (type == PropertyType_Int32) { INT32 i; IPropertyValue_GetInt32(pv, &i); sprintf(out, "Int32 %d", i); }
    else if (type == PropertyType_Double) { double d; IPropertyValue_GetDouble(pv, &d); if (d != d) strcpy(out, "Double nan"); else sprintf(out, "Double %g", d); }
    else if (type == PropertyType_String) { HSTRING s; IPropertyValue_GetString(pv, &s); sprintf(out, "String %ls", WindowsGetStringRawBuffer(s, NULL)); WindowsDeleteString(s); }
    else if (type == PropertyType_OtherType)
    {
        /* IReference<T>::get_Value, by the first interface the box names */
        IInspectable *ref = NULL;
        ULONG count = 0, i;
        IID *iids = NULL;
        BYTE data[64];

        memset(data, 0xcc, sizeof(data));
        IInspectable_GetIids(value, &count, &iids);
        for (i = 0; i < count && !ref; i++)
            if (!IsEqualGUID(&iids[i], &IID_IPropertyValue)) IInspectable_QueryInterface(value, &iids[i], (void **)&ref);
        CoTaskMemFree(iids);
        if (ref)
        {
            ((HRESULT (WINAPI *)(IInspectable *, void *))((void **)ref->lpVtbl)[6])(ref, data);
            if (strstr(out, "Thickness") || strstr(out, "CornerRadius") || strstr(out, "TypeName")) sprintf(out + strlen(out), " %g", *(double *)data);
            else if (strstr(out, "FontWeight")) sprintf(out + strlen(out), " %u", *(WORD *)data);
            else sprintf(out + strlen(out), " %d", *(int *)data);
            IInspectable_Release(ref);
        }
    }
    else sprintf(out + strlen(out), " type %d", type);
    IPropertyValue_Release(pv);
    return out;
}

static void check_value(IDependencyObject *object, IDependencyProperty *dp, const char *name, const char *expect)
{
    IInspectable *value = get_value(object, dp);
    const char *got = describe(value);
    check(!strcmp(got, expect), "%s is %s, expected %s", name, got, expect);
    if (value) IInspectable_Release(value);
}

struct callback
{
    IDependencyPropertyChangedCallback IDependencyPropertyChangedCallback_iface;
    LONG ref;
    int calls;
    IDependencyObject *sender;
    IDependencyProperty *dp;
    char seen[100];   /* GetValue inside the last call */
};

static HRESULT WINAPI callback_QueryInterface(IDependencyPropertyChangedCallback *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_IUnknown) && !IsEqualGUID(iid, &IID_IAgileObject) &&
        !IsEqualGUID(iid, &IID_IDependencyPropertyChangedCallback)) return E_NOINTERFACE;
    IDependencyPropertyChangedCallback_AddRef(iface);
    *out = iface;
    return S_OK;
}
static ULONG WINAPI callback_AddRef(IDependencyPropertyChangedCallback *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, struct callback, IDependencyPropertyChangedCallback_iface)->ref);
}
static ULONG WINAPI callback_Release(IDependencyPropertyChangedCallback *iface)
{
    return InterlockedDecrement(&CONTAINING_RECORD(iface, struct callback, IDependencyPropertyChangedCallback_iface)->ref);
}
static HRESULT WINAPI callback_Invoke(IDependencyPropertyChangedCallback *iface, IDependencyObject *sender, IDependencyProperty *dp)
{
    struct callback *impl = CONTAINING_RECORD(iface, struct callback, IDependencyPropertyChangedCallback_iface);
    IInspectable *value = NULL;

    impl->calls++;
    impl->sender = sender;
    impl->dp = dp;
    IDependencyObject_GetValue(sender, dp, &value);
    lstrcpynA(impl->seen, describe(value), sizeof(impl->seen));
    if (value) IInspectable_Release(value);
    return S_OK;
}
static IDependencyPropertyChangedCallbackVtbl callback_vtbl = { callback_QueryInterface, callback_AddRef, callback_Release, callback_Invoke };

static INT64 watch(IDependencyObject *object, IDependencyProperty *dp, struct callback *callback)
{
    IDependencyObject2 *object2;
    INT64 token = 0;
    HRESULT hr;

    memset(callback, 0, sizeof(*callback));
    callback->IDependencyPropertyChangedCallback_iface.lpVtbl = &callback_vtbl;
    callback->ref = 1;
    IDependencyObject_QueryInterface(object, &IID_IDependencyObject2, (void **)&object2);
    hr = IDependencyObject2_RegisterPropertyChangedCallback(object2, dp, &callback->IDependencyPropertyChangedCallback_iface, &token);
    if (hr != S_OK) check(0, "RegisterPropertyChangedCallback, hr %#lx", hr);
    IDependencyObject2_Release(object2);
    return token;
}

static IPropertyValueStatics *values;

#define called(cb, n, value, ...) do { int c_ = (cb)->calls; (cb)->calls = 0; \
    check(c_ == (n) && (!(n) || !strcmp((cb)->seen, value)), __VA_ARGS__); \
    if (c_ != (n) || ((n) && strcmp((cb)->seen, value))) printf("    %d calls, the value then %s\n", c_, (cb)->seen); } while (0)

static void check_defaults(void)
{
    static const struct { const char *name, *button, *text_block; } expect[] =
    {
        { "Width", "Double nan", "Double nan" },
        { "ActualWidth", "Double 0", "Double 0" },
        { "MaxWidth", "Double inf", "Double inf" },
        { "HorizontalAlignment", "Windows.Foundation.IReference`1<Windows.UI.Xaml.HorizontalAlignment> 3", "Windows.Foundation.IReference`1<Windows.UI.Xaml.HorizontalAlignment> 3" },
        { "Margin", "Windows.Foundation.IReference`1<Windows.UI.Xaml.Thickness> 0", "Windows.Foundation.IReference`1<Windows.UI.Xaml.Thickness> 0" },
        { "Tag", "null", "null" },
        { "FlowDirection", "Windows.Foundation.IReference`1<Windows.UI.Xaml.FlowDirection> 0", "Windows.Foundation.IReference`1<Windows.UI.Xaml.FlowDirection> 0" },
        { "RequestedTheme", "Windows.Foundation.IReference`1<Windows.UI.Xaml.ElementTheme> 0", "Windows.Foundation.IReference`1<Windows.UI.Xaml.ElementTheme> 0" },
        { "Visibility", "Windows.Foundation.IReference`1<Windows.UI.Xaml.Visibility> 0", "Windows.Foundation.IReference`1<Windows.UI.Xaml.Visibility> 0" },
        { "IsHitTestVisible", "Boolean 1", "Boolean 1" },
        { "Opacity", "Double 1", "Double 1" },
        { "ManipulationMode", "Windows.Foundation.IReference`1<Windows.UI.Xaml.Input.ManipulationModes> 65536", "Windows.Foundation.IReference`1<Windows.UI.Xaml.Input.ManipulationModes> 65536" },
        { "IsTabStop", "Boolean 1", NULL },
        { "IsEnabled", "Boolean 1", NULL },
        { "TabIndex", "Int32 2147483647", NULL },
        { "CharacterSpacing", "Int32 0", NULL },
        { "FontWeight", "Windows.Foundation.IReference`1<Windows.UI.Text.FontWeight> 400", NULL },
        { "FontStretch", "Windows.Foundation.IReference`1<Windows.UI.Text.FontStretch> 5", NULL },
        { "CornerRadius", "Windows.Foundation.IReference`1<Windows.UI.Xaml.CornerRadius> 0", NULL },
        { "ClickMode", "Windows.Foundation.IReference`1<Windows.UI.Xaml.Controls.ClickMode> 0", NULL },
        { "IsPressed", "Boolean 0", NULL },
    };
    IDependencyProperty *dps[] =
    {
        DP(L"FrameworkElement", IFrameworkElementStatics, Width), DP(L"FrameworkElement", IFrameworkElementStatics, ActualWidth),
        DP(L"FrameworkElement", IFrameworkElementStatics, MaxWidth), DP(L"FrameworkElement", IFrameworkElementStatics, HorizontalAlignment),
        DP(L"FrameworkElement", IFrameworkElementStatics, Margin), DP(L"FrameworkElement", IFrameworkElementStatics, Tag),
        DP(L"FrameworkElement", IFrameworkElementStatics, FlowDirection), DP(L"FrameworkElement", IFrameworkElementStatics2, RequestedTheme),
        DP(L"UIElement", IUIElementStatics, Visibility), DP(L"UIElement", IUIElementStatics, IsHitTestVisible),
        DP(L"UIElement", IUIElementStatics, Opacity), DP(L"UIElement", IUIElementStatics, ManipulationMode),
        DP(L"Controls.Control", IControlStatics, IsTabStop), DP(L"Controls.Control", IControlStatics, IsEnabled),
        DP(L"Controls.Control", IControlStatics, TabIndex), DP(L"Controls.Control", IControlStatics, CharacterSpacing),
        DP(L"Controls.Control", IControlStatics, FontWeight), DP(L"Controls.Control", IControlStatics, FontStretch),
        DP(L"Controls.Control", IControlStatics7, CornerRadius), DP(L"Controls.Primitives.ButtonBase", IButtonBaseStatics, ClickMode),
        DP(L"Controls.Primitives.ButtonBase", IButtonBaseStatics, IsPressed),
    };
    static const WCHAR *const texts[] = { L"<ContentControl" NS L"/>", L"<TextBlock" NS L"/>", L"<Button" NS L"/>" };
    IDependencyObject *object;
    IInspectable *loaded;
    char name[200];
    HRESULT hr;
    UINT32 i, j;

    for (j = 0; j < 3; j++)
    {
        loaded = xaml_load(texts[j], &hr);
        IInspectable_QueryInterface(loaded, &IID_IDependencyObject, (void **)&object);
        for (i = 0; i < ARRAYSIZE(expect); i++)
        {
            const char *want = j == 1 ? expect[i].text_block : expect[i].button;
            if (!want || (j != 2 && i >= 19)) continue;
            /* a Button's style aligns it, also before it is shown */
            if (j == 2 && i == 3) want = "Windows.Foundation.IReference`1<Windows.UI.Xaml.HorizontalAlignment> 0";
            sprintf(name, "a new %s's %s", j == 1 ? "TextBlock" : j ? "Button" : "ContentControl", expect[i].name);
            check_value(object, dps[i], name, want);
        }
        IDependencyObject_Release(object);
        IInspectable_Release(loaded);
    }
}

static void check_boxes(void)
{
    IInspectable *loaded, *value;
    IDependencyObject *object;
    IPropertyValue *pv = NULL;
    boolean scalar = 9;
    double number = 0;
    INT32 i = 0;
    HRESULT hr;

    loaded = xaml_load(L"<Button" NS L"/>", &hr);
    IInspectable_QueryInterface(loaded, &IID_IDependencyObject, (void **)&object);
    value = get_value(object, DP(L"FrameworkElement", IFrameworkElementStatics, HorizontalAlignment));
    if (value) IInspectable_QueryInterface(value, &IID_IPropertyValue, (void **)&pv);
    check(!!pv, "an enumeration's box is an IPropertyValue");
    if (pv)
    {
        IPropertyValue_get_IsNumericScalar(pv, &scalar);
        check(scalar == TRUE, "and a number");
        hr = IPropertyValue_GetInt32(pv, &i);
        check(hr == S_OK && !i, "GetInt32, hr %#lx, %d", hr, i);
        hr = IPropertyValue_GetDouble(pv, &number);
        check(FAILED(hr), "but GetDouble fails, hr %#lx, %g", hr, number);
        IPropertyValue_Release(pv);
    }
    if (value)
    {
        hr = IDependencyObject_SetValue(object, DP(L"FrameworkElement", IFrameworkElementStatics, VerticalAlignment), value);
        check(hr == S_OK, "a box of another enumeration is taken, hr %#lx", hr);
        check_value(object, DP(L"FrameworkElement", IFrameworkElementStatics, VerticalAlignment), "VerticalAlignment then",
                    "Windows.Foundation.IReference`1<Windows.UI.Xaml.VerticalAlignment> 0");
        hr = IDependencyObject_SetValue(object, DP(L"FrameworkElement", IFrameworkElementStatics, HorizontalAlignment), value);
        check(hr == S_OK, "its own is, hr %#lx", hr);
        IInspectable_Release(value);
    }
    IDependencyObject_Release(object);
    IInspectable_Release(loaded);
}

static void check_callbacks(void)
{
    IDependencyProperty *width = DP(L"FrameworkElement", IFrameworkElementStatics, Width), *name = DP(L"FrameworkElement", IFrameworkElementStatics, Name);
    IDependencyProperty *visibility = DP(L"UIElement", IUIElementStatics, Visibility), *enabled = DP(L"Controls.Control", IControlStatics, IsEnabled);
    IDependencyProperty *tab_index = DP(L"Controls.Control", IControlStatics, TabIndex), *unset_probe = width;
    IDependencyPropertyStatics *dp_statics = get_factory(L"Windows.UI.Xaml.DependencyProperty", &IID_IDependencyPropertyStatics);
    static struct callback on_width, on_name, on_visibility, on_enabled, on_index, second;
    IInspectable *loaded, *value, *unset = NULL;
    IDependencyObject2 *object2;
    IDependencyObject *object;
    IFrameworkElement *fe;
    IUIElement *ui;
    IControl *control;
    HSTRING str;
    INT64 token;
    HRESULT hr;

    IDependencyPropertyStatics_get_UnsetValue(dp_statics, &unset);
    loaded = xaml_load(L"<Button" NS L"/>", &hr);
    IInspectable_QueryInterface(loaded, &IID_IDependencyObject, (void **)&object);
    IInspectable_QueryInterface(loaded, &IID_IDependencyObject2, (void **)&object2);
    IInspectable_QueryInterface(loaded, &IID_IFrameworkElement, (void **)&fe);
    IInspectable_QueryInterface(loaded, &IID_IUIElement, (void **)&ui);
    IInspectable_QueryInterface(loaded, &IID_IControl, (void **)&control);
    token = watch(object, width, &on_width);
    watch(object, name, &on_name);
    watch(object, visibility, &on_visibility);
    watch(object, enabled, &on_enabled);
    watch(object, tab_index, &on_index);
    called(&on_width, 0, "", "registering a callback doesn't call it");

    IDependencyObject_ReadLocalValue(object, unset_probe, &value);
    check(value == unset, "ReadLocalValue of a property nobody set is UnsetValue");
    IFrameworkElement_put_Width(fe, 50);
    called(&on_width, 1, "Double 50", "put_Width calls the callback, with the new value to read");
    check(on_width.dp == width && on_width.sender, "and hands it the element and the property");
    IFrameworkElement_put_Width(fe, 50);
    called(&on_width, 0, "", "put_Width with the same value doesn't");
    IPropertyValueStatics_CreateDouble(values, 60, &value);
    IDependencyObject_SetValue(object, width, value);
    called(&on_width, 1, "Double 60", "SetValue calls it once");
    IDependencyObject_SetValue(object, width, value);
    called(&on_width, 0, "", "SetValue with the same value doesn't");
    IInspectable_Release(value);
    IDependencyObject_ReadLocalValue(object, width, &value);
    check(!strcmp(describe(value), "Double 60"), "ReadLocalValue then is %s", describe(value));
    hr = IDependencyObject_ClearValue(object, width);
    called(&on_width, 1, "Double nan", "ClearValue brings the default back and calls it, hr %#lx", hr);
    IDependencyObject_ReadLocalValue(object, width, &value);
    check(value == unset, "and ReadLocalValue is UnsetValue again");
    IDependencyObject_ClearValue(object, width);
    called(&on_width, 0, "", "ClearValue of an unset property doesn't call it");

    str = hs(L"the name");
    IFrameworkElement_put_Name(fe, str);
    WindowsDeleteString(str);
    called(&on_name, 1, "String the name", "put_Name");
    IUIElement_put_Visibility(ui, Visibility_Collapsed);
    called(&on_visibility, 1, "Windows.Foundation.IReference`1<Windows.UI.Xaml.Visibility> 1", "put_Visibility");
    IControl_put_TabIndex(control, 3);
    called(&on_index, 1, "Int32 3", "put_TabIndex");
    IControl_put_IsEnabled(control, FALSE);
    check(on_enabled.calls >= 1 && !strcmp(on_enabled.seen, "Boolean 0"), "put_IsEnabled, %d calls", on_enabled.calls);

    /* a second one, and one taken away */
    watch(object, width, &second);
    IDependencyObject2_UnregisterPropertyChangedCallback(object2, width, token);
    check(on_width.ref == 1, "an unregistered callback is let go");
    IFrameworkElement_put_Width(fe, 70);
    called(&on_width, 0, "", "and not called");
    called(&second, 1, "Double 70", "while the other one is");

    IControl_Release(control);
    IUIElement_Release(ui);
    IFrameworkElement_Release(fe);
    IDependencyObject2_Release(object2);
    IDependencyObject_Release(object);
    IInspectable_Release(loaded);
    IDependencyPropertyStatics_Release(dp_statics);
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

static void check_theme(void)
{
    IInspectable *loaded, *inner;
    IFrameworkElement *fe, *inner_fe;
    IFrameworkElement2 *fe2;
    IFrameworkElement6 *inner6;
    EventRegistrationToken token;
    ElementTheme theme = 9;
    HSTRING str;
    HRESULT hr;

    loaded = xaml_load(L"<Grid" NS L" RequestedTheme=\"Light\"><Button x:Name=\"inner\"/></Grid>", &hr);
    show(loaded);
    pump(50);
    IInspectable_QueryInterface(loaded, &IID_IFrameworkElement, (void **)&fe);
    str = hs(L"inner");
    IFrameworkElement_FindName(fe, str, &inner);
    WindowsDeleteString(str);
    if (!inner) { check(0, "FindName"); return; }
    IInspectable_QueryInterface(inner, &IID_IFrameworkElement, (void **)&inner_fe);
    IInspectable_QueryInterface(inner, &IID_IFrameworkElement6, (void **)&inner6);
    IInspectable_QueryInterface(loaded, &IID_IFrameworkElement2, (void **)&fe2);
    IFrameworkElement6_get_ActualTheme(inner6, &theme);
    check(theme == ElementTheme_Light, "ActualTheme follows an ancestor's RequestedTheme, %d", theme);
    IFrameworkElement6_add_ActualThemeChanged(inner6, (void *)&event_handler, &token);
    IFrameworkElement2_put_RequestedTheme(fe2, ElementTheme_Dark);
    check(event_calls == 1, "ActualThemeChanged is raised when it changes, %d calls", event_calls);
    IFrameworkElement6_get_ActualTheme(inner6, &theme);
    check(theme == ElementTheme_Dark, "ActualTheme is the new one, %d", theme);
    IFrameworkElement2_put_RequestedTheme(fe2, ElementTheme_Dark);
    check(event_calls == 1, "and not when it is set again, %d calls", event_calls);
    IFrameworkElement6_remove_ActualThemeChanged(inner6, token);
    IFrameworkElement2_Release(fe2);
    IFrameworkElement6_Release(inner6);
    IFrameworkElement_Release(inner_fe);
    IInspectable_Release(inner);
    IFrameworkElement_Release(fe);
    IInspectable_Release(loaded);
}

/* a {Binding ElementName} follows its source's property however it is set, and a style leaves alone what was set */
static void check_followers(void)
{
    IInspectable *loaded, *text;
    IFrameworkElement *fe;
    ITextBlock *block;
    IDependencyObject *object;
    HSTRING str;
    HRESULT hr;

    loaded = xaml_load(L"<Grid" NS L" x:Name=\"root\" Width=\"30\"><Grid.Resources><Style x:Key=\"s\" TargetType=\"Grid\"><Setter Property=\"MinWidth\" Value=\"7\"/>"
                       L"<Setter Property=\"MinHeight\" Value=\"8\"/></Style></Grid.Resources>"
                       L"<TextBlock x:Name=\"text\" Text=\"{Binding Width, ElementName=root}\"/></Grid>", &hr);
    if (!loaded) { check(0, "load, hr %#lx", hr); return; }
    show(loaded);
    pump(100);
    IInspectable_QueryInterface(loaded, &IID_IFrameworkElement, (void **)&fe);
    IInspectable_QueryInterface(loaded, &IID_IDependencyObject, (void **)&object);
    str = hs(L"text");
    IFrameworkElement_FindName(fe, str, &text);
    WindowsDeleteString(str);
    IInspectable_QueryInterface(text, &IID_ITextBlock, (void **)&block);
    ITextBlock_get_Text(block, &str);
    check(!wcscmp(WindowsGetStringRawBuffer(str, NULL), L"30"), "bound to the other's Width: %ls", WindowsGetStringRawBuffer(str, NULL));
    WindowsDeleteString(str);
    IFrameworkElement_put_Width(fe, 45);
    pump(100);
    ITextBlock_get_Text(block, &str);
    check(!wcscmp(WindowsGetStringRawBuffer(str, NULL), L"45"), "put_Width moves it: %ls", WindowsGetStringRawBuffer(str, NULL));
    WindowsDeleteString(str);
    ITextBlock_Release(block);
    IInspectable_Release(text);

    {
        IResourceDictionary *resources;
        IMap_IInspectable_IInspectable *map;
        IInspectable *key, *style;
        IStyle *istyle;
        DOUBLE width;

        IFrameworkElement_get_Resources(fe, &resources);
        IResourceDictionary_QueryInterface(resources, &IID_IMap_IInspectable_IInspectable, (void **)&map);
        str = hs(L"s");
        IPropertyValueStatics_CreateString(values, str, &key);
        WindowsDeleteString(str);
        IMap_IInspectable_IInspectable_Lookup(map, key, &style);
        IInspectable_QueryInterface(style, &IID_IStyle, (void **)&istyle);
        IFrameworkElement_put_MinWidth(fe, 20);
        IFrameworkElement_put_Style(fe, istyle);
        IFrameworkElement_get_MinWidth(fe, &width);
        check(width == 20, "a style leaves a property alone that was set, %g", width);
        IFrameworkElement_get_MinHeight(fe, &width);
        check(width == 8, "and sets the others, %g", width);
        IDependencyObject_ClearValue(object, DP(L"FrameworkElement", IFrameworkElementStatics, MinWidth));
        IFrameworkElement_get_MinWidth(fe, &width);
        check(width == 7, "ClearValue brings the style's value back, %g", width);
        IDependencyObject_ClearValue(object, DP(L"FrameworkElement", IFrameworkElementStatics, MinHeight));
        IFrameworkElement_get_MinHeight(fe, &width);
        check(width == 8, "and doesn't change a value that is the style's, %g", width);
        IStyle_Release(istyle);
        IInspectable_Release(style);
        IInspectable_Release(key);
        IMap_IInspectable_IInspectable_Release(map);
        IResourceDictionary_Release(resources);
    }
    IDependencyObject_Release(object);
    IFrameworkElement_Release(fe);
    IInspectable_Release(loaded);
}

static void CALLBACK verify(HWND window, UINT msg, UINT_PTR id, DWORD time)
{
    IApplicationStatics *statics;
    IApplication *app;

    KillTimer(NULL, id);
    values = get_factory(L"Windows.Foundation.PropertyValue", &IID_IPropertyValueStatics);
    check_defaults();
    check_boxes();
    check_callbacks();
    check_followers();
    check_theme();
    IPropertyValueStatics_Release(values);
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
static HRESULT WINAPI app_GetRuntimeClassName(IApplicationOverrides *iface, HSTRING *name) { *name = hs(L"XamlProps.App"); return S_OK; }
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
