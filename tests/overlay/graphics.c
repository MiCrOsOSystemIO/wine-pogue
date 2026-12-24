/*
 * A window that each graphics interface draws in, with the times its frames take: for the title bars and the in-game menu
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 3 of the License, or (at your option) any later version.
 *
 * An attribution must be kept, under section 7(b) of the GNU General
 * Public License 3 (see NOTICE in wine-pogue): "Based on wine-pogue by
 * Geoff Woollams, https://github.com/geoffwoollams/wine-pogue"
 */

/* graphics.exe API [window|borderless|exclusive] [FRAMES] [WIDTH HEIGHT]
 * API: gdi, ddraw7, d3d8, d3d9, d3d10, d3d11, d3d11flip, d3d12, opengl, vulkan
 * Draws changing colours without waiting for the screen, FRAMES frames (0: until it is closed), then says how long they
 * took: the mean, the median and the mean of the slowest hundredth, in microseconds.
 * link: -lgdi32 -lopengl32 -luuid -ldxguid */

#define COBJMACROS
#define INITGUID
#define WIDL_EXPLICIT_AGGREGATE_RETURNS
#define _WIN32_WINNT 0x0a00
#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_WIN32_KHR
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <ddraw.h>
#include <d3d10.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <GL/gl.h>
#include "wine/vulkan.h"

static HWND window;
static int width = 1280, height = 720, frame;
static BOOL exclusive, closed;

#define CHECK(what) do { HRESULT hr_ = (what); if (FAILED(hr_)) { printf( "failed: %s: %08lx\n", #what, (long)hr_ ); exit( 1 ); } } while (0)
#define CHECKVK(what) do { VkResult r_ = (what); if (r_ < 0) { printf( "failed: %s: %d\n", #what, (int)r_ ); exit( 1 ); } } while (0)

static void color( float *rgba )
{
    rgba[0] = 0.5f + 0.4f * sinf( frame * 0.01f );
    rgba[1] = 0.5f + 0.4f * sinf( frame * 0.013f + 2 );
    rgba[2] = 0.5f + 0.4f * sinf( frame * 0.017f + 4 );
    rgba[3] = 1.0f;
}

static DWORD color_rgb(void)
{
    float c[4];

    color( c );
    return RGB( c[2] * 255, c[1] * 255, c[0] * 255 );   /* as 0x00rrggbb */
}

static void *get( const char *dll, const char *name )
{
    void *proc = (void *)GetProcAddress( LoadLibraryA( dll ), name );

    if (!proc) { printf( "failed: no %s in %s\n", name, dll ); exit( 1 ); }
    return proc;
}

static void draw_gdi(void)
{
    HDC hdc = GetDC( window );
    HBRUSH brush = CreateSolidBrush( color_rgb() );
    RECT rect = { 0, 0, width, height };

    FillRect( hdc, &rect, brush );
    DeleteObject( brush );
    ReleaseDC( window, hdc );
}

/* ---- DirectDraw 7 ---- */
static IDirectDraw7 *ddraw;
static IDirectDrawSurface7 *primary, *back;

static void init_ddraw7(void)
{
    HRESULT (WINAPI *create)( GUID *, void **, REFIID, IUnknown * ) = get( "ddraw.dll", "DirectDrawCreateEx" );
    DDSURFACEDESC2 desc = { sizeof(desc) };

    CHECK( create( NULL, (void **)&ddraw, &IID_IDirectDraw7, NULL ) );
    CHECK( IDirectDraw7_SetCooperativeLevel( ddraw, window, exclusive ? DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN : DDSCL_NORMAL ) );
    if (exclusive) CHECK( IDirectDraw7_SetDisplayMode( ddraw, width, height, 32, 0, 0 ) );
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    CHECK( IDirectDraw7_CreateSurface( ddraw, &desc, &primary, NULL ) );
    if (!exclusive)
    {
        IDirectDrawClipper *clipper;

        CHECK( IDirectDraw7_CreateClipper( ddraw, 0, &clipper, NULL ) );
        CHECK( IDirectDrawClipper_SetHWnd( clipper, 0, window ) );
        CHECK( IDirectDrawSurface7_SetClipper( primary, clipper ) );
    }
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    desc.dwWidth = width;
    desc.dwHeight = height;
    CHECK( IDirectDraw7_CreateSurface( ddraw, &desc, &back, NULL ) );
}

static void draw_ddraw7(void)
{
    DDBLTFX fx = { sizeof(fx) };
    RECT rect = { 0, 0, width, height };

    fx.dwFillColor = color_rgb();
    IDirectDrawSurface7_Blt( back, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx );
    MapWindowPoints( window, 0, (POINT *)&rect, 2 );
    if (IDirectDrawSurface7_Blt( primary, &rect, back, NULL, DDBLT_WAIT, NULL ) == DDERR_SURFACELOST)
        IDirectDraw7_RestoreAllSurfaces( ddraw );
}

/* ---- Direct3D 8 and 9: their headers don't go with the later ones ---- */
extern void init_d3d8( HWND hwnd, int width, int height, BOOL exclusive );
extern void draw_d3d8( DWORD color );
static void start_d3d8(void) { init_d3d8( window, width, height, exclusive ); }
static void frame_d3d8(void) { draw_d3d8( color_rgb() ); }

extern void init_d3d9( HWND hwnd, int width, int height, BOOL exclusive );
extern void draw_d3d9( DWORD color );
static void start_d3d9(void) { init_d3d9( window, width, height, exclusive ); }
static void frame_d3d9(void) { draw_d3d9( color_rgb() ); }

/* ---- Direct3D 10 and 11 ---- */
static IDXGISwapChain *swapchain;
static ID3D10Device *device10;
static ID3D10RenderTargetView *view10;
static ID3D11Device *device11;
static ID3D11DeviceContext *context11;

static DXGI_SWAP_CHAIN_DESC swapchain_desc( BOOL flip )
{
    DXGI_SWAP_CHAIN_DESC desc = { { width, height, { 0, 0 }, DXGI_FORMAT_R8G8B8A8_UNORM }, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT,
                                  flip ? 2 : 1, window, TRUE, flip ? DXGI_SWAP_EFFECT_FLIP_DISCARD : DXGI_SWAP_EFFECT_DISCARD, 0 };
    if (flip) desc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    return desc;
}

static void init_d3d10(void)
{
    HRESULT (WINAPI *create)( IDXGIAdapter *, D3D10_DRIVER_TYPE, HMODULE, UINT, UINT, DXGI_SWAP_CHAIN_DESC *, IDXGISwapChain **,
                              ID3D10Device ** ) = get( "d3d10.dll", "D3D10CreateDeviceAndSwapChain" );
    DXGI_SWAP_CHAIN_DESC desc = swapchain_desc( FALSE );
    ID3D10Texture2D *buffer;

    CHECK( create( NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_SDK_VERSION, &desc, &swapchain, &device10 ) );
    if (exclusive) CHECK( IDXGISwapChain_SetFullscreenState( swapchain, TRUE, NULL ) );
    CHECK( IDXGISwapChain_GetBuffer( swapchain, 0, &IID_ID3D10Texture2D, (void **)&buffer ) );
    CHECK( ID3D10Device_CreateRenderTargetView( device10, (ID3D10Resource *)buffer, NULL, &view10 ) );
}

static void draw_d3d10(void)
{
    float c[4];

    color( c );
    ID3D10Device_ClearRenderTargetView( device10, view10, c );
    IDXGISwapChain_Present( swapchain, 0, 0 );
}

static BOOL flip_model;

static void init_d3d11(void)
{
    HRESULT (WINAPI *create)( IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL *, UINT, UINT,
                              const DXGI_SWAP_CHAIN_DESC *, IDXGISwapChain **, ID3D11Device **, D3D_FEATURE_LEVEL *,
                              ID3D11DeviceContext ** ) = get( "d3d11.dll", "D3D11CreateDeviceAndSwapChain" );
    DXGI_SWAP_CHAIN_DESC desc = swapchain_desc( flip_model );

    CHECK( create( NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &desc, &swapchain, &device11, NULL, &context11 ) );
    if (exclusive) CHECK( IDXGISwapChain_SetFullscreenState( swapchain, TRUE, NULL ) );
}

static void init_d3d11flip(void)
{
    flip_model = TRUE;
    init_d3d11();
}

static void draw_d3d11(void)
{
    ID3D11RenderTargetView *view;
    ID3D11Texture2D *buffer;
    float c[4];

    color( c );
    if (FAILED( IDXGISwapChain_GetBuffer( swapchain, 0, &IID_ID3D11Texture2D, (void **)&buffer ) )) return;
    ID3D11Device_CreateRenderTargetView( device11, (ID3D11Resource *)buffer, NULL, &view );
    ID3D11DeviceContext_ClearRenderTargetView( context11, view, c );
    ID3D11RenderTargetView_Release( view );
    ID3D11Texture2D_Release( buffer );
    IDXGISwapChain_Present( swapchain, 0, flip_model && !exclusive ? DXGI_PRESENT_ALLOW_TEARING : 0 );
}

/* ---- Direct3D 12 ---- */
#define BUFFERS 3
static ID3D12Device *device12;
static ID3D12CommandQueue *queue12;
static ID3D12CommandAllocator *allocators[BUFFERS];
static ID3D12GraphicsCommandList *list12;
static ID3D12Resource *buffers12[BUFFERS];
static D3D12_CPU_DESCRIPTOR_HANDLE views12[BUFFERS];
static ID3D12Fence *fence12;
static UINT64 fence_values[BUFFERS], fence_value;
static HANDLE fence_event;
static IDXGISwapChain3 *swapchain3;

static void init_d3d12(void)
{
    PFN_D3D12_CREATE_DEVICE create = get( "d3d12.dll", "D3D12CreateDevice" );
    HRESULT (WINAPI *create_factory)( UINT, REFIID, void ** ) = get( "dxgi.dll", "CreateDXGIFactory2" );
    DXGI_SWAP_CHAIN_DESC1 desc = { width, height, DXGI_FORMAT_R8G8B8A8_UNORM, FALSE, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT, BUFFERS,
                                   DXGI_SCALING_STRETCH, DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_ALPHA_MODE_UNSPECIFIED,
                                   DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING };
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, BUFFERS };
    D3D12_COMMAND_QUEUE_DESC queue_desc = { D3D12_COMMAND_LIST_TYPE_DIRECT };
    D3D12_CPU_DESCRIPTOR_HANDLE handle;
    IDXGISwapChain1 *swapchain1;
    ID3D12DescriptorHeap *heap;
    IDXGIFactory4 *factory;
    UINT step;
    int i;

    CHECK( create( NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&device12 ) );
    CHECK( ID3D12Device_CreateCommandQueue( device12, &queue_desc, &IID_ID3D12CommandQueue, (void **)&queue12 ) );
    CHECK( create_factory( 0, &IID_IDXGIFactory4, (void **)&factory ) );
    CHECK( IDXGIFactory4_CreateSwapChainForHwnd( factory, (IUnknown *)queue12, window, &desc, NULL, NULL, &swapchain1 ) );
    CHECK( IDXGISwapChain1_QueryInterface( swapchain1, &IID_IDXGISwapChain3, (void **)&swapchain3 ) );
    if (exclusive) CHECK( IDXGISwapChain3_SetFullscreenState( swapchain3, TRUE, NULL ) );
    if (exclusive) CHECK( IDXGISwapChain3_ResizeBuffers( swapchain3, BUFFERS, width, height, DXGI_FORMAT_UNKNOWN, desc.Flags ) );
    CHECK( ID3D12Device_CreateDescriptorHeap( device12, &heap_desc, &IID_ID3D12DescriptorHeap, (void **)&heap ) );
    heap->lpVtbl->GetCPUDescriptorHandleForHeapStart( heap, &handle );
    step = ID3D12Device_GetDescriptorHandleIncrementSize( device12, D3D12_DESCRIPTOR_HEAP_TYPE_RTV );
    for (i = 0; i < BUFFERS; i++)
    {
        CHECK( IDXGISwapChain3_GetBuffer( swapchain3, i, &IID_ID3D12Resource, (void **)&buffers12[i] ) );
        views12[i].ptr = handle.ptr + i * step;
        ID3D12Device_CreateRenderTargetView( device12, buffers12[i], NULL, views12[i] );
        CHECK( ID3D12Device_CreateCommandAllocator( device12, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator,
                                                    (void **)&allocators[i] ) );
    }
    CHECK( ID3D12Device_CreateCommandList( device12, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators[0], NULL,
                                           &IID_ID3D12GraphicsCommandList, (void **)&list12 ) );
    CHECK( ID3D12GraphicsCommandList_Close( list12 ) );
    CHECK( ID3D12Device_CreateFence( device12, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&fence12 ) );
    fence_event = CreateEventA( NULL, FALSE, FALSE, NULL );
}

static void draw_d3d12(void)
{
    UINT i = IDXGISwapChain3_GetCurrentBackBufferIndex( swapchain3 );
    D3D12_RESOURCE_BARRIER barrier = { D3D12_RESOURCE_BARRIER_TYPE_TRANSITION };
    float c[4];

    color( c );
    if (ID3D12Fence_GetCompletedValue( fence12 ) < fence_values[i])
    {
        ID3D12Fence_SetEventOnCompletion( fence12, fence_values[i], fence_event );
        WaitForSingleObject( fence_event, INFINITE );
    }
    ID3D12CommandAllocator_Reset( allocators[i] );
    ID3D12GraphicsCommandList_Reset( list12, allocators[i], NULL );
    barrier.Transition.pResource = buffers12[i];
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    ID3D12GraphicsCommandList_ResourceBarrier( list12, 1, &barrier );
    ID3D12GraphicsCommandList_ClearRenderTargetView( list12, views12[i], c, 0, NULL );
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    ID3D12GraphicsCommandList_ResourceBarrier( list12, 1, &barrier );
    ID3D12GraphicsCommandList_Close( list12 );
    ID3D12CommandQueue_ExecuteCommandLists( queue12, 1, (ID3D12CommandList **)&list12 );
    IDXGISwapChain3_Present( swapchain3, 0, exclusive ? 0 : DXGI_PRESENT_ALLOW_TEARING );
    fence_values[i] = ++fence_value;
    ID3D12CommandQueue_Signal( queue12, fence12, fence_value );
}

/* ---- OpenGL ---- */
static HDC gl_dc;

static void init_opengl(void)
{
    PIXELFORMATDESCRIPTOR pfd = { sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32 };
    BOOL (WINAPI *swap_interval)( int );

    gl_dc = GetDC( window );
    SetPixelFormat( gl_dc, ChoosePixelFormat( gl_dc, &pfd ), &pfd );
    if (!wglMakeCurrent( gl_dc, wglCreateContext( gl_dc ) )) { printf( "failed: no OpenGL\n" ); exit( 1 ); }
    if ((swap_interval = (void *)wglGetProcAddress( "wglSwapIntervalEXT" ))) swap_interval( 0 );
    printf( "on %s\n", (const char *)glGetString( GL_RENDERER ) );
}

static void draw_opengl(void)
{
    float c[4];

    color( c );
    glClearColor( c[0], c[1], c[2], c[3] );
    glClear( GL_COLOR_BUFFER_BIT );
    SwapBuffers( gl_dc );
}

/* ---- Vulkan ---- */
static PFN_vkGetInstanceProcAddr get_vk;
static VkInstance vk;
static VkDevice vk_device;
static VkQueue vk_queue;
static VkSwapchainKHR vk_swapchain;
static VkCommandBuffer vk_commands[8];
static VkImage vk_images[8];
static VkSemaphore vk_acquired[8], vk_drawn[8];
static VkFence vk_fences[8];
static UINT vk_count = 8;
#define VK(name) static PFN_##name p_##name
VK(vkAcquireNextImageKHR); VK(vkQueuePresentKHR); VK(vkQueueSubmit); VK(vkBeginCommandBuffer); VK(vkEndCommandBuffer);
VK(vkCmdClearColorImage); VK(vkCmdPipelineBarrier); VK(vkWaitForFences); VK(vkResetFences);
#define LOAD(name) p_##name = (void *)get_vk( vk, #name )
#define CALL(name) ((PFN_##name)get_vk( vk, #name ))

static void init_vulkan(void)
{
    static const char *instance_extensions[] = { "VK_KHR_surface", "VK_KHR_win32_surface" };
    static const char *device_extensions[] = { "VK_KHR_swapchain" };
    VkInstanceCreateInfo instance_info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    VkWin32SurfaceCreateInfoKHR surface_info = { VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR };
    VkDeviceQueueCreateInfo queue_info = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    VkDeviceCreateInfo device_info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    VkSwapchainCreateInfoKHR chain_info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    VkCommandPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    VkCommandBufferAllocateInfo alloc_info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    VkSemaphoreCreateInfo semaphore_info = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkFenceCreateInfo fence_info = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, VK_FENCE_CREATE_SIGNALED_BIT };
    VkPresentModeKHR modes[8];
    VkPhysicalDeviceProperties properties;
    VkSurfaceCapabilitiesKHR caps;
    VkPhysicalDevice gpus[8];
    VkSurfaceFormatKHR formats[32];
    VkCommandPool pool;
    VkSurfaceKHR surface;
    float priority = 1.0f;
    UINT i, count = 8;

    get_vk = get( "vulkan-1.dll", "vkGetInstanceProcAddr" );
    instance_info.enabledExtensionCount = 2;
    instance_info.ppEnabledExtensionNames = instance_extensions;
    CHECKVK( ((PFN_vkCreateInstance)get_vk( NULL, "vkCreateInstance" ))( &instance_info, NULL, &vk ) );
    CHECKVK( CALL(vkEnumeratePhysicalDevices)( vk, &count, gpus ) );
    CALL(vkGetPhysicalDeviceProperties)( gpus[0], &properties );
    printf( "on %s\n", properties.deviceName );
    surface_info.hinstance = GetModuleHandleA( NULL );
    surface_info.hwnd = window;
    CHECKVK( CALL(vkCreateWin32SurfaceKHR)( vk, &surface_info, NULL, &surface ) );
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = &priority;
    device_info.queueCreateInfoCount = 1;
    device_info.pQueueCreateInfos = &queue_info;
    device_info.enabledExtensionCount = 1;
    device_info.ppEnabledExtensionNames = device_extensions;
    CHECKVK( CALL(vkCreateDevice)( gpus[0], &device_info, NULL, &vk_device ) );
    CALL(vkGetDeviceQueue)( vk_device, 0, 0, &vk_queue );
    CHECKVK( CALL(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)( gpus[0], surface, &caps ) );
    count = 32;
    CALL(vkGetPhysicalDeviceSurfaceFormatsKHR)( gpus[0], surface, &count, formats );
    count = 8;
    CALL(vkGetPhysicalDeviceSurfacePresentModesKHR)( gpus[0], surface, &count, modes );
    chain_info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    for (i = 0; i < count; i++) if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) chain_info.presentMode = modes[i];
    chain_info.surface = surface;
    chain_info.minImageCount = max( caps.minImageCount, 3 );
    chain_info.imageFormat = formats[0].format;
    chain_info.imageColorSpace = formats[0].colorSpace;
    chain_info.imageExtent = caps.currentExtent;
    chain_info.imageArrayLayers = 1;
    chain_info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    chain_info.preTransform = caps.currentTransform;
    chain_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    chain_info.clipped = TRUE;
    CHECKVK( CALL(vkCreateSwapchainKHR)( vk_device, &chain_info, NULL, &vk_swapchain ) );
    CHECKVK( CALL(vkGetSwapchainImagesKHR)( vk_device, vk_swapchain, &vk_count, vk_images ) );
    pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    CHECKVK( CALL(vkCreateCommandPool)( vk_device, &pool_info, NULL, &pool ) );
    alloc_info.commandPool = pool;
    alloc_info.commandBufferCount = vk_count;
    CHECKVK( CALL(vkAllocateCommandBuffers)( vk_device, &alloc_info, vk_commands ) );
    for (i = 0; i < vk_count; i++)
    {
        CALL(vkCreateSemaphore)( vk_device, &semaphore_info, NULL, &vk_acquired[i] );
        CALL(vkCreateSemaphore)( vk_device, &semaphore_info, NULL, &vk_drawn[i] );
        CALL(vkCreateFence)( vk_device, &fence_info, NULL, &vk_fences[i] );
    }
    LOAD(vkAcquireNextImageKHR); LOAD(vkQueuePresentKHR); LOAD(vkQueueSubmit); LOAD(vkBeginCommandBuffer);
    LOAD(vkEndCommandBuffer); LOAD(vkCmdClearColorImage); LOAD(vkCmdPipelineBarrier); LOAD(vkWaitForFences); LOAD(vkResetFences);
}

static void draw_vulkan(void)
{
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkImageMemoryBarrier barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkPresentInfoKHR present = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    UINT slot = frame % vk_count, image;
    VkClearColorValue value;
    VkResult ret;

    color( value.float32 );
    p_vkWaitForFences( vk_device, 1, &vk_fences[slot], TRUE, ~0ull );
    ret = p_vkAcquireNextImageKHR( vk_device, vk_swapchain, ~0ull, vk_acquired[slot], VK_NULL_HANDLE, &image );
    if (ret < 0) { printf( "failed: acquire %d\n", (int)ret ); exit( 1 ); }
    p_vkResetFences( vk_device, 1, &vk_fences[slot] );
    p_vkBeginCommandBuffer( vk_commands[slot], &begin );
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.image = vk_images[image];
    barrier.subresourceRange = range;
    p_vkCmdPipelineBarrier( vk_commands[slot], stage, stage, 0, 0, NULL, 0, NULL, 1, &barrier );
    p_vkCmdClearColorImage( vk_commands[slot], vk_images[image], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &range );
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = 0;
    p_vkCmdPipelineBarrier( vk_commands[slot], stage, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &barrier );
    p_vkEndCommandBuffer( vk_commands[slot] );
    submit.waitSemaphoreCount = submit.signalSemaphoreCount = submit.commandBufferCount = 1;
    submit.pWaitSemaphores = &vk_acquired[slot];
    submit.pWaitDstStageMask = &stage;
    submit.pCommandBuffers = &vk_commands[slot];
    submit.pSignalSemaphores = &vk_drawn[image];
    p_vkQueueSubmit( vk_queue, 1, &submit, vk_fences[slot] );
    present.waitSemaphoreCount = present.swapchainCount = 1;
    present.pWaitSemaphores = &vk_drawn[image];
    present.pSwapchains = &vk_swapchain;
    present.pImageIndices = &image;
    p_vkQueuePresentKHR( vk_queue, &present );
}

static void init_none(void) {}

static const struct { const char *name; void (*init)(void); void (*draw)(void); } apis[] =
{
    { "gdi", init_none, draw_gdi }, { "ddraw7", init_ddraw7, draw_ddraw7 }, { "d3d8", start_d3d8, frame_d3d8 },
    { "d3d9", start_d3d9, frame_d3d9 }, { "d3d10", init_d3d10, draw_d3d10 }, { "d3d11", init_d3d11, draw_d3d11 },
    { "d3d11flip", init_d3d11flip, draw_d3d11 }, { "d3d12", init_d3d12, draw_d3d12 }, { "opengl", init_opengl, draw_opengl },
    { "vulkan", init_vulkan, draw_vulkan },
};

static LRESULT CALLBACK proc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    switch (msg)
    {
    case WM_CLOSE:
        printf( "closed after %d frames\n", frame );
        closed = TRUE;
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lparam) != HTCLIENT) break;
        SetCursor( LoadCursorA( NULL, (const char *)IDC_CROSS ) );
        return TRUE;
    case WM_ERASEBKGND:
        return 1;
    }
    return DefWindowProcA( hwnd, msg, wparam, lparam );
}

static int compare( const void *a, const void *b )
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

int main( int argc, char *argv[] )
{
    const char *api = argc > 1 ? argv[1] : "d3d11", *mode = argc > 2 ? argv[2] : "window";
    int frames = argc > 3 ? atoi( argv[3] ) : 0, i, warm = 300, count;
    BOOL borderless = !strcmp( mode, "borderless" );
    LARGE_INTEGER frequency, last, now;
    float *times = NULL;
    double sum = 0, slow = 0;
    WNDCLASSA wc = { 0 };
    RECT rect;
    MSG msg;

    setvbuf( stdout, NULL, _IONBF, 0 );
    exclusive = !strcmp( mode, "exclusive" );
    if (argc > 5)
    {
        width = atoi( argv[4] );
        height = atoi( argv[5] );
    }
    for (i = 0; i < ARRAYSIZE(apis); i++) if (!strcmp( apis[i].name, api )) break;
    if (i == ARRAYSIZE(apis)) { printf( "failed: no %s\n", api ); return 1; }
    SetProcessDPIAware();
    if (borderless)
    {
        width = GetSystemMetrics( SM_CXSCREEN );
        height = GetSystemMetrics( SM_CYSCREEN );
    }
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleA( NULL );
    wc.lpszClassName = "graphics";
    wc.hIcon = LoadIconA( NULL, (const char *)IDI_APPLICATION );
    RegisterClassA( &wc );
    SetRect( &rect, 0, 0, width, height );
    if (!borderless) AdjustWindowRect( &rect, WS_OVERLAPPEDWINDOW, FALSE );
    window = CreateWindowA( "graphics", api, borderless ? WS_POPUP : WS_OVERLAPPEDWINDOW, borderless ? 0 : 40, borderless ? 0 : 40,
                            rect.right - rect.left, rect.bottom - rect.top, NULL, NULL, wc.hInstance, NULL );
    ShowWindow( window, SW_SHOW );
    SetForegroundWindow( window );
    for (count = 0; count < 20; count++)
    {
        while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg );
        Sleep( 10 );
    }
    apis[i].init();
    if (frames) times = calloc( frames, sizeof(*times) );
    GetClientRect( window, &rect );
    printf( "%s %s: client area %ldx%ld\n", api, mode, rect.right, rect.bottom );
    QueryPerformanceFrequency( &frequency );
    QueryPerformanceCounter( &last );
    while (!closed && (!frames || frame < frames + warm))
    {
        while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE ))
        {
            TranslateMessage( &msg );
            DispatchMessageA( &msg );
        }
        apis[i].draw();
        QueryPerformanceCounter( &now );
        if (times && frame >= warm) times[frame - warm] = (now.QuadPart - last.QuadPart) * 1e6 / frequency.QuadPart;
        last = now;
        frame++;
        if (!frames) Sleep( 5 );
    }
    if (times && !closed)
    {
        qsort( times, frames, sizeof(*times), compare );
        for (i = 0; i < frames; i++) sum += times[i];
        for (i = frames - max( frames / 100, 1 ); i < frames; i++) slow += times[i];
        printf( "frames %d mean %.1f median %.1f slowest %.1f\n", frames, sum / frames, times[frames / 2], slow / max( frames / 100, 1 ) );
    }
    if (exclusive && swapchain) IDXGISwapChain_SetFullscreenState( swapchain, FALSE, NULL );
    if (exclusive && swapchain3) IDXGISwapChain3_SetFullscreenState( swapchain3, FALSE, NULL );
    return 0;
}
