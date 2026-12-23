// win_main.cpp - Vanguard.exe: the Windows window (Win32 + Direct3D 11) around the same App that the
// automated tests drive. Order matters here: the Vanguard headers come first, the Windows headers after them,
// because windows.h defines macros
// (`small`, `near`, `far`, ...) that would break ordinary names in the headers above.
#ifdef _WIN32
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <memory>
#include <string>
#include <vector>
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"
#include "../app/controller.h"
#include "../core/config.h"
#include "../core/util.h"
#include "../core/version.h"
#include "../ui/picture.h"
#include "../ui/app.h"
#include "../ui/logo.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"
#include "win_audio.h"
#include "win_net.h"
#include "win_platform.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dwmapi.h>
#undef small  // (from rpcndr.h)

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "imm32.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam,
                                                             LPARAM lParam);

namespace {

const wchar_t kClass[] = L"VanguardWindow11";
// keeps its v11 name on purpose: v11 and v12 use the same data folder and must not run at the same time
const wchar_t kMutexName[] = L"Local\\Vanguard.v11.SingleInstance";
// "a second copy was started: come to the front"
const UINT kWakeUp = WM_APP + 1;
// smallest window, in logical pixels
const float kMinW = 900.f, kMinH = 600.f;

// keeps the version marker inside the exe
volatile const char* g_versionKeep = nullptr;

template <class T>
void Release(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

struct Gfx {
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    IDXGISwapChain* sc = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    bool occluded = false;
    // profile pictures
    std::vector<ID3D11ShaderResourceView*> pictures;
};

struct State {
    HWND hwnd = nullptr;
    Gfx gfx;
    // window pixels per logical pixel (DPI)
    float scale = 1.f;
    // set by WM_DPICHANGED, applied between frames
    float wantScale = 1.f;
    bool ready = false, inFrame = false, minimized = false, quit = false;
    bool fullscreen = false;
    WINDOWPLACEMENT placement = {};
    LONG_PTR windowedStyle = 0;
    UINT resizeW = 0, resizeH = 0;
    vg::App* app = nullptr;
    vg::Controller* ctl = nullptr;
    char crashPath[MAX_PATH * 2] = {0};
};

State g;

// Direct3D
bool CreateTarget() {
    ID3D11Texture2D* back = nullptr;
    if (FAILED(g.gfx.sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back)) || !back)
        return false;
    HRESULT hr = g.gfx.dev->CreateRenderTargetView(back, nullptr, &g.gfx.rtv);
    back->Release();
    return SUCCEEDED(hr);
}

void DropTarget() {
    Release(g.gfx.rtv);
}

bool CreateDevice(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd;
    ZeroMemory(&sd, sizeof sd);
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = 0;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[2] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got;
    HRESULT hr =
        D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                                      D3D11_SDK_VERSION, &sd, &g.gfx.sc, &g.gfx.dev, &got, &g.gfx.ctx);
    // no usable graphics card or driver: the software renderer always works
    if (FAILED(hr))
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2,
                                           D3D11_SDK_VERSION, &sd, &g.gfx.sc, &g.gfx.dev, &got, &g.gfx.ctx);
    if (FAILED(hr))
        return false;
    // F11 is ours: stop Alt+Enter from starting DXGI's own fullscreen
    IDXGIFactory* factory = nullptr;
    if (SUCCEEDED(g.gfx.sc->GetParent(__uuidof(IDXGIFactory), (void**)&factory)) && factory) {
        factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
        factory->Release();
    }
    return CreateTarget();
}

ImTextureID MakePicture(const unsigned char* pixels, int w, int h) {
    D3D11_TEXTURE2D_DESC td;
    ZeroMemory(&td, sizeof td);
    td.Width = (UINT)w;
    td.Height = (UINT)h;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data;
    ZeroMemory(&data, sizeof data);
    data.pSysMem = pixels;
    data.SysMemPitch = (UINT)w * 4;
    ID3D11Texture2D* tex = nullptr;
    ID3D11ShaderResourceView* view = nullptr;
    if (!g.gfx.dev || FAILED(g.gfx.dev->CreateTexture2D(&td, &data, &tex)))
        return 0;
    HRESULT hr = g.gfx.dev->CreateShaderResourceView(tex, nullptr, &view);
    tex->Release();
    if (FAILED(hr))
        return 0;
    g.gfx.pictures.push_back(view);
    return (ImTextureID)view;
}

void DropDevice() {
    for (ID3D11ShaderResourceView* p : g.gfx.pictures)
        p->Release();
    g.gfx.pictures.clear();
    vg::ForgetPictures();
    DropTarget();
    Release(g.gfx.sc);
    Release(g.gfx.ctx);
    Release(g.gfx.dev);
}

void ResizeBuffers(UINT w, UINT h) {
    if (!g.gfx.sc || w == 0 || h == 0)
        return;
    DropTarget();
    g.gfx.sc->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0);
    CreateTarget();
}

// Fonts
void RebuildFonts(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    ImGui_ImplDX11_InvalidateDeviceObjects();
    io.Fonts->Clear();
    vg::LoadFonts(scale);
    ImGui_ImplDX11_CreateDeviceObjects();
}

// Window helpers
// the size of a window frame depends on the screen's DPI; AdjustWindowRectExForDpi (Windows 10 1607+) knows,
// the old call does not
BOOL AdjustForDpi(RECT* r, DWORD style, DWORD exStyle, float scale) {
    typedef BOOL(WINAPI * Fn)(LPRECT, DWORD, BOOL, DWORD, UINT);
    static Fn fn = reinterpret_cast<Fn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi")));
    return fn ? fn(r, style, FALSE, exStyle, (UINT)std::lround(96.f * scale))
              : AdjustWindowRectEx(r, style, FALSE, exStyle);
}

COLORREF ColourOf(ImU32 c) {
    return RGB((c >> IM_COL32_R_SHIFT) & 255, (c >> IM_COL32_G_SHIFT) & 255, (c >> IM_COL32_B_SHIFT) & 255);
}

// the V in the colours of the theme
HICON MakeIcon(int size) {
    std::vector<unsigned char> px =
        vg::LogoPixels(size, vg::col::accentHi, vg::col::accent, vg::col::accentDim);
    // Windows wants blue first
    for (size_t i = 0; i < px.size(); i += 4)
        std::swap(px[i], px[i + 2]);
    std::vector<unsigned char> mask((size_t)((size + 15) / 16 * 2 * size), 0);
    ICONINFO ii;
    ZeroMemory(&ii, sizeof ii);
    ii.fIcon = TRUE;
    ii.hbmColor = CreateBitmap(size, size, 1, 32, px.data());
    ii.hbmMask = CreateBitmap(size, size, 1, 1, mask.data());
    HICON icon = ii.hbmColor && ii.hbmMask ? CreateIconIndirect(&ii) : nullptr;
    if (ii.hbmColor)
        DeleteObject(ii.hbmColor);
    if (ii.hbmMask)
        DeleteObject(ii.hbmMask);
    return icon;
}

void SetIcon(HWND hwnd, WPARAM which, int size) {
    HICON icon = MakeIcon(size);
    if (!icon)
        return;
    // the old one is ours only from the second time on; the first came from the exe
    static HICON ours[2] = {nullptr, nullptr};
    SendMessageW(hwnd, WM_SETICON, which, (LPARAM)icon);
    if (ours[which])
        DestroyIcon(ours[which]);
    ours[which] = icon;
}

/// the bar at the top and the icon follow the theme
void StyleWindow(HWND hwnd) {
    // dark title bar (Windows 10 20H1 and later) and, on Windows 11, a title bar in the app's own colour.
    // Older Windows just ignores these.
    BOOL dark = TRUE;
    if (FAILED(DwmSetWindowAttribute(hwnd, 20, &dark, sizeof dark)))
        DwmSetWindowAttribute(hwnd, 19, &dark, sizeof dark);
    COLORREF caption = ColourOf(vg::Mix(vg::col::sidebar, vg::col::accentDim, 0.35f)),
             text = ColourOf(vg::col::text), border = ColourOf(vg::col::border);
    // DWMWA_CAPTION_COLOR
    DwmSetWindowAttribute(hwnd, 35, &caption, sizeof caption);
    // DWMWA_TEXT_COLOR
    DwmSetWindowAttribute(hwnd, 36, &text, sizeof text);
    // DWMWA_BORDER_COLOR
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof border);
    SetIcon(hwnd, ICON_SMALL, GetSystemMetrics(SM_CXSMICON));
    SetIcon(hwnd, ICON_BIG, std::max(48, GetSystemMetrics(SM_CXICON)));
}

void SetFullscreen(bool on) {
    if (on == g.fullscreen || !g.hwnd)
        return;
    if (on) {
        g.placement.length = sizeof g.placement;
        GetWindowPlacement(g.hwnd, &g.placement);
        g.windowedStyle = GetWindowLongPtrW(g.hwnd, GWL_STYLE);
        MONITORINFO mi;
        ZeroMemory(&mi, sizeof mi);
        mi.cbSize = sizeof mi;
        if (!GetMonitorInfoW(MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTONEAREST), &mi))
            return;
        SetWindowLongPtrW(g.hwnd, GWL_STYLE, g.windowedStyle & ~(LONG_PTR)WS_OVERLAPPEDWINDOW);
        SetWindowPos(g.hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrW(g.hwnd, GWL_STYLE, g.windowedStyle);
        SetWindowPlacement(g.hwnd, &g.placement);
        SetWindowPos(g.hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    g.fullscreen = on;
}

// One frame
enum class Frame { Done, Skipped, Lost };

Frame RenderFrame(vg::Controller& ctl) {
    if (!g.gfx.dev)
        return Frame::Lost;
    if (!g.gfx.rtv && !CreateTarget())
        return Frame::Skipped;
    if (g.wantScale != g.scale) {
        g.scale = g.wantScale;
        RebuildFonts(g.scale);
    }
    ImGuiIO& io = ImGui::GetIO();
    ImGui_ImplWin32_SetUiScale(g.scale);
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    // everything is laid out in logical pixels; the screen has `scale` times as many
    io.DisplayFramebufferScale = ImVec2(g.scale, g.scale);
    if (io.DisplaySize.x < 8.f || io.DisplaySize.y < 8.f)
        return Frame::Skipped;
    g.inFrame = true;
    ImGui::NewFrame();
    g.app->Frame(io.DisplaySize);
    if (ImGui::IsKeyPressed(ImGuiKey_F11, false))
        ctl.async(
            "app.setCfg",
            vg::jobj({{"key", "window.fullscreen"}, {"value", !ctl.config().flag("window.fullscreen")}}),
            nullptr);
    ImGui::Render();
    g.inFrame = false;
    const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    const float clear[4] = {bg.x, bg.y, bg.z, 1.f};
    g.gfx.ctx->OMSetRenderTargets(1, &g.gfx.rtv, nullptr);
    g.gfx.ctx->ClearRenderTargetView(g.gfx.rtv, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    // waits for the screen: about 60 frames a second, no tearing
    HRESULT hr = g.gfx.sc->Present(1, 0);
    g.gfx.occluded = hr == DXGI_STATUS_OCCLUDED;
    return (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) ? Frame::Lost : Frame::Done;
}

// Messages
LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (g.ready && ImGui_ImplWin32_WndProcHandler(h, m, w, l))
        return TRUE;
    switch (m) {
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mm = (MINMAXINFO*)l;
            RECT r = {0, 0, (LONG)std::lround(kMinW * g.scale), (LONG)std::lround(kMinH * g.scale)};
            AdjustForDpi(&r, (DWORD)GetWindowLongPtrW(h, GWL_STYLE), (DWORD)GetWindowLongPtrW(h, GWL_EXSTYLE),
                         g.scale);
            mm->ptMinTrackSize.x = r.right - r.left;
            mm->ptMinTrackSize.y = r.bottom - r.top;
            return 0;
        }
        case WM_SIZE:
            if (w == SIZE_MINIMIZED) {
                g.minimized = true;
                return 0;
            }
            g.minimized = false;
            g.resizeW = LOWORD(l);
            g.resizeH = HIWORD(l);
            return 0;
        case WM_SYSCOMMAND:
            // Alt alone must not open a window menu
            if ((w & 0xFFF0) == SC_KEYMENU)
                return 0;
            break;
        case WM_DPICHANGED: {
            g.wantScale = std::max(0.5f, (float)HIWORD(w) / 96.f);
            const RECT* r = (const RECT*)l;
            if (r)
                SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        // the window is inside the system's own drag loop: keep drawing from a timer
        case WM_ENTERSIZEMOVE:
            SetTimer(h, 1, 15, nullptr);
            return 0;
        case WM_EXITSIZEMOVE:
            KillTimer(h, 1);
            return 0;
        case WM_TIMER:
            if (w == 1 && g.ready && !g.inFrame && g.ctl && g.gfx.dev) {
                if (g.resizeW != 0 && g.resizeH != 0) {
                    ResizeBuffers(g.resizeW, g.resizeH);
                    g.resizeW = g.resizeH = 0;
                }
                RenderFrame(*g.ctl);
            }
            return 0;
        // everything is painted by Direct3D; no flicker
        case WM_ERASEBKGND:
            return 1;
        case kWakeUp:
            if (IsIconic(h))
                ShowWindow(h, SW_RESTORE);
            SetForegroundWindow(h);
            return 0;
        case WM_CLOSE:
            g.quit = true;
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(h, m, w, l);
}

// If something goes badly wrong, leave a note in the data folder
LONG WINAPI CrashNote(EXCEPTION_POINTERS* ep) {
    if (g.crashPath[0] && ep && ep->ExceptionRecord) {
        char text[512];
        int n = std::snprintf(text, sizeof text,
                              "Vanguard %s crashed.\r\nException code: 0x%08lX\r\nAddress: %p\r\n",
                              VG_VERSION, (unsigned long)ep->ExceptionRecord->ExceptionCode,
                              ep->ExceptionRecord->ExceptionAddress);
        HANDLE f = CreateFileA(g.crashPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                               nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD wrote = 0;
            if (n > 0)
                WriteFile(f, text, (DWORD)n, &wrote, nullptr);
            CloseHandle(f);
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void Alert(const std::string& text) {
    MessageBoxW(nullptr, vg::winplat::toWide(text).c_str(), L"Vanguard", MB_OK | MB_ICONERROR);
}

// The program
int Run(HINSTANCE inst, bool restarted) {
    // one copy at a time: a second start just brings the first one to the front
    HANDLE mutex = CreateMutexW(nullptr, FALSE, kMutexName);
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        // we were started by the old copy, which is still closing
        if (restarted) {
            for (int i = 0; i < 100; i++) {
                Sleep(100);
                CloseHandle(mutex);
                mutex = CreateMutexW(nullptr, FALSE, kMutexName);
                if (mutex && GetLastError() != ERROR_ALREADY_EXISTS)
                    break;
            }
        }
        if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND other = FindWindowW(kClass, nullptr);
            if (other)
                PostMessageW(other, kWakeUp, 0, 0);
            CloseHandle(mutex);
            return 0;
        }
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    // (the manifest asks for this too; this covers a missing manifest)
    ImGui_ImplWin32_EnableDpiAwareness();
    g_versionKeep = vg::versionMarker();

    // before the settings are read
    vg::winplat::installSecretBackend();
    std::string data = vg::dataDir();
    vg::makeDirs(data);
    std::snprintf(g.crashPath, sizeof g.crashPath, "%s", vg::pathJoin(data, "crash.txt").c_str());
    SetUnhandledExceptionFilter(CrashNote);

    std::unique_ptr<vg::Net> net = vg::makeWinNet();
    vg::Config cfg;
    vg::Platform plat;
    vg::winplat::fillPlatform(plat);
    vg::ControllerOptions opt;
    opt.askSignIn = true;
    opt.engine.openAudio = vg::winplat::openMusicFile;
    std::unique_ptr<vg::Controller> ctl(new vg::Controller(net.get(), &cfg, cfg.dir, plat, opt));

    // the saved look, so the window opens in the right colours
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    if (!vg::ApplyTheme(cfg.str("ui.theme").c_str()))
        vg::ApplyTheme("crimson");
    vg::ApplyShape(cfg.str("ui.shape").c_str());

    // The window
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), 0);
    // IDC_ARROW
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    // no white flash while the window opens
    wc.hbrBackground = CreateSolidBrush(ColourOf(vg::col::bg));
    wc.lpszClassName = kClass;
    if (!RegisterClassExW(&wc)) {
        Alert("Vanguard could not create its window.");
        return 1;
    }

    POINT origin = {0, 0};
    HMONITOR mon = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    float firstScale = ImGui_ImplWin32_GetDpiScaleForMonitor(mon);
    g.scale = g.wantScale = firstScale >= 0.5f ? firstScale : 1.f;
    MONITORINFO mi;
    ZeroMemory(&mi, sizeof mi);
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(mon, &mi);
    float workW = (float)(mi.rcWork.right - mi.rcWork.left),
          workH = (float)(mi.rcWork.bottom - mi.rcWork.top);
    float lw = (float)cfg.num("window.width", 1180), lh = (float)cfg.num("window.height", 760);
    lw = std::max(kMinW, std::min(lw, 4000.f));
    lh = std::max(kMinH, std::min(lh, 3000.f));
    RECT frame = {0, 0, (LONG)std::lround(lw * g.scale), (LONG)std::lround(lh * g.scale)};
    const DWORD style = WS_OVERLAPPEDWINDOW;
    AdjustForDpi(&frame, style, 0, g.scale);
    int ww = frame.right - frame.left, wh = frame.bottom - frame.top;
    // never bigger than the screen
    ww = std::min(ww, (int)workW - 20);
    wh = std::min(wh, (int)workH - 20);
    int wx = mi.rcWork.left + ((int)workW - ww) / 2, wy = mi.rcWork.top + ((int)workH - wh) / 2;
    g.hwnd = CreateWindowExW(0, kClass, L"Vanguard", style, wx, wy, ww, wh, nullptr, nullptr, inst, nullptr);
    if (!g.hwnd) {
        Alert("Vanguard could not create its window.");
        return 1;
    }
    StyleWindow(g.hwnd);
    vg::winplat::setDialogOwner(g.hwnd);

    if (!CreateDevice(g.hwnd)) {
        Alert(
            "Vanguard could not start the graphics system (Direct3D 11).\n\nUpdate your graphics driver or Windows and try again.");
        DestroyWindow(g.hwnd);
        return 1;
    }

    ImGuiIO& io = ImGui::GetIO();
    // Vanguard keeps its own settings; no imgui.ini next to the exe
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    vg::LoadFonts(g.scale);
    ImGui_ImplWin32_Init(g.hwnd);
    ImGui_ImplDX11_Init(g.gfx.dev, g.gfx.ctx);

    std::unique_ptr<vg::App> app(new vg::App(*ctl));
    app->Init();
    g.app = app.get();
    vg::MakeTexture = MakePicture;
    ImU32 lastAccent = vg::col::accent;
    g.ctl = ctl.get();
    g.ready = true;

    if (cfg.flag("window.fullscreen"))
        SetFullscreen(true);
    // shown only now, so the first thing seen is the finished window
    ShowWindow(g.hwnd, SW_SHOWNORMAL);
    UpdateWindow(g.hwnd);

    // The loop
    while (!g.quit) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT)
                g.quit = true;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (g.quit)
            break;
        if (g.minimized || IsIconic(g.hwnd)) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
            continue;
        }
        // covered by other windows: just check now and then
        if (g.gfx.occluded) {
            if (g.gfx.sc->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) {
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 60, QS_ALLINPUT);
                continue;
            }
            g.gfx.occluded = false;
        }
        if (g.resizeW != 0 && g.resizeH != 0) {
            ResizeBuffers(g.resizeW, g.resizeH);
            g.resizeW = g.resizeH = 0;
        }
        // in the background: about 25 frames a second is plenty
        if (GetForegroundWindow() != g.hwnd)
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 40, QS_ALLINPUT);
        Frame fr = RenderFrame(*ctl);
        if (fr == Frame::Skipped)
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 30, QS_ALLINPUT);
        if (fr == Frame::Lost) {
            // the graphics device was lost (driver update, GPU reset): build a new one and carry on
            ImGui_ImplDX11_Shutdown();
            DropDevice();
            if (!CreateDevice(g.hwnd) || !ImGui_ImplDX11_Init(g.gfx.dev, g.gfx.ctx)) {
                Alert(
                    "The graphics device was lost and could not be restarted. Please start Vanguard again.");
                break;
            }
            RebuildFonts(g.scale);
        }
        if (vg::col::accent != lastAccent) {
            lastAccent = vg::col::accent;
            StyleWindow(g.hwnd);
        }
        // the Settings switch and F11 both end up here
        bool wantFull = cfg.flag("window.fullscreen");
        if (wantFull != g.fullscreen)
            SetFullscreen(wantFull);
        if (app->QuitRequested())
            g.quit = true;
    }

    // Leaving: remember the window size, then stop everything in order
    if (!g.fullscreen && !IsIconic(g.hwnd) && !IsZoomed(g.hwnd)) {
        RECT rc;
        if (GetClientRect(g.hwnd, &rc) && g.scale > 0.f) {
            cfg.set("window.width", (long long)std::lround((rc.right - rc.left) / g.scale), false);
            cfg.set("window.height", (long long)std::lround((rc.bottom - rc.top) / g.scale), false);
            cfg.save();
        }
    }
    // the window is gone at once; stopping the bot may take a moment
    ShowWindow(g.hwnd, SW_HIDE);
    g.ready = false;
    g.app = nullptr;
    g.ctl = nullptr;
    app.reset();
    ctl->shutdown();
    ctl.reset();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    DropDevice();
    vg::winplat::setDialogOwner(nullptr);
    DestroyWindow(g.hwnd);
    g.hwnd = nullptr;
    UnregisterClassW(kClass, inst);
    if (wc.hbrBackground)
        DeleteObject(wc.hbrBackground);
    net.reset();
    if (mutex)
        CloseHandle(mutex);
    CoUninitialize();
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    bool restarted = cmdLine && std::wcsstr(cmdLine, L"--restarted") != nullptr;
    try {
        return Run(inst, restarted);
    } catch (const std::exception& e) {
        Alert(std::string("Vanguard hit a problem and has to close:\n\n") + e.what());
    } catch (...) {
        Alert("Vanguard hit an unknown problem and has to close.");
    }
    return 1;
}
#endif  // _WIN32
