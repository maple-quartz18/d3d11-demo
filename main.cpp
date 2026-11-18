#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include <array>

using Microsoft::WRL::ComPtr;
static FILE *logFile = nullptr;
static unsigned pendingWidth = 0, pendingHeight = 0;
static bool minimized = false, resizePending = false;
static DWORD WINAPI watchdog(void *arg) {
    Sleep((DWORD)(uintptr_t)arg);
    // Only auto-test runs have a watchdog. Do not let a stalled driver wait forever.
    TerminateProcess(GetCurrentProcess(), 124);
    return 0;
}

static void log(const std::string &s) {
    printf("%s\n", s.c_str());
    if (logFile) { fprintf(logFile, "%s\n", s.c_str()); fflush(logFile); }
}
static void check(HRESULT hr, const char *operation) {
    if (FAILED(hr)) {
        char text[256];
        snprintf(text, sizeof text, "%s failed: HRESULT=0x%08lx", operation, (unsigned long)hr);
        throw std::runtime_error(text);
    }
}
static std::string utf8(const wchar_t *s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    std::vector<char> buf(n);
    WideCharToMultiByte(CP_UTF8, 0, s, -1, buf.data(), n, nullptr, nullptr);
    return buf.data();
}
static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        minimized = wp == SIZE_MINIMIZED;
        pendingWidth = LOWORD(lp); pendingHeight = HIWORD(lp); resizePending = true;
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) { DestroyWindow(hwnd); return 0; }
        break;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static const char shaders[] = R"(
cbuffer Frame : register(b0) { float angle; float aspect; float2 padding; };
Texture2D image : register(t0);
SamplerState pointSampler : register(s0);
struct Varying { float4 position : SV_Position; float2 uv : TEXCOORD0; };
Varying VS(uint id : SV_VertexID) {
    float2 p[3] = { float2(-0.75,-0.65), float2(0,0.8), float2(0.75,-0.65) };
    float2 uv[3] = { float2(0,1), float2(0.5,0), float2(1,1) };
    float2 q = p[id];
    float s = sin(angle), c = cos(angle);
    Varying o;
    o.position = float4((q.x*c-q.y*s)/aspect, q.x*s+q.y*c, 0, 1);
    o.uv = uv[id];
    return o;
}
float4 PS(Varying i) : SV_Target { return image.Sample(pointSampler, i.uv); }
RWStructuredBuffer<uint> results : register(u0);
[numthreads(64,1,1)]
void CS(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i < 256) results[i] = i*i + 17*i + 23;
}
)";

static ComPtr<ID3DBlob> compile(const char *entry, const char *target) {
    ComPtr<ID3DBlob> code, error;
    HRESULT hr = D3DCompile(shaders, strlen(shaders), "embedded-demo.hlsl", nullptr, nullptr,
                            entry, target, D3DCOMPILE_ENABLE_STRICTNESS, 0,
                            code.GetAddressOf(), error.GetAddressOf());
    if (error) log(std::string((const char *)error->GetBufferPointer(), error->GetBufferSize()));
    check(hr, entry);
    return code;
}

static void computeTest(ID3D11Device *device, ID3D11DeviceContext *context) {
    auto code = compile("CS", "cs_5_0");
    ComPtr<ID3D11ComputeShader> shader;
    check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr,
                                     shader.GetAddressOf()), "CreateComputeShader");
    D3D11_BUFFER_DESC desc = {};
    desc.ByteWidth = 256 * sizeof(uint32_t);
    desc.Usage = D3D11_USAGE_DEFAULT; desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    desc.StructureByteStride = sizeof(uint32_t);
    ComPtr<ID3D11Buffer> output, staging;
    check(device->CreateBuffer(&desc, nullptr, output.GetAddressOf()), "CreateBuffer(UAV)");
    D3D11_UNORDERED_ACCESS_VIEW_DESC view = {};
    view.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    view.Buffer.NumElements = 256;
    ComPtr<ID3D11UnorderedAccessView> uav;
    check(device->CreateUnorderedAccessView(output.Get(), &view, uav.GetAddressOf()), "CreateUAV");
    const UINT initial[4] = {};
    context->ClearUnorderedAccessViewUint(uav.Get(), initial);
    context->CSSetShader(shader.Get(), nullptr, 0);
    ID3D11UnorderedAccessView *views[] = {uav.Get()};
    context->CSSetUnorderedAccessViews(0, 1, views, nullptr);
    context->Dispatch(4, 1, 1);
    views[0] = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, views, nullptr);
    context->CSSetShader(nullptr, nullptr, 0);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0; desc.StructureByteStride = 0;
    check(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()), "CreateBuffer(staging)");
    context->CopyResource(staging.Get(), output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map(compute result)");
    unsigned mismatches = 0;
    for (uint32_t i = 0; i < 256; ++i)
        if (((const uint32_t *)mapped.pData)[i] != i*i + 17*i + 23) ++mismatches;
    context->Unmap(staging.Get(), 0);
    if (mismatches) throw std::runtime_error("FAIL: compute readback mismatches=" + std::to_string(mismatches));
    log("PASS compute: dispatch + UAV + staging readback, 256/256 values match");
}

static void capture(ID3D11Device *device, ID3D11DeviceContext *context,
                    IDXGISwapChain *swap, const std::wstring &path) {
    ComPtr<ID3D11Texture2D> back, staging;
    check(swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)back.GetAddressOf()), "GetBuffer(capture)");
    D3D11_TEXTURE2D_DESC desc;
    back->GetDesc(&desc);
    desc.BindFlags = 0; desc.MiscFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "CreateTexture2D(readback)");
    context->CopyResource(staging.Get(), back.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map(render readback)");
    std::vector<uint8_t> pixels(size_t(desc.Width) * desc.Height * 4);
    unsigned cyan = 0, orange = 0, background = 0;
    for (UINT y = 0; y < desc.Height; ++y) {
        const auto *row = (const uint8_t *)mapped.pData + size_t(y) * mapped.RowPitch;
        for (UINT x = 0; x < desc.Width; ++x) {
            const uint8_t *p = row + x*4;
            auto *q = &pixels[(size_t(y)*desc.Width+x)*4];
            q[0] = p[2]; q[1] = p[1]; q[2] = p[0]; q[3] = 255; // RGBA -> BMP BGRA
            if (p[0] == 32 && p[1] == 210 && p[2] == 220) ++cyan;
            if (p[0] == 250 && p[1] == 150 && p[2] == 45) ++orange;
            if (p[0] <= 20 && p[1] <= 30 && p[2] <= 45) ++background;
        }
    }
    context->Unmap(staging.Get(), 0);
    log("Readback pixels: cyan=" + std::to_string(cyan) + " orange=" +
        std::to_string(orange) + " background=" + std::to_string(background));
    FILE *f = _wfopen(path.c_str(), L"wb");
    if (!f) throw std::runtime_error("Cannot write capture BMP");
    BITMAPFILEHEADER header = {};
    BITMAPINFOHEADER info = {};
    header.bfType = 0x4D42;
    header.bfOffBits = sizeof(header) + sizeof(info);
    header.bfSize = header.bfOffBits + (DWORD)pixels.size();
    info.biSize = sizeof(info); info.biWidth = desc.Width;
    info.biHeight = -(LONG)desc.Height; info.biPlanes = 1;
    info.biBitCount = 32; info.biCompression = BI_RGB;
    bool written = fwrite(&header, sizeof(header), 1, f) == 1 &&
                   fwrite(&info, sizeof(info), 1, f) == 1 &&
                   fwrite(pixels.data(), 1, pixels.size(), f) == pixels.size();
    fclose(f);
    if (!written) throw std::runtime_error("Capture write failed");
    if (cyan < 100 || orange < 100 || background < 100)
        throw std::runtime_error("FAIL: triangle/texture/clear-color verification");
    log("PASS graphics: clear + triangle + checkerboard texture + GPU readback");
    log("Capture: " + utf8(path.c_str()));
}

#include "texture-copy-tests.h"
#include "upload-tests.h"
#include "depth-clear-tests.h"
#include "graphics-batch-tests.h"
#include "synchronization-tests.h"
#include "tessellation-tests.h"
#include "performance-tests.h"

int wmain(int argc, wchar_t **argv) {
    unsigned seconds = 0;
    bool testResize = false;
    bool computeOnly = false;
    bool textureCopyOnly = false;
    bool uploadOnly = false;
    bool depthClearOnly = false;
    bool graphicsBatchOnly = false;
    bool synchronizationOnly = false;
    bool tessellationOnly = false;
    bool performanceOnly = false;
    wchar_t exePath[32768] = {};
    GetModuleFileNameW(nullptr, exePath, 32768);
    std::wstring base(exePath);
    base.resize(base.find_last_of(L"\\/") + 1);
    std::wstring output = base + L"last-run";
    for (int i = 1; i < argc; ++i) {
        if (!wcscmp(argv[i], L"--seconds") && i+1 < argc) {
            wchar_t *end = nullptr;
            unsigned long value = wcstoul(argv[++i], &end, 10);
            if (*end || value > 3600) return 2;
            seconds = (unsigned)value;
        } else if (!wcscmp(argv[i], L"--output") && i+1 < argc) output = argv[++i];
        else if (!wcscmp(argv[i], L"--compute-only")) computeOnly = true;
        else if (!wcscmp(argv[i], L"--texture-copy-only")) textureCopyOnly = true;
        else if (!wcscmp(argv[i], L"--upload-only")) uploadOnly = true;
        else if (!wcscmp(argv[i], L"--depth-clear-only")) depthClearOnly = true;
        else if (!wcscmp(argv[i], L"--graphics-batch-only")) graphicsBatchOnly = true;
        else if (!wcscmp(argv[i], L"--synchronization-only")) synchronizationOnly = true;
        else if (!wcscmp(argv[i], L"--tessellation-only")) tessellationOnly = true;
        else if (!wcscmp(argv[i], L"--performance-only")) performanceOnly = true;
        else if (!wcscmp(argv[i], L"--test-resize")) testResize = true;
        else {
            printf("Usage: d3d11-demo.exe [--seconds 0..3600] [--test-resize] [--compute-only|--texture-copy-only|--upload-only|--depth-clear-only|--graphics-batch-only|--synchronization-only|--tessellation-only|--performance-only] [--output PATH_PREFIX]\n");
            return 2;
        }
    }
    if (int(computeOnly)+int(textureCopyOnly)+int(uploadOnly)+int(depthClearOnly)+int(graphicsBatchOnly)+int(synchronizationOnly)+int(tessellationOnly)+int(performanceOnly)>1) return 2;
    logFile = _wfopen((output + L".log").c_str(), L"wb");
    if (!logFile) { fprintf(stderr, "Cannot open output log\n"); return 1; }
    if (seconds) {
        HANDLE thread = CreateThread(nullptr, 0, watchdog,
                                     (void *)(uintptr_t)((seconds + 40) * 1000), 0, nullptr);
        if (!thread) { fclose(logFile); return 1; }
        CloseHandle(thread);
    }
    HWND window = nullptr;
    int result = 0;
    try {
        log("D3D11 demo: independent test, no game files or settings modified");
        SetProcessDPIAware();
        WNDCLASSW cls = {};
        cls.lpfnWndProc = windowProc; cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = L"D3D11BackendProbe"; cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
        if (!RegisterClassW(&cls)) throw std::runtime_error("RegisterClass failed");
        RECT bounds = {0, 0, 960, 600};
        AdjustWindowRect(&bounds, WS_OVERLAPPEDWINDOW, FALSE);
        window = CreateWindowW(cls.lpszClassName, L"D3D11 demo | checkerboard triangle | Esc to exit",
                               WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                               bounds.right-bounds.left, bounds.bottom-bounds.top,
                               nullptr, nullptr, cls.hInstance, nullptr);
        if (!window) throw std::runtime_error("CreateWindow failed");
        DXGI_SWAP_CHAIN_DESC sd = {};
        sd.BufferDesc.Width = 960; sd.BufferDesc.Height = 600;
        sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.SampleDesc.Count = 1; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2; sd.OutputWindow = window; sd.Windowed = TRUE;
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        D3D_FEATURE_LEVEL requested[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
        D3D_FEATURE_LEVEL obtained;
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        ComPtr<IDXGISwapChain> swap;
        log("BEGIN D3D11CreateDevice");
        check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
              D3D11_CREATE_DEVICE_BGRA_SUPPORT, requested, 2, D3D11_SDK_VERSION,
              device.GetAddressOf(), &obtained, context.GetAddressOf()), "D3D11CreateDevice");
        log("PASS D3D11CreateDevice");
        log(obtained == D3D_FEATURE_LEVEL_11_1 ? "FeatureLevel=11.1" : "FeatureLevel=11.0");
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        check(device.As(&dxgi), "Query IDXGIDevice");
        check(dxgi->GetAdapter(adapter.GetAddressOf()), "GetAdapter");
        DXGI_ADAPTER_DESC ad = {};
        check(adapter->GetDesc(&ad), "GetDesc");
        log("Adapter=" + utf8(ad.Description));
        log("DedicatedVideoMemory(MiB)=" + std::to_string(ad.DedicatedVideoMemory / 1048576));
        for (const wchar_t *key : {L"CX_ACTIVE_GRAPHICS_BACKEND", L"D3DM_MTL4"}) {
            wchar_t value[256] = {};
            GetEnvironmentVariableW(key, value, 256);
            log(utf8(key) + "=" + utf8(value) + " (environment only, not proof of active Metal version)");
        }
        if (textureCopyOnly || uploadOnly || depthClearOnly || graphicsBatchOnly || synchronizationOnly || tessellationOnly || performanceOnly) {
            if (performanceOnly) performanceTest(device.Get(),context.Get());
            else if (tessellationOnly) tessellationTest(device.Get(),context.Get());
            else if (synchronizationOnly) synchronizationTest(device.Get(),context.Get());
            else if (graphicsBatchOnly) graphicsBatchTest(device.Get(),context.Get());
            else if (depthClearOnly) depthClearTest(device.Get(),context.Get());
            else if (uploadOnly) uploadTest(device.Get(),context.Get());
            else textureCopyTest(device.Get(),context.Get());
            check(device->GetDeviceRemovedReason(), "GetDeviceRemovedReason");
            context->ClearState(); context->Flush();
            log(performanceOnly ? "RESULT=PASS (performance-only, verified offscreen microbenchmark)" :
                tessellationOnly ? "RESULT=PASS (tessellation-only, offscreen GPU readback, no presentation tested)" :
                synchronizationOnly ? "RESULT=PASS (synchronization-only, offscreen GPU readback, no presentation tested)" :
                graphicsBatchOnly ? "RESULT=PASS (graphics-batch-only, offscreen rendering, no presentation tested)" :
                depthClearOnly ? "RESULT=PASS (depth-clear-only, no rendering or presentation tested)" :
                uploadOnly ? "RESULT=PASS (upload-only, no rendering or presentation tested)" :
                             "RESULT=PASS (texture-copy-only, no rendering or presentation tested)");
            DestroyWindow(window);
            fclose(logFile);
            return 0;
        }
        log("BEGIN compute before swapchain");
        computeTest(device.Get(), context.Get());
        if (computeOnly) {
            computeTest(device.Get(), context.Get());
            check(device->GetDeviceRemovedReason(), "GetDeviceRemovedReason");
            log("RESULT=PASS (compute-only, no rendering or presentation tested)");
            context->ClearState(); context->Flush();
            DestroyWindow(window);
            fclose(logFile);
            return 0;
        }
        ComPtr<IDXGIFactory> factory;
        check(adapter->GetParent(__uuidof(IDXGIFactory), (void **)factory.GetAddressOf()), "GetParent(factory)");
        log("BEGIN CreateSwapChain");
        check(factory->CreateSwapChain(device.Get(), &sd, swap.GetAddressOf()), "CreateSwapChain");
        log("PASS CreateSwapChain");
        auto vsCode = compile("VS", "vs_5_0"), psCode = compile("PS", "ps_5_0");
        ComPtr<ID3D11VertexShader> vs;
        ComPtr<ID3D11PixelShader> ps;
        check(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(),
                                         nullptr, vs.GetAddressOf()), "CreateVertexShader");
        check(device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(),
                                        nullptr, ps.GetAddressOf()), "CreatePixelShader");
        uint8_t texels[64*64*4];
        for (unsigned y = 0; y < 64; ++y) for (unsigned x = 0; x < 64; ++x) {
            bool light = ((x/8) ^ (y/8)) & 1;
            uint8_t *p = &texels[(y*64+x)*4];
            p[0] = light ? 32 : 250; p[1] = light ? 210 : 150;
            p[2] = light ? 220 : 45; p[3] = 255;
        }
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = td.Height = 64; td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA initial = {texels, 64*4, 0};
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> srv;
        check(device->CreateTexture2D(&td, &initial, texture.GetAddressOf()), "CreateTexture");
        check(device->CreateShaderResourceView(texture.Get(), nullptr, srv.GetAddressOf()), "CreateSRV");
        D3D11_SAMPLER_DESC samplerDesc = {};
        samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        samplerDesc.AddressU = samplerDesc.AddressV = samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
        ComPtr<ID3D11SamplerState> sampler;
        check(device->CreateSamplerState(&samplerDesc, sampler.GetAddressOf()), "CreateSampler");
        D3D11_BUFFER_DESC cbDesc = {};
        cbDesc.ByteWidth = 16; cbDesc.Usage = D3D11_USAGE_DEFAULT;
        cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        ComPtr<ID3D11Buffer> constants;
        check(device->CreateBuffer(&cbDesc, nullptr, constants.GetAddressOf()), "CreateConstants");
        D3D11_RASTERIZER_DESC rasterDesc = {};
        rasterDesc.FillMode = D3D11_FILL_SOLID; rasterDesc.CullMode = D3D11_CULL_NONE;
        rasterDesc.DepthClipEnable = TRUE;
        ComPtr<ID3D11RasterizerState> raster;
        check(device->CreateRasterizerState(&rasterDesc, raster.GetAddressOf()), "CreateRasterizer");
        ComPtr<ID3D11RenderTargetView> target;
        unsigned width = 960, height = 600;
        auto createTarget = [&]() {
            ComPtr<ID3D11Texture2D> back;
            check(swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)back.GetAddressOf()), "GetBuffer");
            check(device->CreateRenderTargetView(back.Get(), nullptr, target.GetAddressOf()), "CreateRTV");
        };
        createTarget();
        resizePending = false;
        ShowWindow(window, SW_SHOW);
        const ULONGLONG start = GetTickCount64();
        uint64_t frames = 0;
        bool running = true, didResizeRequest = false, verifiedResize = false, captureResize = false;
        while (running) {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) running = false;
                TranslateMessage(&msg); DispatchMessageW(&msg);
            }
            if (!running) break;
            double elapsed = (GetTickCount64() - start) / 1000.0;
            if (seconds && elapsed >= seconds) break;
            if (testResize && !didResizeRequest && elapsed >= 2.0) {
                RECT r = {0,0,800,500}; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
                if (!SetWindowPos(window, nullptr, 0,0,r.right-r.left,r.bottom-r.top,SWP_NOMOVE|SWP_NOZORDER))
                    throw std::runtime_error("SetWindowPos resize failed");
                didResizeRequest = true;
            }
            if (minimized) { Sleep(20); continue; }
            if (resizePending && pendingWidth && pendingHeight) {
                resizePending = false;
                if (pendingWidth != width || pendingHeight != height) {
                    context->OMSetRenderTargets(0, nullptr, nullptr); target.Reset(); context->Flush();
                    check(swap->ResizeBuffers(0, pendingWidth, pendingHeight, DXGI_FORMAT_UNKNOWN, 0), "ResizeBuffers");
                    width = pendingWidth; height = pendingHeight; createTarget();
                    captureResize = true;
                    log("ResizeBuffers=" + std::to_string(width) + "x" + std::to_string(height));
                }
            }
            float frame[4] = {float(elapsed * 0.4), float(width)/height, 0,0};
            context->UpdateSubresource(constants.Get(), 0, nullptr, frame, 0,0);
            ID3D11RenderTargetView *rt = target.Get();
            context->OMSetRenderTargets(1, &rt, nullptr);
            const float clear[] = {0.03f, 0.05f, 0.09f, 1};
            context->ClearRenderTargetView(rt, clear);
            D3D11_VIEWPORT vp = {0,0,float(width),float(height),0,1};
            context->RSSetViewports(1, &vp); context->RSSetState(raster.Get());
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->VSSetShader(vs.Get(), nullptr,0); context->PSSetShader(ps.Get(), nullptr,0);
            ID3D11Buffer *cb = constants.Get(); context->VSSetConstantBuffers(0,1,&cb);
            ID3D11ShaderResourceView *view = srv.Get(); context->PSSetShaderResources(0,1,&view);
            ID3D11SamplerState *ss = sampler.Get(); context->PSSetSamplers(0,1,&ss);
            context->Draw(3,0);
            if (!frames) capture(device.Get(), context.Get(), swap.Get(), output + L".bmp");
            if (captureResize) {
                capture(device.Get(), context.Get(), swap.Get(), output + L"-resized.bmp");
                verifiedResize = true; captureResize = false;
            }
            check(swap->Present(1,0), "Present");
            ++frames;
            Sleep(1);
        }
        if (!frames || (testResize && !verifiedResize))
            throw std::runtime_error("FAIL: presentation or resize test did not complete");
        computeTest(device.Get(), context.Get());
        check(device->GetDeviceRemovedReason(), "GetDeviceRemovedReason");
        log("PASS presentation: frames=" + std::to_string(frames));
        log("RESULT=PASS");
        context->ClearState(); context->Flush();
    } catch (const std::exception &e) {
        log(e.what()); log("RESULT=FAIL"); result = 1;
    }
    if (window && IsWindow(window)) DestroyWindow(window);
    fclose(logFile);
    return result;
}
