// Teletouche — WinMain, DX11 + ImGui message loop.
#include "app.h"
#include "logger.h"
#include "tray.h"
#include "ui.h"
#include "util.h"

#include <backends/imgui_impl_dx11.h>
#include <backends/imgui_impl_win32.h>
#include <d3d11.h>
#include <imgui.h>
#include <shellapi.h>
#include <wtsapi32.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "wtsapi32.lib")

static const wchar_t* kMutexName  = L"Local\\Teletouche.SingleInstance";
static const UINT     WM_TRAY_MSG = WM_APP + 1;   // must match tray.cpp
static UINT           g_taskbarCreatedMsg = 0;

// ---- DX11 -------------------------------------------------------------------
static ID3D11Device*           g_pd3dDevice = nullptr;
static ID3D11DeviceContext*    g_pd3dCtx    = nullptr;
static IDXGISwapChain*         g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_pRTV       = nullptr;

static bool CreateDX11(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount        = 2;
    sd.BufferDesc.Format  = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage        = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow       = hwnd;
    sd.SampleDesc.Count   = 1;
    sd.Windowed           = TRUE;
    sd.SwapEffect         = DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL fl;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                     0, nullptr, 0, D3D11_SDK_VERSION, &sd,
                     &g_pSwapChain, &g_pd3dDevice, &fl, &g_pd3dCtx);
    if (FAILED(hr)) return false;
    ID3D11Texture2D* pBack = nullptr;
    hr = g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBack));
    if (FAILED(hr) || !pBack) return false;
    hr = g_pd3dDevice->CreateRenderTargetView(pBack, nullptr, &g_pRTV);
    pBack->Release();
    return SUCCEEDED(hr);
}
static void CleanDX11() {
    if (g_pRTV)       { g_pRTV->Release();       g_pRTV       = nullptr; }
    if (g_pSwapChain) { g_pSwapChain->Release();  g_pSwapChain = nullptr; }
    if (g_pd3dCtx)    { g_pd3dCtx->Release();     g_pd3dCtx    = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release();  g_pd3dDevice = nullptr; }
}
// Rebuilds the render target after a resize.  Every step can fail when the graphics
// driver was reset (sleep, unlock, driver update); then g_pRTV stays null and the main
// loop rebuilds the whole device instead of crashing.
static void ResizeRTV() {
    if (g_pRTV) { g_pRTV->Release(); g_pRTV = nullptr; }
    if (!g_pSwapChain || !g_pd3dDevice) return;
    if (FAILED(g_pSwapChain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0))) return;
    ID3D11Texture2D* pBack = nullptr;
    if (FAILED(g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBack))) || !pBack) return;
    if (FAILED(g_pd3dDevice->CreateRenderTargetView(pBack, nullptr, &g_pRTV))) g_pRTV = nullptr;
    pBack->Release();
}

// Throws away the D3D device and makes a new one, with ImGui's DX11 backend.
// Returns false if the new device couldn't be made (tried again next frame).
static bool g_dx11BackendUp = false;   // ImGui's DX11 backend is initialised

static bool RecreateDevice(HWND hwnd) {
    if (g_dx11BackendUp) {
        ImGui_ImplDX11_Shutdown();
        g_dx11BackendUp = false;
    }
    CleanDX11();
    if (!CreateDX11(hwnd)) {
        CleanDX11();
        return false;
    }
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dCtx);
    g_dx11BackendUp = true;
    return true;
}

// Last words in the log if Teletouche ever crashes, so a silent stop leaves a trace.
static LONG WINAPI CrashLogger(EXCEPTION_POINTERS* info) {
    wchar_t buf[128];
    unsigned code = 0;
    void* where = nullptr;
    if (info && info->ExceptionRecord) {
        code  = static_cast<unsigned>(info->ExceptionRecord->ExceptionCode);
        where = info->ExceptionRecord->ExceptionAddress;
    }
    swprintf_s(buf, L"Teletouche crashed: exception 0x%08X at %p", code, where);
    fk::log::Write(buf);
    return EXCEPTION_CONTINUE_SEARCH;
}

// ---- WndProc ----------------------------------------------------------------
static fk::App* g_app = nullptr;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;
    switch (msg) {
        case WM_TRAY_MSG:
            fk::tray::HandleTrayMsg(hwnd, lp);
            return 0;

        case fk::WM_FK_TOUCH: {
            // The monitor callback allocated this; we own it now.
            fk::bio::TouchEvent* ev = reinterpret_cast<fk::bio::TouchEvent*>(lp);
            if (g_app && ev) g_app->OnTouch(*ev);
            delete ev;
            return 0;
        }

        case WM_COMMAND:
            if (!g_app) break;
            switch (LOWORD(wp)) {
                case fk::tray::CMD_OPEN:
                    ShowWindow(hwnd, SW_RESTORE);
                    SetForegroundWindow(hwnd);
                    break;
                case fk::tray::CMD_TOGGLE:
                    g_app->SetListening(!g_app->GetConfig().listening);
                    break;
                case fk::tray::CMD_OPENLOG:
                    ShellExecuteW(nullptr, L"open", fk::log::Path().c_str(),
                                  nullptr, nullptr, SW_SHOW);
                    break;
                case fk::tray::CMD_EXIT:
                    DestroyWindow(hwnd);
                    break;
            }
            return 0;

        case WM_TIMER:
            if (wp == fk::kDoubleTouchTimerId) {
                if (g_app) g_app->OnDoubleTouchTimer();
                return 0;
            }
            break;

        case WM_WTSSESSION_CHANGE:
            if (g_app) {
                if (wp == WTS_SESSION_LOCK)   g_app->OnLock();
                if (wp == WTS_SESSION_UNLOCK) g_app->OnUnlock();
            }
            return 0;

        case WM_POWERBROADCAST:
            if (wp == PBT_APMRESUMEAUTOMATIC && g_app) g_app->OnResume();
            return 0;

        case WM_SIZE:
            if (g_pSwapChain && wp != SIZE_MINIMIZED) ResizeRTV();
            return 0;

        case WM_CLOSE: {
            // Closing the window keeps the listener running in the tray.
            static bool told = false;
            ShowWindow(hwnd, SW_HIDE);
            if (!told) {
                fk::tray::Notify(L"Teletouche", L"Still running in the tray. Right click the icon to exit.");
                told = true;
            }
            return 0;
        }

        case WM_DESTROY:
            // Stop listening and remove the tray icon while the window still exists.
            if (g_app) g_app->Shutdown();
            WTSUnRegisterSessionNotification(hwnd);
            fk::tray::Destroy();
            PostQuitMessage(0);
            return 0;
    }
    if (g_taskbarCreatedMsg != 0 && msg == g_taskbarCreatedMsg) {
        fk::tray::Readd();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---- WinMain ----------------------------------------------------------------
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    bool startHidden = false;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 1; i < argc; i++) {
            if (lstrcmpiW(argv[i], L"--tray") == 0) startHidden = true;
            if (lstrcmpiW(argv[i], L"--data-dir") == 0 && i + 1 < argc) {
                fk::SetDataDirOverride(argv[i + 1]);
                i++;
            }
        }
        LocalFree(argv);
    }

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"TeletoucheWnd", nullptr);
        if (existing) PostMessageW(existing, WM_COMMAND, fk::tray::CMD_OPEN, 0);
        CloseHandle(hMutex);
        return 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    fk::log::Init(fk::DataDir() + L"\\teletouche.log");
    fk::log::Write(L"Teletouche starting");
    SetUnhandledExceptionFilter(CrashLogger);

    // If Teletouche crashes or hangs after running for at least a minute, Windows
    // starts it again (hidden in the tray).  Not used when the user exits normally.
    RegisterApplicationRestart(L"--tray", 0);

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_CLASSDC;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon         = LoadIconW(nullptr, IDI_APPLICATION);
    wc.lpszClassName = L"TeletoucheWnd";
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, L"TeletoucheWnd", L"Teletouche",
                                WS_OVERLAPPEDWINDOW, 100, 100, 1020, 720,
                                nullptr, nullptr, hInst, nullptr);

    if (!hwnd || !CreateDX11(hwnd)) {
        fk::log::Write(L"Window or D3D11 init failed");
        MessageBoxW(hwnd, L"Could not create the window (D3D11 init failed).", L"Teletouche",
                    MB_ICONERROR);
        CleanDX11();
        CloseHandle(hMutex);
        return 1;
    }
    g_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ImGui::StyleColorsDark();

    float dpi   = static_cast<float>(GetDpiForWindow(hwnd));
    float scale = dpi / 96.0f;
    fk::ui::Setup(scale);   // fonts and colours

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dCtx);
    g_dx11BackendUp = true;

    fk::tray::Init(hwnd, hInst);
    WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION);

    fk::App app(hwnd);
    g_app = &app;
    app.Init();

    if (!startHidden) ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    bool visible = !startHidden;
    bool deviceLostLogged = false;
    for (;;) {
        MSG msg;
        if (!visible) {
            if (GetMessageW(&msg, nullptr, 0, 0) <= 0) break;
            if (msg.message == WM_QUIT) break;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) goto done;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        } else {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) goto done;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }

        visible = IsWindowVisible(hwnd) != 0;
        if (!visible) continue;

        // No render target means the graphics device was lost (driver reset on wake or
        // unlock).  Rebuild it before drawing; until that works, just wait.
        if (!g_pRTV || !g_dx11BackendUp) {
            if (!deviceLostLogged) {
                fk::log::Write(L"Graphics device lost, rebuilding it");
                deviceLostLogged = true;
            }
            if (!RecreateDevice(hwnd)) {
                Sleep(500);
                continue;
            }
            fk::log::Write(L"Graphics device rebuilt");
            deviceLostLogged = false;
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        bool keepOpen = true;
        fk::ui::Draw(app, keepOpen);
        if (!keepOpen) {
            ImGui::EndFrame();
            DestroyWindow(hwnd);  // WM_DESTROY posts WM_QUIT
            continue;
        }

        ImGui::Render();

        const float clear[4] = {0.1f, 0.1f, 0.1f, 1.0f};
        g_pd3dCtx->OMSetRenderTargets(1, &g_pRTV, nullptr);
        g_pd3dCtx->ClearRenderTargetView(g_pRTV, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        HRESULT presentHr = g_pSwapChain->Present(1, 0);
        if (presentHr == DXGI_ERROR_DEVICE_REMOVED || presentHr == DXGI_ERROR_DEVICE_RESET) {
            // Drop the render target; the check before drawing rebuilds the device.
            g_pRTV->Release();
            g_pRTV = nullptr;
        }
        Sleep(10);
    }
done:
    fk::log::Write(L"Teletouche exiting");
    g_app = nullptr;
    app.Shutdown();
    fk::tray::Destroy();
    if (g_dx11BackendUp) ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanDX11();
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
    UnregisterClassW(L"TeletoucheWnd", hInst);
    CoUninitialize();
    CloseHandle(hMutex);
    fk::log::Write(L"Teletouche exiting");
    return 0;
}
