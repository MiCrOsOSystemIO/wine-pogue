/* Classes an app makes or derives its own from: that each has its factory, and that what the app's class overrides
 * (StyleSelector, GroupStyleSelector, VisualStateManager) is asked. */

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

static const GUID IID_IStyleSelectorFactory_ = {0x9e942ae7,0x3761,0x447f,{0x8f,0x97,0x29,0xe3,0x9d,0x5e,0xb3,0x10}};
static const GUID IID_IStyleSelectorOverrides_ = {0x08add66d,0x0e2e,0x43a0,{0xae,0xca,0x8f,0xaa,0x94,0xb9,0xd0,0x17}};
static const GUID IID_IGroupStyleSelectorFactory_ = {0xbf570d33,0xb2f6,0x481f,{0xa4,0x50,0xc8,0x0c,0x29,0x1f,0xb2,0x2d}};
static const GUID IID_IGroupStyleSelectorOverrides_ = {0xf691cab2,0x77ad,0x4d3d,{0xa5,0x1c,0x8e,0xf9,0xc3,0x83,0x64,0x56}};
static const GUID IID_IVisualStateManagerFactory_ = {0x85e598fd,0xa575,0x47b6,{0x9e,0x30,0x38,0x3c,0xd0,0x85,0x85,0xf2}};
static const GUID IID_IVisualStateManagerOverrides_ = {0x4a66910e,0x7979,0x43c8,{0x8f,0xf4,0xec,0x61,0x22,0x75,0x00,0x06}};
static const GUID IID_IContentPresenterFactory_ = {0x3339d4f7,0x4815,0x44c4,{0x9f,0x76,0x68,0xc8,0x38,0x80,0xef,0x10}};
static const GUID IID_IVisualTransitionFactory_ = {0xea75864f,0xd1e0,0x4dae,{0xb4,0x29,0x89,0xfc,0x32,0x27,0x24,0xf4}};
static const GUID IID_ICurrentChangingEventArgsFactory_ = {0x153bbeee,0x62f3,0x48cf,{0x81,0x83,0x8b,0xe2,0x6d,0xe3,0xa6,0x6e}};
static const GUID IID_IGroupStyleFactory_ = {0x56ff664f,0xe2d7,0x4f49,{0x80,0x3d,0xc7,0x27,0xcd,0xf9,0x37,0x2d}};
static const GUID IID_IBrushTransitionFactory_ = {0x3dbe7368,0x13d4,0x510c,{0xa2,0x15,0x75,0x39,0xf4,0x78,0x7b,0x52}};
static const GUID IID_IScalarTransitionFactory_ = {0xc9b1e9ee,0x90da,0x5ddd,{0xbe,0x64,0x3e,0x47,0x97,0x7e,0xa2,0x80}};
static const GUID IID_IVector3TransitionFactory_ = {0xc3706699,0xee9b,0x50dc,{0x88,0x07,0xf5,0x1d,0x5a,0x75,0x94,0x95}};
static const GUID IID_IAdaptiveTriggerFactory_ = {0xc966d482,0x5aeb,0x4841,{0x92,0x47,0xc1,0xa0,0xbd,0xd6,0xf5,0x9f}};
static const GUID IID_IBindingBaseFactory_ = {0x22dafc3a,0x7701,0x4666,{0xa1,0xba,0x98,0x59,0xbd,0xcf,0xec,0x34}};
static const GUID IID_IDataTemplateKeyFactory_ = {0xe96b2959,0xd982,0x4152,{0x91,0xcb,0xde,0x0e,0x4d,0xfd,0x76,0x93}};
static const GUID IID_IElementFactoryGetArgsFactory_ = {0xc3b6dae7,0x883b,0x5fd7,{0xbe,0x80,0x20,0x59,0xd8,0x77,0xe7,0x83}};
static const GUID IID_IElementFactoryRecycleArgsFactory_ = {0x8d926509,0xea0d,0x541b,{0x82,0x71,0xf9,0xe9,0x11,0x8f,0x5e,0x7c}};
static const GUID IID_IBasicConnectedAnimationConfigurationFactory_ = {0x95e6844a,0x4377,0x503c,{0xbe,0xe2,0x11,0xdf,0xcd,0x55,0x70,0xe6}};
static const GUID IID_IDirectConnectedAnimationConfigurationFactory_ = {0x059263e9,0xd2b3,0x5a77,{0x9c,0xf4,0xe2,0x6d,0x8b,0x54,0x26,0x08}};
static const GUID IID_IGravityConnectedAnimationConfigurationFactory_ = {0xe822c41f,0x3656,0x5090,{0x92,0xf5,0xc2,0x17,0xea,0xac,0xb6,0x82}};
static const GUID IID_IManipulationStartedRoutedEventArgsFactory_ = {0x84c1daa7,0x7272,0x4463,{0xb6,0xc3,0xa4,0x0b,0x9b,0xa1,0x51,0xfc}};

static const GUID IID_ICollectionViewSource_ = {0xa66a1146,0xd2fb,0x4ead,{0xbe,0x9f,0x35,0x78,0xa4,0x66,0xdc,0xfe}};

static const GUID IID_IAdaptiveTrigger_ = {0xa5f04119,0x0cd9,0x49f1,{0xa2,0x3f,0x44,0xe5,0x47,0xab,0x9f,0x1a}};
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

typedef HRESULT (WINAPI *create_fn)(void *factory, IInspectable *outer, IInspectable **inner, IInspectable **value);

/* an app's class derived from a XAML one: it answers one interface of overrides itself, the rest is the base's */
struct derived
{
    const void *const *vtbl;             /* IInspectable */
    const void *const *overrides_vtbl;
    const GUID *overrides_iid;
    IInspectable *inner;
    LONG ref;
};

static HRESULT WINAPI derived_QueryInterface(void *iface, REFIID iid, void **out)
{
    struct derived *impl = iface;
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable)) *out = &impl->vtbl;
    else if (impl->overrides_iid && IsEqualGUID(iid, impl->overrides_iid)) *out = &impl->overrides_vtbl;
    else return impl->inner ? IInspectable_QueryInterface(impl->inner, iid, out) : E_NOINTERFACE;
    InterlockedIncrement(&impl->ref);
    return S_OK;
}
static ULONG WINAPI derived_AddRef(void *iface) { return InterlockedIncrement(&((struct derived *)iface)->ref); }
static ULONG WINAPI derived_Release(void *iface) { return InterlockedDecrement(&((struct derived *)iface)->ref); }
static HRESULT WINAPI derived_GetIids(void *iface, ULONG *count, IID **iids) { *count = 0; *iids = NULL; return S_OK; }
static HRESULT WINAPI derived_GetRuntimeClassName(void *iface, HSTRING *name) { *name = hs(L"XamlClasses.Derived"); return S_OK; }
static HRESULT WINAPI derived_GetTrustLevel(void *iface, TrustLevel *level) { *level = BaseTrust; return S_OK; }

#define OVERRIDES(iface) CONTAINING_RECORD(iface, struct derived, overrides_vtbl)
static HRESULT WINAPI overrides_QueryInterface(void *iface, REFIID iid, void **out) { return derived_QueryInterface(OVERRIDES(iface), iid, out); }
static ULONG WINAPI overrides_AddRef(void *iface) { return derived_AddRef(OVERRIDES(iface)); }
static ULONG WINAPI overrides_Release(void *iface) { return derived_Release(OVERRIDES(iface)); }

static const void *const derived_vtbl[] = { derived_QueryInterface, derived_AddRef, derived_Release, derived_GetIids, derived_GetRuntimeClassName, derived_GetTrustLevel };
#define OVERRIDES_HEAD overrides_QueryInterface, overrides_AddRef, overrides_Release, derived_GetIids, derived_GetRuntimeClassName, derived_GetTrustLevel

static IInspectable *derive(struct derived *impl, const WCHAR *name, const GUID *factory_iid, const GUID *overrides_iid, const void *const *vtbl)
{
    void *factory = get_factory(name, factory_iid);
    IInspectable *value = NULL;
    HRESULT hr;

    memset(impl, 0, sizeof(*impl));
    impl->vtbl = derived_vtbl;
    impl->overrides_vtbl = vtbl;
    impl->overrides_iid = overrides_iid;
    impl->ref = 1;
    if (!factory) return NULL;
    hr = ((create_fn)(*(void ***)factory)[6])(factory, (IInspectable *)impl, &impl->inner, &value);
    IUnknown_Release((IUnknown *)factory);
    check(hr == S_OK && impl->inner && value, "an app's class derives from %ls, hr %#lx", name, hr);
    if (value) IInspectable_Release(value);
    return impl->inner ? (IInspectable *)impl : NULL;
}

/* every class can be made with its factory */
static void check_classes(void)
{
    static const struct { const WCHAR *name; const GUID *iid; } classes[] =
    {
        { L"Windows.UI.Xaml.Controls.GroupStyle", &IID_IGroupStyleFactory_ },
        { L"Windows.UI.Xaml.VisualTransition", &IID_IVisualTransitionFactory_ },
        { L"Windows.UI.Xaml.BrushTransition", &IID_IBrushTransitionFactory_ },
        { L"Windows.UI.Xaml.ScalarTransition", &IID_IScalarTransitionFactory_ },
        { L"Windows.UI.Xaml.Vector3Transition", &IID_IVector3TransitionFactory_ },
        { L"Windows.UI.Xaml.AdaptiveTrigger", &IID_IAdaptiveTriggerFactory_ },
        { L"Windows.UI.Xaml.VisualStateManager", &IID_IVisualStateManagerFactory_ },
        { L"Windows.UI.Xaml.Data.BindingBase", &IID_IBindingBaseFactory_ },
        { L"Windows.UI.Xaml.Data.CurrentChangingEventArgs", &IID_ICurrentChangingEventArgsFactory_ },
        { L"Windows.UI.Xaml.DataTemplateKey", &IID_IDataTemplateKeyFactory_ },
        { L"Windows.UI.Xaml.ElementFactoryGetArgs", &IID_IElementFactoryGetArgsFactory_ },
        { L"Windows.UI.Xaml.ElementFactoryRecycleArgs", &IID_IElementFactoryRecycleArgsFactory_ },
        { L"Windows.UI.Xaml.Media.Animation.BasicConnectedAnimationConfiguration", &IID_IBasicConnectedAnimationConfigurationFactory_ },
        { L"Windows.UI.Xaml.Media.Animation.DirectConnectedAnimationConfiguration", &IID_IDirectConnectedAnimationConfigurationFactory_ },
        { L"Windows.UI.Xaml.Media.Animation.GravityConnectedAnimationConfiguration", &IID_IGravityConnectedAnimationConfigurationFactory_ },
        { L"Windows.UI.Xaml.Input.ManipulationStartedRoutedEventArgs", &IID_IManipulationStartedRoutedEventArgsFactory_ },
        { L"Windows.UI.Xaml.Controls.ContentPresenter", &IID_IContentPresenterFactory_ },
        { L"Windows.UI.Xaml.Controls.StyleSelector", &IID_IStyleSelectorFactory_ },
        { L"Windows.UI.Xaml.Controls.GroupStyleSelector", &IID_IGroupStyleSelectorFactory_ },
    };
    IInspectable *object;
    HSTRING name;
    void *factory;
    HRESULT hr;
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(classes); i++)
    {
        IInspectable *inner = NULL;
        if (!(factory = get_factory(classes[i].name, classes[i].iid))) continue;
        object = NULL;
        name = NULL;
        hr = ((create_fn)(*(void ***)factory)[6])(factory, NULL, &inner, &object);
        if (object) IInspectable_GetRuntimeClassName(object, &name);
        check(hr == S_OK && object && !wcscmp(WindowsGetStringRawBuffer(name, NULL), classes[i].name), "%ls is made, hr %#lx, %ls",
              classes[i].name, hr, WindowsGetStringRawBuffer(name, NULL));
        WindowsDeleteString(name);
        if (inner) IInspectable_Release(inner);
        if (object) IInspectable_Release(object);
        IUnknown_Release((IUnknown *)factory);
    }
}

static IInspectable *box_string(const WCHAR *text)
{
    IPropertyValueStatics *statics = get_factory(L"Windows.Foundation.PropertyValue", &IID_IPropertyValueStatics);
    IInspectable *value = NULL;
    HSTRING str = hs(text);

    IPropertyValueStatics_CreateString(statics, str, &value);
    WindowsDeleteString(str);
    IPropertyValueStatics_Release(statics);
    return value;
}

/* a boxed string is this one */
static BOOL is_string(IInspectable *object, const WCHAR *text)
{
    IPropertyValue *value;
    HSTRING str = NULL;
    BOOL ret;

    if (!object || FAILED(IInspectable_QueryInterface(object, &IID_IPropertyValue, (void **)&value))) return FALSE;
    IPropertyValue_GetString(value, &str);
    IPropertyValue_Release(value);
    ret = !wcscmp(WindowsGetStringRawBuffer(str, NULL), text);
    WindowsDeleteString(str);
    return ret;
}

static IVector_UIElement *children;   /* of the window's Grid */

static void show(IInspectable *object)
{
    IUIElement *ui;

    IVector_UIElement_Clear(children);
    IInspectable_QueryInterface(object, &IID_IUIElement, (void **)&ui);
    IVector_UIElement_Append(children, ui);
    IUIElement_Release(ui);
    pump(300);
}

static IInspectable *styles[2];
static int select_calls, select_containers;

static HRESULT WINAPI SelectStyleCore(void *iface, IInspectable *item, IInspectable *container, IInspectable **value)
{
    IListViewItem *lvi;

    select_calls++;
    if (container && SUCCEEDED(IInspectable_QueryInterface(container, &IID_IListViewItem, (void **)&lvi)))
    {
        select_containers++;
        IListViewItem_Release(lvi);
    }
    if (is_string(item, L"plain")) { *value = NULL; return S_OK; }
    *value = styles[is_string(item, L"two")];
    IInspectable_AddRef(*value);
    return S_OK;
}
static const void *const style_overrides_vtbl[] = { OVERRIDES_HEAD, SelectStyleCore };

static void append_string(IItemsControl *control, const WCHAR *text)
{
    IVector_IInspectable *vector;
    IInspectable *items = NULL;
    IInspectable *object = box_string(text);

    IItemsControl_get_Items(control, (void *)&items);
    IInspectable_QueryInterface(items, &IID_IVector_IInspectable, (void **)&vector);
    IVector_IInspectable_Append(vector, object);
    IInspectable_Release(object);
    IVector_IInspectable_Release(vector);
    IInspectable_Release(items);
}

static void check_tag(IItemsControl *control, int index, const WCHAR *expected)
{
    IItemContainerMapping *mapping;
    IDependencyObject *container = NULL;
    IFrameworkElement *fe;
    IInspectable *tag = NULL;

    IItemsControl_QueryInterface(control, &IID_IItemContainerMapping, (void **)&mapping);
    IItemContainerMapping_ContainerFromIndex(mapping, index, &container);
    IItemContainerMapping_Release(mapping);
    if (!container) { check(0, "no container %d", index); return; }
    IDependencyObject_QueryInterface(container, &IID_IFrameworkElement, (void **)&fe);
    IFrameworkElement_get_Tag(fe, &tag);
    if (expected) check(is_string(tag, expected), "container %d has the style %ls", index, expected);
    else check(!tag, "container %d has none", index);
    if (tag) IInspectable_Release(tag);
    IFrameworkElement_Release(fe);
    IDependencyObject_Release(container);
}

static void check_style_selector(void)
{
    static struct derived selector;
    IInspectable *object, *list, *style;
    IStyleSelector *iface, *got = NULL;
    IItemsControl *control;
    IStyle *selected = NULL;
    HRESULT hr;

    styles[0] = xaml_load(L"<Style" NS L" TargetType=\"ListViewItem\"><Setter Property=\"Tag\" Value=\"first\"/></Style>", &hr);
    styles[1] = xaml_load(L"<Style" NS L" TargetType=\"ListViewItem\"><Setter Property=\"Tag\" Value=\"second\"/></Style>", &hr);
    if (!(object = derive(&selector, L"Windows.UI.Xaml.Controls.StyleSelector", &IID_IStyleSelectorFactory_, &IID_IStyleSelectorOverrides_, style_overrides_vtbl))) return;
    hr = IInspectable_QueryInterface(object, &IID_IStyleSelector, (void **)&iface);
    check(hr == S_OK, "it is an IStyleSelector, hr %#lx", hr);
    if (hr) return;
    style = box_string(L"two");
    IStyleSelector_SelectStyle(iface, style, NULL, &selected);
    check(select_calls == 1 && (IInspectable *)selected == styles[1], "SelectStyle asks its SelectStyleCore, %d calls", select_calls);
    if (selected) IStyle_Release(selected);
    IInspectable_Release(style);

    list = xaml_load(L"<ListView" NS L"/>", &hr);
    IInspectable_QueryInterface(list, &IID_IItemsControl, (void **)&control);
    append_string(control, L"one");
    append_string(control, L"two");
    append_string(control, L"plain");
    IItemsControl_put_ItemContainerStyleSelector(control, iface);
    IItemsControl_get_ItemContainerStyleSelector(control, &got);
    check(got == iface, "ItemContainerStyleSelector is kept");
    if (got) IStyleSelector_Release(got);
    select_calls = 0;
    show(list);
    check(select_calls >= 3 && select_containers == select_calls, "it is asked for each item with its container, %d calls, %d containers", select_calls, select_containers);
    check_tag(control, 0, L"first");
    check_tag(control, 1, L"second");
    check_tag(control, 2, NULL);
    IInspectable_QueryInterface(styles[0], &IID_IStyle, (void **)&selected);
    select_calls = 0;
    IItemsControl_put_ItemContainerStyle(control, selected);
    pump(300);
    check(!select_calls, "with an ItemContainerStyle it isn't, %d calls", select_calls);
    check_tag(control, 1, L"first");
    IStyle_Release(selected);
    IItemsControl_put_ItemContainerStyleSelector(control, NULL);
    IVector_UIElement_Clear(children);
    IStyleSelector_Release(iface);
    IItemsControl_Release(control);
    IInspectable_Release(list);
}

static IInspectable *group_styles[2];
static int group_calls, group_level = -1;

static HRESULT WINAPI SelectGroupStyleCore(void *iface, IInspectable *group, UINT32 level, IInspectable **value)
{
    *value = group_styles[group_calls++ % 2];
    IInspectable_AddRef(*value);
    group_level = level;
    return S_OK;
}
static const void *const group_overrides_vtbl[] = { OVERRIDES_HEAD, SelectGroupStyleCore };

/* how many TextBlocks of the element's visual tree have the text */
static int count_text(IInspectable *object, const WCHAR *text)
{
    IVisualTreeHelperStatics *helper = get_factory(L"Windows.UI.Xaml.Media.VisualTreeHelper", &IID_IVisualTreeHelperStatics);
    IDependencyObject *dobj, *child;
    ITextBlock *block;
    HSTRING str = NULL;
    int ret = 0, i;
    INT32 count = 0;

    if (SUCCEEDED(IInspectable_QueryInterface(object, &IID_ITextBlock, (void **)&block)))
    {
        ITextBlock_get_Text(block, &str);
        ret = !wcscmp(WindowsGetStringRawBuffer(str, NULL), text);
        WindowsDeleteString(str);
        ITextBlock_Release(block);
    }
    IInspectable_QueryInterface(object, &IID_IDependencyObject, (void **)&dobj);
    IVisualTreeHelperStatics_GetChildrenCount(helper, dobj, &count);
    for (i = 0; i < count; i++)
    {
        child = NULL;
        IVisualTreeHelperStatics_GetChild(helper, dobj, i, &child);
        if (!child) continue;
        ret += count_text((IInspectable *)child, text);
        IDependencyObject_Release(child);
    }
    IDependencyObject_Release(dobj);
    IVisualTreeHelperStatics_Release(helper);
    return ret;
}

static void check_group_style_selector(void)
{
    static struct derived selector;
    IInspectable *object, *outer, *inner[2], *list, *source, *view = NULL;
    IItemsControl *control, *group_control;
    IInspectable *items, *outer_items;
    IVector_IInspectable *vector;
    void *cvs;
    IGroupStyleSelector *iface;
    int one, two, i;
    HRESULT hr;

    group_styles[0] = xaml_load(L"<GroupStyle" NS L"><GroupStyle.HeaderTemplate><DataTemplate><TextBlock Text=\"HEAD1\"/></DataTemplate></GroupStyle.HeaderTemplate></GroupStyle>", &hr);
    group_styles[1] = xaml_load(L"<GroupStyle" NS L"><GroupStyle.HeaderTemplate><DataTemplate><TextBlock Text=\"HEAD2\"/></DataTemplate></GroupStyle.HeaderTemplate></GroupStyle>", &hr);
    check(group_styles[0] && group_styles[1], "GroupStyles from markup, hr %#lx", hr);
    if (!group_styles[0] || !group_styles[1]) return;
    if (!(object = derive(&selector, L"Windows.UI.Xaml.Controls.GroupStyleSelector", &IID_IGroupStyleSelectorFactory_, &IID_IGroupStyleSelectorOverrides_, group_overrides_vtbl))) return;
    hr = IInspectable_QueryInterface(object, &IID_IGroupStyleSelector, (void **)&iface);
    check(hr == S_OK, "it is an IGroupStyleSelector, hr %#lx", hr);
    if (hr) return;

    /* two groups, each the items of an ItemsControl */
    outer = xaml_load(L"<ItemsControl" NS L"/>", &hr);
    IInspectable_QueryInterface(outer, &IID_IItemsControl, (void **)&control);
    IItemsControl_get_Items(control, (void *)&outer_items);
    IInspectable_QueryInterface(outer_items, &IID_IVector_IInspectable, (void **)&vector);
    for (i = 0; i < 2; i++)
    {
        inner[i] = xaml_load(L"<ItemsControl" NS L"/>", &hr);
        IInspectable_QueryInterface(inner[i], &IID_IItemsControl, (void **)&group_control);
        append_string(group_control, L"a");
        append_string(group_control, L"b");
        IItemsControl_get_Items(group_control, (void *)&items);
        IVector_IInspectable_Append(vector, items);
        IInspectable_Release(items);
        IItemsControl_Release(group_control);
    }
    IVector_IInspectable_Release(vector);
    IItemsControl_Release(control);

    source = xaml_load(L"<CollectionViewSource" NS L" IsSourceGrouped=\"True\"/>", &hr);
    IInspectable_QueryInterface(source, &IID_ICollectionViewSource_, &cvs);
    ((HRESULT (WINAPI *)(void *, IInspectable *))(*(void ***)cvs)[7])(cvs, outer_items);    /* put_Source */
    ((HRESULT (WINAPI *)(void *, IInspectable **))(*(void ***)cvs)[8])(cvs, &view);          /* get_View */
    check(view != NULL, "the grouped source has a view");
    if (!view) return;
    list = xaml_load(L"<ListView" NS L"/>", &hr);
    IInspectable_QueryInterface(list, &IID_IItemsControl, (void **)&control);
    IItemsControl_put_GroupStyleSelector(control, iface);
    IItemsControl_put_ItemsSource(control, view);
    show(list);
    one = count_text(list, L"HEAD1");
    two = count_text(list, L"HEAD2");
    check(group_calls >= 2 && !group_level, "it is asked for each group, %d calls, level %d", group_calls, group_level);
    check(one == 1 && two == 1, "each group has the header of its own style, %d and %d", one, two);
    IVector_UIElement_Clear(children);
    IItemsControl_put_ItemsSource(control, NULL);
    IInspectable_Release(view);
    IUnknown_Release((IUnknown *)cvs);
    IInspectable_Release(source);
    IItemsControl_Release(control);
    IInspectable_Release(list);
    IInspectable_Release(outer_items);
    IInspectable_Release(outer);
    IGroupStyleSelector_Release(iface);
}

static struct derived manager;
static int core_calls, core_ok, core_refuse;

static HRESULT WINAPI GoToStateCore(void *iface, IControl *control, IFrameworkElement *root, HSTRING name, IInspectable *group,
                                    IInspectable *state, boolean transitions, boolean *value)
{
    typedef HRESULT (WINAPI *core_fn)(void *, IControl *, IFrameworkElement *, HSTRING, IInspectable *, IInspectable *, boolean, boolean *);
    void *base;
    HRESULT hr;

    core_calls++;
    if (control && root && group && state && !transitions) core_ok++;
    *value = FALSE;
    if (core_refuse) return S_OK;
    if (FAILED(hr = IInspectable_QueryInterface(manager.inner, &IID_IVisualStateManagerOverrides_, &base))) return hr;
    hr = ((core_fn)(*(void ***)base)[6])(base, control, root, name, group, state, transitions, value);
    IUnknown_Release((IUnknown *)base);
    return hr;
}
static const void *const manager_overrides_vtbl[] = { OVERRIDES_HEAD, GoToStateCore };

static void check_state_manager(void)
{
    IVisualStateManagerStatics *statics = get_factory(L"Windows.UI.Xaml.VisualStateManager", &IID_IVisualStateManagerStatics);
    IInspectable *object, *control, *found = NULL;
    IVisualStateManager *iface, *got = NULL;
    IFrameworkElement *fe, *root;
    IUIElement *box;
    IControl *icontrol;
    HSTRING name;
    boolean went;
    double opacity;
    HRESULT hr;

    control = xaml_load(L"<UserControl" NS L"><Grid x:Name=\"root\"><VisualStateManager.VisualStateGroups><VisualStateGroup x:Name=\"G\"><VisualState x:Name=\"A\"/>"
                        L"<VisualState x:Name=\"B\"><VisualState.Setters><Setter Target=\"box.Opacity\" Value=\"0.5\"/></VisualState.Setters></VisualState></VisualStateGroup>"
                        L"</VisualStateManager.VisualStateGroups><Border x:Name=\"box\"/></Grid></UserControl>", &hr);
    if (!control) { check(0, "UserControl with states, hr %#lx", hr); return; }
    if (!(object = derive(&manager, L"Windows.UI.Xaml.VisualStateManager", &IID_IVisualStateManagerFactory_, &IID_IVisualStateManagerOverrides_, manager_overrides_vtbl))) return;
    show(control);
    IInspectable_QueryInterface(control, &IID_IControl, (void **)&icontrol);
    IInspectable_QueryInterface(control, &IID_IFrameworkElement, (void **)&fe);
    name = hs(L"box");
    IFrameworkElement_FindName(fe, name, &found);
    WindowsDeleteString(name);
    IInspectable_QueryInterface(found, &IID_IUIElement, (void **)&box);
    IInspectable_Release(found);
    name = hs(L"root");
    IFrameworkElement_FindName(fe, name, &found);
    WindowsDeleteString(name);
    IInspectable_QueryInterface(found, &IID_IFrameworkElement, (void **)&root);
    IInspectable_Release(found);

    hr = IVisualStateManagerStatics_GetCustomVisualStateManager(statics, root, &got);
    check(hr == S_OK && !got, "no CustomVisualStateManager at first, hr %#lx", hr);
    hr = IInspectable_QueryInterface(object, &IID_IVisualStateManager, (void **)&iface);
    check(hr == S_OK, "it is an IVisualStateManager, hr %#lx", hr);
    if (hr) return;
    hr = IVisualStateManagerStatics_SetCustomVisualStateManager(statics, root, iface);
    IVisualStateManagerStatics_GetCustomVisualStateManager(statics, root, &got);
    check(hr == S_OK && got == iface, "and it is kept, hr %#lx", hr);
    if (got) IVisualStateManager_Release(got);

    name = hs(L"B");
    core_refuse = 1;
    IVisualStateManagerStatics_GoToState(statics, icontrol, name, FALSE, &went);
    IUIElement_get_Opacity(box, &opacity);
    check(core_calls == 1 && core_ok == 1 && !went && opacity == 1, "GoToState goes through its GoToStateCore, %d calls, %d with everything, went %d, %g", core_calls, core_ok, went, opacity);
    core_refuse = 0;
    IVisualStateManagerStatics_GoToState(statics, icontrol, name, FALSE, &went);
    IUIElement_get_Opacity(box, &opacity);
    check(core_calls == 2 && went && opacity == 0.5, "whose base goes there, went %d, %g", went, opacity);
    WindowsDeleteString(name);
    name = hs(L"C");
    IVisualStateManagerStatics_GoToState(statics, icontrol, name, FALSE, &went);
    check(core_calls == 2 && !went, "a state there isn't doesn't reach it, %d calls", core_calls);
    WindowsDeleteString(name);
    IVisualStateManagerStatics_SetCustomVisualStateManager(statics, root, NULL);
    name = hs(L"A");
    IVisualStateManagerStatics_GoToState(statics, icontrol, name, FALSE, &went);
    IUIElement_get_Opacity(box, &opacity);
    check(core_calls == 2 && went && opacity == 1, "without it the control goes there itself, %g", opacity);
    WindowsDeleteString(name);
    IVisualStateManager_Release(iface);
    IUIElement_Release(box);
    IFrameworkElement_Release(root);
    IFrameworkElement_Release(fe);
    IControl_Release(icontrol);
    IVisualStateManagerStatics_Release(statics);
    IVector_UIElement_Clear(children);
    IInspectable_Release(control);
}

/* a class derived from ContentPresenter is an element like it */
static void check_presenter(void)
{
    static struct derived presenter;
    IInspectable *object, *text, *content = NULL;
    IContentPresenter *iface;
    int count;
    HRESULT hr;

    if (!(object = derive(&presenter, L"Windows.UI.Xaml.Controls.ContentPresenter", &IID_IContentPresenterFactory_, NULL, NULL))) return;
    hr = IInspectable_QueryInterface(object, &IID_IContentPresenter, (void **)&iface);
    check(hr == S_OK, "it is an IContentPresenter, hr %#lx", hr);
    if (hr) return;
    text = xaml_load(L"<TextBlock" NS L" Text=\"inside\"/>", &hr);
    IContentPresenter_put_Content(iface, text);
    IContentPresenter_get_Content(iface, &content);
    check(content != NULL, "with its Content");
    if (content) IInspectable_Release(content);
    show(object);
    count = count_text(object, L"inside");
    check(count == 1, "which it shows, %d", count);
    IVector_UIElement_Clear(children);
    IInspectable_Release(text);
    IContentPresenter_Release(iface);
}

/* the methods of ContentControl, ItemsControl and ToggleSwitch that an app's class overrides */
static WCHAR called[256];
static IInspectable *last_old, *last_new;

static HRESULT note(const WCHAR *name, void *old_value, void *new_value)
{
    if (wcslen(called) + wcslen(name) + 2 < ARRAYSIZE(called)) { wcscat(called, name); wcscat(called, L" "); }
    last_old = old_value;
    last_new = new_value;
    return S_OK;
}

static HRESULT WINAPI OnContentChanged(void *iface, void *old_value, void *new_value) { return note(L"content", old_value, new_value); }
static HRESULT WINAPI OnContentTemplateChanged(void *iface, void *old_value, void *new_value) { return note(L"template", old_value, new_value); }
static HRESULT WINAPI OnContentTemplateSelectorChanged(void *iface, void *old_value, void *new_value) { return note(L"selector", old_value, new_value); }
static const void *const content_overrides_vtbl[] = { OVERRIDES_HEAD, OnContentChanged, OnContentTemplateChanged, OnContentTemplateSelectorChanged };

static HRESULT WINAPI items_IsItemItsOwnContainer(void *iface, IInspectable *item, boolean *value) { *value = FALSE; return S_OK; }
static HRESULT WINAPI items_GetContainerForItem(void *iface, IInspectable **value) { *value = NULL; return E_NOTIMPL; }
static HRESULT WINAPI items_ContainerForItem(void *iface, IInspectable *element, IInspectable *item) { return S_OK; }
static HRESULT WINAPI OnItemsChanged(void *iface, IInspectable *args)
{
    IVectorChangedEventArgs *changed;
    CollectionChange change = -1;
    UINT32 index = ~0u;
    WCHAR text[32] = L"items(?)";

    if (args && SUCCEEDED(IInspectable_QueryInterface(args, &IID_IVectorChangedEventArgs, (void **)&changed)))
    {
        IVectorChangedEventArgs_get_CollectionChange(changed, &change);
        IVectorChangedEventArgs_get_Index(changed, &index);
        IVectorChangedEventArgs_Release(changed);
        swprintf(text, ARRAYSIZE(text), L"items(%d,%u)", change, index);
    }
    return note(text, args, NULL);
}
static HRESULT WINAPI OnItemContainerStyleChanged(void *iface, void *old_value, void *new_value) { return note(L"style", old_value, new_value); }
static HRESULT WINAPI OnItemContainerStyleSelectorChanged(void *iface, void *old_value, void *new_value) { return note(L"styleselector", old_value, new_value); }
static HRESULT WINAPI OnItemTemplateChanged(void *iface, void *old_value, void *new_value) { return note(L"template", old_value, new_value); }
static HRESULT WINAPI OnItemTemplateSelectorChanged(void *iface, void *old_value, void *new_value) { return note(L"selector", old_value, new_value); }
static HRESULT WINAPI OnGroupStyleSelectorChanged(void *iface, void *old_value, void *new_value) { return note(L"groupselector", old_value, new_value); }
static const void *const items_overrides_vtbl[] =
{
    OVERRIDES_HEAD, items_IsItemItsOwnContainer, items_GetContainerForItem, items_ContainerForItem, items_ContainerForItem,
    OnItemsChanged, OnItemContainerStyleChanged, OnItemContainerStyleSelectorChanged, OnItemTemplateChanged,
    OnItemTemplateSelectorChanged, OnGroupStyleSelectorChanged,
};

static HRESULT WINAPI content_callback_QueryInterface(IDependencyPropertyChangedCallback *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_IUnknown) && !IsEqualGUID(iid, &IID_IAgileObject) &&
        !IsEqualGUID(iid, &IID_IDependencyPropertyChangedCallback)) return E_NOINTERFACE;
    *out = iface;
    return S_OK;
}
static ULONG WINAPI content_callback_AddRef(IDependencyPropertyChangedCallback *iface) { return 2; }
static ULONG WINAPI content_callback_Release(IDependencyPropertyChangedCallback *iface) { return 1; }
static HRESULT WINAPI content_callback_Invoke(IDependencyPropertyChangedCallback *iface, IDependencyObject *sender, IDependencyProperty *dp)
{
    if (wcslen(called) < 200) wcscat(called, L"callback ");
    return S_OK;
}
static const IDependencyPropertyChangedCallbackVtbl content_callback_vtbl =
    { content_callback_QueryInterface, content_callback_AddRef, content_callback_Release, content_callback_Invoke };
static IDependencyPropertyChangedCallback content_callback = { (IDependencyPropertyChangedCallbackVtbl *)&content_callback_vtbl };

#define expect_calls(expected, what) do { check(!wcscmp(called, expected), "%s: %ls", what, called); called[0] = 0; } while (0)

static void check_content_methods(void)
{
    static struct derived control;
    IInspectable *object, *one, *two, *template;
    IContentControlStatics *statics;
    IDependencyProperty *dp;
    IDependencyObject2 *object2;
    IContentControl *iface;
    IDataTemplate *data;
    INT64 token;
    HRESULT hr;
    void *base;

    object = derive(&control, L"Windows.UI.Xaml.Controls.ContentControl", &IID_IContentControlFactory, &IID_IContentControlOverrides, content_overrides_vtbl);
    if (!object) return;
    check(!called[0], "making it calls none, %ls", called);
    hr = IInspectable_QueryInterface(control.inner, &IID_IContentControlOverrides, &base);
    check(hr == S_OK, "the base has the methods, hr %#lx", hr);
    if (hr == S_OK)
    {
        hr = ((HRESULT (WINAPI *)(void *, void *, void *))(*(void ***)base)[6])(base, NULL, NULL);
        check(hr == S_OK, "the base's OnContentChanged can be called, hr %#lx", hr);
        IUnknown_Release((IUnknown *)base);
    }
    IInspectable_QueryInterface(object, &IID_IContentControl, (void **)&iface);
    statics = get_factory(L"Windows.UI.Xaml.Controls.ContentControl", &IID_IContentControlStatics);
    IContentControlStatics_get_ContentProperty(statics, &dp);
    IContentControlStatics_Release(statics);
    IInspectable_QueryInterface(object, &IID_IDependencyObject2, (void **)&object2);
    IDependencyObject2_RegisterPropertyChangedCallback(object2, dp, &content_callback, &token);
    one = box_string(L"one");
    two = box_string(L"two");
    called[0] = 0;
    IContentControl_put_Content(iface, one);
    check(!last_old && last_new == one, "OnContentChanged has the new content");
    expect_calls(L"content callback ", "Content set");
    IContentControl_put_Content(iface, two);
    check(last_old == one && last_new == two, "OnContentChanged has the old and the new content");
    expect_calls(L"content callback ", "Content changed");
    IContentControl_put_Content(iface, two);
    check(!wcsstr(called, L"content"), "the same Content again calls no method: %ls", called);
    called[0] = 0;
    template = xaml_load(L"<DataTemplate" NS L"><TextBlock/></DataTemplate>", &hr);
    IInspectable_QueryInterface(template, &IID_IDataTemplate, (void **)&data);
    IContentControl_put_ContentTemplate(iface, data);
    check(!last_old && last_new == (IInspectable *)data, "OnContentTemplateChanged has the template");
    expect_calls(L"template ", "ContentTemplate set");
    IContentControl_put_ContentTemplate(iface, NULL);
    check(last_old == (IInspectable *)data && !last_new, "OnContentTemplateChanged has the old template");
    expect_calls(L"template ", "ContentTemplate cleared");
    IDependencyObject2_UnregisterPropertyChangedCallback(object2, dp, token);
    IDependencyObject2_Release(object2);
    IDependencyProperty_Release(dp);
    IDataTemplate_Release(data);
    IInspectable_Release(template);
    IContentControl_Release(iface);
    IInspectable_Release(one);
    IInspectable_Release(two);
}

static void check_items_methods(void)
{
    static struct derived control;
    IVector_IInspectable *vector;
    IInspectable *object, *items, *template;
    IItemsControl *iface;
    IDataTemplate *data;
    HRESULT hr;

    object = derive(&control, L"Windows.UI.Xaml.Controls.ItemsControl", &IID_IItemsControlFactory, &IID_IItemsControlOverrides, items_overrides_vtbl);
    if (!object) return;
    IInspectable_QueryInterface(object, &IID_IItemsControl, (void **)&iface);
    called[0] = 0;
    append_string(iface, L"one");
    expect_calls(L"items(1,0) ", "an item added");
    append_string(iface, L"two");
    expect_calls(L"items(1,1) ", "another");
    IItemsControl_get_Items(iface, (void *)&items);
    IInspectable_QueryInterface(items, &IID_IVector_IInspectable, (void **)&vector);
    IVector_IInspectable_RemoveAt(vector, 0);
    expect_calls(L"items(2,0) ", "an item removed");
    IVector_IInspectable_Clear(vector);
    expect_calls(L"items(0,0) ", "all removed");
    IVector_IInspectable_Release(vector);
    IInspectable_Release(items);
    template = xaml_load(L"<DataTemplate" NS L"><TextBlock/></DataTemplate>", &hr);
    IInspectable_QueryInterface(template, &IID_IDataTemplate, (void **)&data);
    IItemsControl_put_ItemTemplate(iface, data);
    check(!last_old && last_new == (IInspectable *)data, "OnItemTemplateChanged has the template");
    expect_calls(L"template ", "ItemTemplate set");
    IItemsControl_put_ItemTemplate(iface, NULL);
    expect_calls(L"template ", "ItemTemplate cleared");
    IDataTemplate_Release(data);
    IInspectable_Release(template);
    IItemsControl_Release(iface);
}

/* DisplayMemberPath: a property of each item is its text */
static void check_display_member(void)
{
    IInspectable *list, *brush, *items = NULL;
    IVector_IInspectable *vector;
    IItemsControl *control;
    HSTRING path, got = NULL;
    HRESULT hr;

    list = xaml_load(L"<ListView" NS L"/>", &hr);
    IInspectable_QueryInterface(list, &IID_IItemsControl, (void **)&control);
    path = hs(L"Opacity");
    hr = IItemsControl_put_DisplayMemberPath(control, path);
    WindowsDeleteString(path);
    IItemsControl_get_DisplayMemberPath(control, &got);
    check(hr == S_OK && !wcscmp(WindowsGetStringRawBuffer(got, NULL), L"Opacity"), "DisplayMemberPath is kept, hr %#lx, %ls", hr, WindowsGetStringRawBuffer(got, NULL));
    WindowsDeleteString(got);
    IItemsControl_get_Items(control, (void *)&items);
    IInspectable_QueryInterface(items, &IID_IVector_IInspectable, (void **)&vector);
    brush = xaml_load(L"<SolidColorBrush" NS L" Color=\"Red\" Opacity=\"0.5\"/>", &hr);
    IVector_IInspectable_Append(vector, brush);
    IInspectable_Release(brush);
    brush = xaml_load(L"<SolidColorBrush" NS L" Color=\"Red\" Opacity=\"0.25\"/>", &hr);
    IVector_IInspectable_Append(vector, brush);
    IInspectable_Release(brush);
    show(list);
    check(count_text(list, L"0.5") == 1 && count_text(list, L"0.25") == 1, "each item shows its Opacity, %d and %d",
          count_text(list, L"0.5"), count_text(list, L"0.25"));
    IVector_UIElement_Clear(children);
    IVector_IInspectable_Release(vector);
    IInspectable_Release(items);
    IItemsControl_Release(control);
    IInspectable_Release(list);
}

/* FontWeight and CharacterSpacing set on a control reach the text in it */
static void check_fonts(void)
{
    static const WCHAR plain[] = L"<StackPanel" NS L" HorizontalAlignment=\"Left\"><Button x:Name=\"a\"><TextBlock Text=\"wwwwwwwwww\"/></Button></StackPanel>";
    static const WCHAR spaced[] = L"<StackPanel" NS L" HorizontalAlignment=\"Left\"><Button x:Name=\"a\" CharacterSpacing=\"500\"><TextBlock Text=\"wwwwwwwwww\"/></Button></StackPanel>";
    double width[2] = { 0, 0 };
    IInspectable *object;
    IFrameworkElement *fe;
    HRESULT hr;
    int i;

    for (i = 0; i < 2; i++)
    {
        object = xaml_load(i ? spaced : plain, &hr);
        if (!object) { check(0, "loads, hr %#lx", hr); return; }
        show(object);
        IInspectable_QueryInterface(object, &IID_IFrameworkElement, (void **)&fe);
        IFrameworkElement_get_ActualWidth(fe, &width[i]);
        IFrameworkElement_Release(fe);
        IVector_UIElement_Clear(children);
        IInspectable_Release(object);
    }
    /* half the default font size of 14 after each of ten characters */
    check(width[1] - width[0] >= 66 && width[1] - width[0] <= 72, "a Button's CharacterSpacing widens its text by 70, %.1f to %.1f", width[0], width[1]);
}

/* values set in code on objects that markup also makes */
/* what an app's peer is asked for comes from the peer in it, and is counted on the app's object */
static void check_peer(void)
{
    static const GUID IID_IPeerFactory = {0x0db9b8bc,0xb812,0x48e3,{0xaf,0x1f,0xdb,0xc5,0x76,0x00,0xc3,0x25}};
    static const GUID iids[] =
    {
        {0x35aac87a,0x62ee,0x4d3e,{0xa2,0x4c,0x2b,0xc8,0x43,0x2d,0x68,0xb7}},   /* IAutomationPeer */
        {0xd3cfb977,0x0084,0x41d7,{0xa2,0x21,0x28,0x15,0x8d,0x3b,0xc3,0x2c}},   /* IAutomationPeer3 */
        {0xb90ad781,0xbfeb,0x4451,{0xbd,0x47,0x9f,0x3a,0x63,0xeb,0xd2,0x4a}},   /* IFrameworkElementAutomationPeer */
        {0x5c526665,0xf60e,0x4912,{0xaf,0x59,0x5f,0xe0,0x68,0x0f,0x08,0x9d}},   /* IDependencyObject */
    };
    void *factory = get_factory(L"Windows.UI.Xaml.Automation.Peers.FrameworkElementAutomationPeer", &IID_IPeerFactory);
    struct derived app = { derived_vtbl, .ref = 1 };
    IInspectable *owner, *value = NULL;
    IUnknown *iface;
    HRESULT hr;
    UINT i;

    owner = xaml_load(L"<Grid" NS L"/>", &hr);
    if (!factory || !owner) { check(0, "no factory %p or owner %p", factory, owner); return; }
    hr = ((HRESULT (WINAPI *)(void *, IInspectable *, IInspectable *, IInspectable **, IInspectable **))(*(void ***)factory)[6])
         (factory, owner, (IInspectable *)&app, &app.inner, &value);
    check(hr == S_OK && app.inner && value && app.ref == 2, "a peer of an app's class, hr %#lx, %ld references", hr, app.ref);
    if (value) IInspectable_Release(value);
    for (i = 0; app.inner && i < ARRAYSIZE(iids); i++)
    {
        iface = NULL;
        hr = IInspectable_QueryInterface((IInspectable *)&app, &iids[i], (void **)&iface);
        check(hr == S_OK && app.ref == 2, "its interface %u is counted on the app's object, hr %#lx, %ld references", i, hr, app.ref);
        if (iface) IUnknown_Release(iface);
        check(app.ref == 1, "and released from it, %ld references", app.ref);
        app.ref = 1;
    }
    if (app.inner) IInspectable_Release(app.inner);
    IInspectable_Release(owner);
    IUnknown_Release((IUnknown *)factory);
}

static void check_markup_objects(void)
{
    IInspectable *object;
    IGroupStyle *style;
    boolean hides = TRUE;
    IUnknown *trigger;
    IDependencyObject *dobject;
    DOUBLE width = -2;
    HRESULT hr;

    object = xaml_load(L"<GroupStyle" NS L" HidesIfEmpty=\"True\"/>", &hr);
    hr = object ? IInspectable_QueryInterface(object, &IID_IGroupStyle, (void **)&style) : hr;
    check(hr == S_OK, "a GroupStyle is an IGroupStyle, hr %#lx", hr);
    if (hr == S_OK)
    {
        hides = FALSE;
        IGroupStyle_get_HidesIfEmpty(style, &hides);
        check(hides, "it hides empty groups as its markup says");
        IGroupStyle_put_HidesIfEmpty(style, FALSE);
        IGroupStyle_get_HidesIfEmpty(style, &hides);
        check(!hides, "and no more when code says so");
        IGroupStyle_Release(style);
    }
    if (object) IInspectable_Release(object);

    object = xaml_load(L"<AdaptiveTrigger" NS L" MinWindowWidth=\"640\"/>", &hr);
    hr = object ? IInspectable_QueryInterface(object, &IID_IAdaptiveTrigger_, (void **)&trigger) : hr;
    check(hr == S_OK, "an AdaptiveTrigger is an IAdaptiveTrigger, hr %#lx", hr);
    if (hr == S_OK)
    {
        ((HRESULT (WINAPI *)(void *, DOUBLE *))(*(void ***)trigger)[6])(trigger, &width);
        check(width == 640, "MinWindowWidth from markup, %f", width);
        ((HRESULT (WINAPI *)(void *, DOUBLE))(*(void ***)trigger)[7])(trigger, 0);
        width = -2;
        ((HRESULT (WINAPI *)(void *, DOUBLE *))(*(void ***)trigger)[6])(trigger, &width);
        check(width == 0, "MinWindowWidth set to 0, %f", width);
        hr = IUnknown_QueryInterface(trigger, &IID_IDependencyObject, (void **)&dobject);
        check(hr == S_OK, "it is a DependencyObject, hr %#lx", hr);
        if (hr == S_OK) IDependencyObject_Release(dobject);
        IUnknown_Release(trigger);
    }
    if (object) IInspectable_Release(object);
}

static void CALLBACK verify(HWND window, UINT msg, UINT_PTR id, DWORD time)
{
    IApplicationStatics *statics;
    IApplication *app;

    KillTimer(NULL, id);
    check_classes();
    check_content_methods();
    check_items_methods();
    check_markup_objects();
    check_fonts();
    check_peer();
    check_display_member();
    check_style_selector();
    check_group_style_selector();
    check_state_manager();
    check_presenter();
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
static HRESULT WINAPI app_GetRuntimeClassName(IApplicationOverrides *iface, HSTRING *name) { *name = hs(L"XamlClasses.App"); return S_OK; }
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
