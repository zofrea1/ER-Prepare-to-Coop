// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Tests src/er/overlay12.cpp without the game: a hidden window with a flip-model Direct3D 12 swap chain as Elden Ring makes
// it (3 buffers, FLIP_DISCARD, format 28 or 24), cleared to a colour and drawn over by the overlay. Checks the pixels of the
// shots it takes, through changed pictures, sizes, a resized swap chain, HDR and a removed device.
//   overlay_test.exe FOLDER [warp] [nodebug]       FOLDER gets the BMPs. Exit code 0: all checks passed.
#include "../../src/er/overlay12.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
int g_bad = 0;
void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_bad;
}

ID3D12Device* dev = nullptr;
ID3D12CommandQueue* queue = nullptr;
ID3D12Fence* fence = nullptr;
UINT64 value = 0;
ID3D12CommandAllocator* alloc = nullptr;
ID3D12GraphicsCommandList* list = nullptr;
ID3D12DescriptorHeap* rtvs = nullptr;
IDXGISwapChain3* sc = nullptr;
ID3D12InfoQueue* info = nullptr;

void wait_gpu() {
    queue->Signal(fence, ++value);
    while (fence->GetCompletedValue() < value) Sleep(0);
}

// The "game's" frame: the back buffer cleared to a colour.
void game_frame(const float colour[4]) {
    wait_gpu();
    ID3D12Resource* bb = nullptr;
    sc->GetBuffer(sc->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&bb));
    alloc->Reset();
    list->Reset(alloc, nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Transition.pResource = bb;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    list->ResourceBarrier(1, &b);
    const auto h = rtvs->GetCPUDescriptorHandleForHeapStart();
    dev->CreateRenderTargetView(bb, nullptr, h);
    list->ClearRenderTargetView(h, colour, 0, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list->ResourceBarrier(1, &b);
    list->Close();
    ID3D12CommandList* const l[1] = {list};
    queue->ExecuteCommandLists(1, l);
    bb->Release();
}

struct Bmp {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
    uint32_t at(int x, int y) const { return px[static_cast<size_t>(y) * w + x] & 0xFFFFFF; }
};
Bmp load(const std::wstring& file) {
    Bmp b;
    FILE* f = _wfopen(file.c_str(), L"rb");
    if (!f) return b;
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    if (std::fread(&fh, sizeof(fh), 1, f) == 1 && std::fread(&ih, sizeof(ih), 1, f) == 1) {
        b.w = ih.biWidth;
        b.h = -ih.biHeight;
        b.px.resize(static_cast<size_t>(b.w) * b.h);
        if (std::fread(b.px.data(), 4, b.px.size(), f) != b.px.size()) b.w = b.h = 0;
    }
    std::fclose(f);
    return b;
}
bool near_colour(uint32_t a, uint32_t b, int by) {
    for (int s = 0; s < 24; s += 8) {
        if (std::abs(static_cast<int>((a >> s) & 0xFF) - static_cast<int>((b >> s) & 0xFF)) > by) return false;
    }
    return true;
}
int pq8(double nits) {
    const double y = std::pow(nits / 10000.0, 0.1593017578125);
    return static_cast<int>(std::pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), 78.84375) * 1023.0 + 0.5) >> 2;
}
void messages(const char* when) {
    if (!info) return;
    const UINT64 n = info->GetNumStoredMessages();
    int errors = 0;
    for (UINT64 i = 0; i < n; ++i) {
        SIZE_T len = 0;
        info->GetMessage(i, nullptr, &len);
        std::vector<char> buf(len);
        auto* m = reinterpret_cast<D3D12_MESSAGE*>(buf.data());
        if (FAILED(info->GetMessage(i, m, &len))) continue;
        if (m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) {
            // (The test's own clear has no optimized colour: message 820 is its, not the overlay's.)
            if (m->ID == D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE) continue;
            std::printf("      debug layer: %s\n", m->pDescription);
            ++errors;
        }
    }
    info->ClearStoredMessages();
    check(errors == 0, when);
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    const std::wstring dir = std::wstring(argv[1]) + L"/";
    bool warp = false, debug = true;
    for (int i = 2; i < argc; ++i) {
        if (!wcscmp(argv[i], L"warp")) warp = true;
        if (!wcscmp(argv[i], L"nodebug")) debug = false;
    }
    if (debug) {
        ID3D12Debug* d = nullptr;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&d)))) {
            d->EnableDebugLayer();
            d->Release();
        } else {
            std::printf("      no debug layer on this PC (Graphics Tools not installed)\n");
        }
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"ptc_overlay_test";
    RegisterClassW(&wc);
    const HWND wnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, 0, 0, 640, 360, nullptr,
                                     nullptr, wc.hInstance, nullptr);  // never shown
    IDXGIFactory4* factory = nullptr;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) return 3;
    IDXGIAdapter* adapter = nullptr;
    if (warp) factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter));
    if (FAILED(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&dev)))) return 4;
    dev->QueryInterface(IID_PPV_ARGS(&info));
    std::printf("      %s, debug layer %s\n", warp ? "WARP" : "graphics card", info ? "on" : "off");
    D3D12_COMMAND_QUEUE_DESC qd{};
    dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue));
    dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
    dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc));
    dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, nullptr, IID_PPV_ARGS(&list));
    list->Close();
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = 1;
    dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtvs));
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferDesc.Width = 640;
    sd.BufferDesc.Height = 360;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 3;
    sd.OutputWindow = wnd;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain* sc0 = nullptr;
    if (FAILED(factory->CreateSwapChain(queue, &sd, &sc0)) || FAILED(sc0->QueryInterface(IID_PPV_ARGS(&sc)))) return 5;

    const float grey[4] = {0.2f, 0.4f, 0.6f, 1.0f};  // 0x336699
    std::vector<uint32_t> a(100 * 50, 0xFFFF0000u), b(33 * 21, 0x80FFFFFFu);
    SettingsPageImage A, B;
    A.w = 100, A.h = 50, A.bits = a.data(), A.version = 1;
    B.w = 33, B.h = 21, B.bits = b.data(), B.version = 7;
    overlay12::Picture pics[2] = {{&A, 0, 10, 20}, {&B, 5, 620, 345}};  // B reaches over the right and the lower edge
    const float white = 203.0f;
    using R = overlay12::Result;

    check(overlay12::frame(sc, queue, false, white, pics, 0) == R::kNothing, "no picture: nothing put on the queue");
    bool saved = false;
    game_frame(grey);
    R r = overlay12::frame(sc, queue, false, white, pics, 2, (dir + L"1.bmp").c_str(), &saved);
    check(r == R::kDone && saved, "two pictures drawn and a shot written");
    if (r != R::kDone) std::printf("      %s\n", overlay12::error());
    check(SUCCEEDED(sc->Present(0, 0)), "present after it");
    Bmp s = load(dir + L"1.bmp");
    check(s.w == 640 && s.h == 360, "the shot has the back buffer's size");
    if (s.w == 640) {
        check(near_colour(s.at(0, 0), 0x336699, 1) && near_colour(s.at(9, 20), 0x336699, 1) && near_colour(s.at(10, 19), 0x336699, 1) &&
                  near_colour(s.at(110, 69), 0x336699, 1) && near_colour(s.at(109, 70), 0x336699, 1),
              "the game's picture is untouched around the first");
        check(s.at(10, 20) == 0xFF0000 && s.at(109, 69) == 0xFF0000 && s.at(109, 20) == 0xFF0000 && s.at(10, 69) == 0xFF0000,
              "the first picture is at its place to the pixel, red is red");
        check(near_colour(s.at(620, 345), 0x99B3CC, 2) && near_colour(s.at(639, 359), 0x99B3CC, 2) && near_colour(s.at(619, 350), 0x336699, 1), "the second is blended by its alpha");
    }

    // Many frames, a picture that changes in each, one that changes its size: no wait, no error.
    bool all = true;
    for (int i = 0; i < 200; ++i) {
        for (auto& p : a) p = 0xFF000000u | (static_cast<uint32_t>(i) << 8);
        ++A.version;
        B.h = 5 + i % 16;
        ++B.version;
        game_frame(grey);
        r = overlay12::frame(sc, queue, false, white, pics, 2);
        if (r != R::kDone && r != R::kSkipped) all = false;
        sc->Present(0, 0);
    }
    check(all, "200 frames with changing pictures");
    game_frame(grey);
    overlay12::frame(sc, queue, false, white, pics, 2, (dir + L"2.bmp").c_str(), &saved);
    sc->Present(0, 0);
    s = load(dir + L"2.bmp");
    check(s.w == 640 && s.at(50, 40) == (199u << 8), "the last version of the picture is the one shown");
    messages("the debug layer has nothing to say so far");

    // The game's resize: it waits for its queue, lets go of its buffers, resizes. A reference of ours would make it fail.
    wait_gpu();
    HRESULT hr = sc->ResizeBuffers(0, 800, 600, DXGI_FORMAT_UNKNOWN, 0);
    check(SUCCEEDED(hr), "ResizeBuffers right after a frame of ours");
    game_frame(grey);
    r = overlay12::frame(sc, queue, false, white, pics, 2, (dir + L"3.bmp").c_str(), &saved);
    sc->Present(0, 0);
    s = load(dir + L"3.bmp");
    check(r == R::kDone && saved && s.w == 800 && s.h == 600 && s.at(10, 20) == (199u << 8) && s.at(109, 69) == (199u << 8) &&
              near_colour(s.at(110, 69), 0x336699, 1),
          "drawn at the same pixels after it");

    // HDR: a 10-bit back buffer whose values are PQ.
    wait_gpu();
    hr = sc->ResizeBuffers(0, 640, 360, DXGI_FORMAT_R10G10B10A2_UNORM, 0);
    check(SUCCEEDED(hr), "ResizeBuffers to 10 bits");
    for (auto& p : a) p = 0xFFFFFFFFu;
    ++A.version;
    game_frame(grey);
    r = overlay12::frame(sc, queue, true, white, pics, 1, (dir + L"4.bmp").c_str(), &saved);
    sc->Present(0, 0);
    s = load(dir + L"4.bmp");
    const uint32_t w = static_cast<uint32_t>(pq8(white));
    check(r == R::kDone && saved && s.w == 640 && near_colour(s.at(50, 40), w << 16 | w << 8 | w, 1), "HDR: white is 203 nits in PQ");
    if (s.w == 640) std::printf("      white: %06X, expected %02X\n", s.at(50, 40), w);
    for (auto& p : a) p = 0xFF000000u;
    ++A.version;
    game_frame(grey);
    overlay12::frame(sc, queue, true, white, pics, 1, (dir + L"5.bmp").c_str(), &saved);
    sc->Present(0, 0);
    s = load(dir + L"5.bmp");
    check(s.w == 640 && near_colour(s.at(50, 40), 0, 1), "HDR: black is black");
    messages("the debug layer has nothing to say after the resizes and HDR");

    // A second queue (as after a new device): everything is made again.
    overlay12::drop();
    game_frame(grey);
    check(overlay12::frame(sc, queue, false, white, pics, 1) == R::kDone, "all made again after drop()");
    sc->Present(0, 0);
    wait_gpu();

    // A lost device: no crash, one error with the reason, and quiet afterwards.
    ID3D12Device5* dev5 = nullptr;
    if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&dev5)))) {
        dev5->RemoveDevice();
        ++A.version;
        r = overlay12::frame(sc, queue, false, white, pics, 1);
        ++A.version;
        A.w = 90;
        const R r2 = overlay12::frame(sc, queue, false, white, pics, 1);
        check(r == R::kFailed || r2 == R::kFailed, "a removed device is an error, not a crash");
        std::printf("      %s\n", overlay12::error());
        dev5->Release();
    }
    std::printf("%s (%d failed)\n", g_bad ? "FAILED" : "all passed", g_bad);
    return g_bad ? 1 : 0;
}
