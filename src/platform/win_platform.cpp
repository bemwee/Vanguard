// win_platform.cpp - file dialogs, opening links and folders, restarting, and protecting secrets with the
// Windows account (DPAPI).
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "win_platform.h"
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>
#include "winrules.h"
#include "../core/config.h"
#include "../core/util.h"
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <commdlg.h>
#include <wincrypt.h>
#include <dpapi.h>
#include <wincodec.h>

#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace vg {
namespace winplat {

std::wstring toWide(const std::string& s) {
    if (s.empty())
        return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0)
        return std::wstring();
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string toUtf8(const std::wstring& w) {
    if (w.empty())
        return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        return std::string();
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

namespace {

HWND g_owner = nullptr;

// the same on every protect/unprotect call; it only makes the encrypted text useless to other programs that
// call DPAPI without it never change this: tokens saved by v11 could not be read any more
const char kEntropy[] = "Vanguard v11 settings";

bool dpapiProtect(const std::string& plain, std::string& cipher) {
    if (plain.size() > 0x7FFFFFFFu)
        return false;
    DATA_BLOB in;
    in.cbData = (DWORD)plain.size();
    in.pbData = (BYTE*)plain.data();
    DATA_BLOB ent;
    ent.cbData = (DWORD)(sizeof kEntropy - 1);
    ent.pbData = (BYTE*)kEntropy;
    DATA_BLOB out;
    out.cbData = 0;
    out.pbData = nullptr;
    if (!CryptProtectData(&in, L"Vanguard", &ent, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return false;
    cipher.assign((const char*)out.pbData, (size_t)out.cbData);
    LocalFree(out.pbData);
    return true;
}

bool dpapiUnprotect(const std::string& cipher, std::string& plain) {
    if (cipher.empty() || cipher.size() > 0x7FFFFFFFu)
        return false;
    DATA_BLOB in;
    in.cbData = (DWORD)cipher.size();
    in.pbData = (BYTE*)cipher.data();
    DATA_BLOB ent;
    ent.cbData = (DWORD)(sizeof kEntropy - 1);
    ent.pbData = (BYTE*)kEntropy;
    DATA_BLOB out;
    out.cbData = 0;
    out.pbData = nullptr;
    if (!CryptUnprotectData(&in, nullptr, &ent, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return false;
    plain.assign((const char*)out.pbData, (size_t)out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}

bool shellOpen(const std::string& what) {
    HINSTANCE r = ShellExecuteW(g_owner, L"open", toWide(what).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return (INT_PTR)r > 32;
}

std::string runDialog(bool save, const std::string& title, const std::string& spec,
                      const std::string& suggested) {
    std::wstring filter = winrules::dialogFilter(spec);
    std::wstring wtitle = toWide(title);
    std::vector<wchar_t> file(32768, L'\0');
    std::wstring sug = toWide(suggested);
    // a suggested name, never a path: strip folders and characters Windows rejects
    for (size_t i = 0; i < sug.size() && i + 1 < file.size(); i++) {
        wchar_t c = sug[i];
        if (c == L'\\' || c == L'/' || c == L':' || c == L'*' || c == L'?' || c == L'"' || c == L'<' ||
            c == L'>' || c == L'|' || c < 32)
            c = L'_';
        file[i] = c;
    }
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = g_owner;
    ofn.lpstrFilter = filter.c_str();
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = file.data();
    ofn.nMaxFile = (DWORD)file.size();
    ofn.lpstrTitle = wtitle.empty() ? nullptr : wtitle.c_str();
    // "*.json" -> "json": added when the person types a name without one
    std::wstring defExt;
    {
        size_t star = spec.find("*.");
        if (star != std::string::npos) {
            for (size_t i = star + 2; i < spec.size() && std::isalnum((unsigned char)spec[i]); i++)
                defExt.push_back((wchar_t)spec[i]);
        }
    }
    if (save && !defExt.empty() && defExt != L"*")
        ofn.lpstrDefExt = defExt.c_str();
    ofn.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_PATHMUSTEXIST |
                (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    // cancelled (or the dialog could not open)
    if (!ok)
        return std::string();
    return toUtf8(std::wstring(file.data()));
}

std::string moduleExePath() {
    std::vector<wchar_t> buf(1024, L'\0');
    // grow until the long path fits
    for (int i = 0; i < 6; i++) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
        if (n == 0)
            return std::string();
        if (n < buf.size() - 1)
            return toUtf8(std::wstring(buf.data(), n));
        buf.resize(buf.size() * 2, L'\0');
    }
    return std::string();
}

bool startAgain(const std::string& exe) {
    if (exe.empty())
        return false;
    std::wstring wexe = toWide(exe);
    std::wstring cmd = L"\"" + wexe + L"\" --restarted";
    std::wstring dir = toWide(dirName(exe));
    STARTUPINFOW si;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof pi);
    std::vector<wchar_t> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back(L'\0');
    if (!CreateProcessW(wexe.c_str(), mutableCmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        dir.empty() ? nullptr : dir.c_str(), &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

template <class T>
struct Com {
    T* p = nullptr;

    ~Com() {
        if (p)
            p->Release();
    }

    T** operator&() { return &p; }

    T* operator->() { return p; }
};

// Windows' own picture reader: PNG, JPEG, GIF and WebP. Cuts the middle out when the shape is different.
bool decodeImage(const std::string& file, int w, int h, std::string& pixels) {
    Com<IWICImagingFactory> wic;
    Com<IWICStream> stream;
    Com<IWICBitmapDecoder> decoder;
    Com<IWICBitmapFrameDecode> frame;
    Com<IWICBitmapClipper> middle;
    Com<IWICBitmapScaler> scaler;
    Com<IWICFormatConverter> rgba;
    UINT fw = 0, fh = 0;
    if (FAILED(
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory((BYTE*)file.data(), (DWORD)file.size())) ||
        FAILED(wic->CreateDecoderFromStream(stream.p, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&fw, &fh)) || !fw || !fh)
        return false;
    WICRect cut = {0, 0, (INT)fw, (INT)fh};
    if ((double)fw * h > (double)fh * w)
        cut.Width = std::max(1, (INT)((double)fh * w / h));
    else
        cut.Height = std::max(1, (INT)((double)fw * h / w));
    cut.X = ((INT)fw - cut.Width) / 2;
    cut.Y = ((INT)fh - cut.Height) / 2;
    pixels.resize((size_t)w * h * 4);
    return SUCCEEDED(wic->CreateBitmapClipper(&middle)) && SUCCEEDED(middle->Initialize(frame.p, &cut)) &&
           SUCCEEDED(wic->CreateBitmapScaler(&scaler)) &&
           SUCCEEDED(scaler->Initialize(middle.p, (UINT)w, (UINT)h, WICBitmapInterpolationModeFant)) &&
           SUCCEEDED(wic->CreateFormatConverter(&rgba)) &&
           SUCCEEDED(rgba->Initialize(scaler.p, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                      nullptr, 0, WICBitmapPaletteTypeCustom)) &&
           SUCCEEDED(rgba->CopyPixels(nullptr, (UINT)w * 4, (UINT)pixels.size(), (BYTE*)&pixels[0]));
}

std::string runFolderDialog(const std::string& title) {
    Com<IFileOpenDialog> dlg;
    Com<IShellItem> item;
    FILEOPENDIALOGOPTIONS opts = 0;
    PWSTR path = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))) ||
        FAILED(dlg->GetOptions(&opts)) ||
        FAILED(dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR)) ||
        FAILED(dlg->SetTitle(toWide(title).c_str())) || FAILED(dlg->Show(g_owner)) ||
        FAILED(dlg->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        return "";
    std::string out = toUtf8(path);
    CoTaskMemFree(path);
    return out;
}

}  // namespace

std::string exePath() {
    return moduleExePath();
}

void installSecretBackend() {
    SecretBackend b;
    b.protect = dpapiProtect;
    b.unprotect = dpapiUnprotect;
    setSecretBackend(b);
}

void setDialogOwner(void* hwnd) {
    g_owner = (HWND)hwnd;
}

void fillPlatform(Platform& p) {
    p.exePath = exePath();
    p.exeDir = dirName(p.exePath);
    p.openUrl = [](const std::string& url) {
        return winrules::urlAllowed(url) && shellOpen(url);
    };
    p.openPath = [](const std::string& path) {
        return winrules::pathOpenAllowed(path) && shellOpen(path);
    };
    p.pickFile = [](const std::string& title, const std::string& filter) {
        return runDialog(false, title, filter, "");
    };
    p.saveFile = [](const std::string& title, const std::string& name) {
        // the filter follows the suggested name's extension ("backup.json" -> *.json)
        size_t dot = name.find_last_of('.');
        std::string spec = dot == std::string::npos ? "*.*" : "*" + name.substr(dot);
        return runDialog(true, title, spec, name);
    };
    p.pickFolder = runFolderDialog;
    p.decodeImage = decodeImage;
    p.restart = [](const std::string& exe) {
        return startAgain(exe);
    };
}

}  // namespace winplat
}  // namespace vg
#endif  // _WIN32
