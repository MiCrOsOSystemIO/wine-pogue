/* Links shaders from libraries made by hand: a good one, and ones whose lengths and numbers lead out of their data. */
#define COBJMACROS
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <d3dcommon.h>

/* the linker's interfaces, by hand: mingw's headers have none */
typedef struct { void **vtbl; } ID3D11Module, ID3D11ModuleInstance, ID3D11Linker, ID3D11FunctionLinkingGraph, ID3D11LinkingNode;
struct parameter { const char *name, *semantic; int type, class; UINT rows, columns; int interpolation, flags; UINT reg[4]; };
#define METHOD(object, index, ...) ((HRESULT (WINAPI *)(void *, ##__VA_ARGS__))(object)->vtbl[index])
#define RELEASE(object) METHOD(object, 2)(object)
#define ID3D11Module_CreateInstance(o, ns, out) METHOD(o, 3, const char *, void *)(o, ns, out)
#define ID3D11Linker_Link(o, a, b, c, d, e, f) METHOD(o, 3, void *, const char *, const char *, UINT, void *, void *)(o, a, b, c, d, e, f)
#define ID3D11Linker_UseLibrary(o, a) METHOD(o, 4, void *)(o, a)
#define ID3D11FunctionLinkingGraph_CreateModuleInstance(o, a, b) METHOD(o, 3, void *, void *)(o, a, b)
#define ID3D11FunctionLinkingGraph_SetInputSignature(o, a, b, c) METHOD(o, 4, const void *, UINT, void *)(o, a, b, c)
#define ID3D11FunctionLinkingGraph_SetOutputSignature(o, a, b, c) METHOD(o, 5, const void *, UINT, void *)(o, a, b, c)
#define ID3D11FunctionLinkingGraph_CallFunction(o, a, b, c, d) METHOD(o, 6, const char *, void *, const char *, void *)(o, a, b, c, d)
#define ID3D11FunctionLinkingGraph_PassValue(o, a, b, c, d) METHOD(o, 7, void *, int, void *, int)(o, a, b, c, d)

#define TAG(a, b, c, d) ((a) | (b) << 8 | (c) << 16 | (UINT)(d) << 24)
#define MASK(type) (2 | 0xf << 4 | (type) << 12 | 1 << 20)
#define SWIZZLE(type) (2 | 1 << 2 | 0xe4 << 4 | (type) << 12 | 1 << 20)
enum { REG_TEMP, REG_INPUT, REG_OUTPUT };

static HRESULT (WINAPI *load_module)(const void *, SIZE_T, ID3D11Module **);
static HRESULT (WINAPI *create_linker)(ID3D11Linker **);
static HRESULT (WINAPI *create_graph)(UINT, ID3D11FunctionLinkingGraph **);
static int failed;

#define ok(cond, ...) do { BOOL c_ = !!(cond); failed += !c_; printf(c_ ? "  ok   " : "  FAIL "); printf(__VA_ARGS__); puts(""); } while (0)

/* a DXBC container; returns its size */
static UINT dxbc(UINT *out, UINT n, const UINT *tags, void *const *data, const UINT *sizes)
{
    UINT i, pos = 32 + 4 * n;
    memset(out, 0, pos);
    out[0] = TAG('D', 'X', 'B', 'C');
    out[5] = 1;
    out[7] = n;
    for (i = 0; i < n; i++)
    {
        out[8 + i] = pos;
        out[pos / 4] = tags[i];
        out[pos / 4 + 1] = sizes[i];
        memcpy((char *)out + pos + 8, data[i], sizes[i]);
        pos += 8 + sizes[i];
    }
    return out[6] = pos;
}

struct change { UINT in_component, names, name_offset; };

/* a library with float4 f(float4 a), whose code this is; the last page is followed by one that can't be read */
static HRESULT library(const UINT *code, UINT count, struct change change, ID3D11Module **module)
{
    UINT function[512], lib[1024], lfs0[2 + 24 + 2], libh[8] = {0}, shdr[256], sizes[2], size;
    const UINT tags[2] = {TAG('L','F','S','0'), TAG('S','H','D','R')}, outer[2] = {TAG('L','I','B','H'), TAG('L','I','B','F')};
    void *data[2];
    HRESULT hr;
    char *pages;

    memset(lfs0, 0, sizeof(lfs0));
    lfs0[0] = 2;
    /* name, semantic, type float, class vector, rows, columns, interpolation, flags, in register and component, out ... */
    lfs0[2] = 26 * 4; lfs0[4] = 3; lfs0[5] = 1; lfs0[6] = 1; lfs0[7] = 4; lfs0[9] = 2;
    lfs0[14] = 26 * 4 + 2; lfs0[16] = 3; lfs0[17] = 1; lfs0[18] = 1; lfs0[19] = 4; lfs0[21] = 1; lfs0[23] = change.in_component;
    memcpy(&lfs0[26], "f\0a", 4);
    shdr[0] = 0xfff00040;
    shdr[1] = count + 2;
    memcpy(shdr + 2, code, count * 4);
    data[0] = lfs0; sizes[0] = sizeof(lfs0);
    data[1] = shdr; sizes[1] = (count + 2) * 4;
    size = dxbc(function, 2, tags, data, sizes);

    libh[3] = 1 + change.names;
    libh[4] = change.name_offset ? change.name_offset : 20;
    libh[6] = 28;
    memcpy(&libh[7], "f", 2);
    data[0] = libh; sizes[0] = sizeof(libh);
    data[1] = function; sizes[1] = size;
    size = dxbc(lib, 2, outer, data, sizes);

    pages = VirtualAlloc(NULL, 0x2000, MEM_RESERVE, PAGE_NOACCESS);
    VirtualAlloc(pages, 0x1000, MEM_COMMIT, PAGE_READWRITE);
    memcpy(pages + 0x1000 - size, lib, size);
    hr = load_module(pages + 0x1000 - size, size, module);
    VirtualFree(pages, 0, MEM_RELEASE);
    return hr;
}

static HRESULT link_shader(ID3D11Module *module, int src_param, HRESULT *pass_hr, UINT *shader_size)
{
    struct parameter in = {"a", "TEXCOORD0", 3 /* float */, 1 /* vector */, 1, 4, 2 /* linear */, 1 /* in */};
    struct parameter out = {"o", "SV_Target", 3, 1, 1, 4, 0, 2 /* out */};
    ID3D11LinkingNode *in_node = NULL, *call = NULL, *out_node = NULL;
    ID3D11ModuleInstance *instance = NULL, *entry = NULL;
    ID3D11FunctionLinkingGraph *graph = NULL;
    ID3DBlob *blob = NULL, *errors = NULL;
    ID3D11Linker *linker = NULL;
    HRESULT hr;

    *shader_size = 0;
    if (FAILED(hr = ID3D11Module_CreateInstance(module, "", &instance))) return hr;
    create_graph(0, &graph);
    ID3D11FunctionLinkingGraph_SetInputSignature(graph, &in, 1, &in_node);
    ID3D11FunctionLinkingGraph_CallFunction(graph, "", module, "f", &call);
    ID3D11FunctionLinkingGraph_SetOutputSignature(graph, &out, 1, &out_node);
    ID3D11FunctionLinkingGraph_PassValue(graph, in_node, 0, call, 0);
    *pass_hr = ID3D11FunctionLinkingGraph_PassValue(graph, call, src_param, out_node, 0);
    if (SUCCEEDED(hr = ID3D11FunctionLinkingGraph_CreateModuleInstance(graph, &entry, &errors)))
    {
        create_linker(&linker);
        ID3D11Linker_UseLibrary(linker, instance);
        hr = ID3D11Linker_Link(linker, entry, "main", "ps_5_0", 0, &blob, &errors);
        RELEASE(linker);
        RELEASE(entry);
    }
    if (blob)
    {
        *shader_size = ID3D10Blob_GetBufferSize(blob);
        ID3D10Blob_Release(blob);
    }
    if (errors) ID3D10Blob_Release(errors);
    RELEASE(in_node);
    RELEASE(call);
    RELEASE(out_node);
    RELEASE(graph);
    RELEASE(instance);
    return hr;
}

static LONG WINAPI crashed(EXCEPTION_POINTERS *info)
{
    printf("  FAIL crashed: %#lx\n", info->ExceptionRecord->ExceptionCode);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 1);
    return 0;
}

#define BODY 0x5f | 3 << 24, MASK(REG_INPUT), 0, 0x65 | 3 << 24, MASK(REG_OUTPUT), 0, 0x36 | 5 << 24, MASK(REG_OUTPUT), 0, SWIZZLE(REG_INPUT), 0

int main(void)
{
    static const struct { const char *name; UINT code[16], count; struct change change; } bad[] =
    {
        {"custom data as long as the address space", {BODY, 0x35 | 3 << 11, 0xfffffff0, 0}, 14},
        {"custom data ending before it starts", {BODY, 0x35 | 3 << 11, 0xc0000000, 0}, 14},
        {"indexable register 0xffffffff", {BODY, 0x69 | 4 << 24, 0xffffffff, 1, 4}, 15},
        {"indexable register 0x20000000", {BODY, 0x69 | 4 << 24, 0x20000000, 1, 4}, 15},
        {"an operand past the end", {BODY, 0x36 | 2 << 24, MASK(REG_OUTPUT)}, 13},
        {"an input component of 40", {BODY, 0x3e | 1 << 24}, 12, {40}},
    };
    static const UINT good[] = {BODY, 0x3e | 1 << 24}, cut[] = {BODY, 0x3e | 1 << 24, 0x5f | 1 << 24};
    HMODULE dll = LoadLibraryA("d3dcompiler_47.dll");
    ID3D11Module *module;
    HRESULT hr, pass_hr;
    UINT i, size;

    SetUnhandledExceptionFilter(crashed);
    load_module = (void *)GetProcAddress(dll, "D3DLoadModule");
    create_linker = (void *)GetProcAddress(dll, "D3DCreateLinker");
    create_graph = (void *)GetProcAddress(dll, "D3DCreateFunctionLinkingGraph");

    hr = library(good, ARRAYSIZE(good), (struct change){0}, &module);
    ok(hr == S_OK, "a good library loads: %#lx", hr);
    if (hr != S_OK) return 1;
    hr = link_shader(module, -1, &pass_hr, &size);
    ok(hr == S_OK && pass_hr == S_OK && size > 100, "and links: %#lx, %u bytes", hr, size);
    hr = link_shader(module, 100000000, &pass_hr, &size);
    ok(FAILED(pass_hr), "a value from parameter 100000000: %#lx", pass_hr);
    hr = link_shader(module, -2, &pass_hr, &size);
    ok(FAILED(pass_hr), "a value from parameter -2: %#lx", pass_hr);
    RELEASE(module);

    if ((hr = library(cut, ARRAYSIZE(cut), (struct change){0}, &module)) == S_OK)
    {
        hr = link_shader(module, -1, &pass_hr, &size);
        RELEASE(module);
    }
    ok(TRUE, "a declaration without its register: %#lx", hr);
    for (i = 0; i < ARRAYSIZE(bad); i++)
    {
        if ((hr = library(bad[i].code, bad[i].count, bad[i].change, &module)) == S_OK)
        {
            hr = link_shader(module, -1, &pass_hr, &size);
            RELEASE(module);
        }
        ok(FAILED(hr), "%s: %#lx", bad[i].name, hr);
        fflush(stdout);
    }
    hr = library(good, ARRAYSIZE(good), (struct change){0, 0, 0xfffffff8}, &module);
    ok(FAILED(hr), "names at offset 0xfffffff8: %#lx", hr);
    hr = library(good, ARRAYSIZE(good), (struct change){0, 0x20000000}, &module);
    ok(FAILED(hr), "0x20000001 names: %#lx", hr);
    ok(HeapValidate(GetProcessHeap(), 0, NULL), "the heap is whole");
    printf("%d failed\n", failed);
    return failed != 0;
}
