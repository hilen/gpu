#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <string.h>

static int d3d, compiler, dxgi;

static HMODULE WINAPI service(const char *name) {
    if (!_stricmp(name, "d3d12.dll")) return (HMODULE)&d3d;
    if (!_stricmp(name, "d3dcompiler_47.dll")) return (HMODULE)&compiler;
    if (!_stricmp(name, "dxgi.dll")) return (HMODULE)&dxgi;
    SetLastError(ERROR_MOD_NOT_FOUND);
    return NULL;
}

static HMODULE WINAPI service_a(const char *name, HANDLE file, DWORD flags) {
    return service(name);
}

static HMODULE WINAPI service_w(const WCHAR *name, HANDLE file, DWORD flags) {
    char text[MAX_PATH];
    if (!WideCharToMultiByte(CP_UTF8, 0, name, -1, text, sizeof(text), NULL, NULL)) return NULL;
    const char *base = strrchr(text, '\\');
    return service(base ? base + 1 : text);
}

static BOOL WINAPI release(HMODULE module) { return TRUE; }

static FARPROC WINAPI function(HMODULE module, const char *name) {
    if (IS_INTRESOURCE(name)) return NULL;
#define ENTRY(symbol) if (!strcmp(name, #symbol)) return (FARPROC)symbol
    if (module == (HMODULE)&d3d) {
        ENTRY(D3D12CreateDevice);
        ENTRY(D3D12GetDebugInterface);
        ENTRY(D3D12SerializeRootSignature);
        ENTRY(D3D12SerializeVersionedRootSignature);
        ENTRY(D3D12CreateRootSignatureDeserializer);
        ENTRY(D3D12CreateVersionedRootSignatureDeserializer);
    } else if (module == (HMODULE)&compiler) {
        ENTRY(D3DCompile);
        ENTRY(D3DReflect);
    } else if (module == (HMODULE)&dxgi) {
        ENTRY(CreateDXGIFactory);
        ENTRY(CreateDXGIFactory1);
        ENTRY(CreateDXGIFactory2);
        ENTRY(DXGIGetDebugInterface1);
    } else {
        ENTRY(WaitOnAddress);
        ENTRY(WakeByAddressSingle);
        ENTRY(WakeByAddressAll);
        ENTRY(SetThreadDescription);
        ENTRY(GetSystemTimePreciseAsFileTime);
    }
#undef ENTRY
    SetLastError(ERROR_PROC_NOT_FOUND);
    return NULL;
}

typeof(&LoadLibraryA) const hl_gpu_module = service;
typeof(&LoadLibraryExA) const hl_gpu_module_a = service_a;
typeof(&LoadLibraryExW) const hl_gpu_module_w = service_w;
typeof(&FreeLibrary) const hl_gpu_release = release;
typeof(&GetProcAddress) const hl_gpu_function = function;
