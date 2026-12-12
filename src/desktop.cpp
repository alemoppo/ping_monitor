#include "desktop.h"
#include <SDL_syswm.h>
#include <commdlg.h>

void Desktop::init(SDL_Window* w) {
    SDL_SysWMinfo info{};
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(w,&info)) return;
    window = w;
    icon.cbSize = sizeof icon;
    icon.hWnd = info.info.win.window;
    icon.uID = 1;
    icon.uCallbackMessage = tray_message;
    icon.hIcon = reinterpret_cast<HICON>(SendMessageW(icon.hWnd,WM_GETICON,ICON_SMALL,0));
    if (!icon.hIcon) icon.hIcon = LoadIconW(nullptr,MAKEINTRESOURCEW(32512));
    wcscpy(icon.szTip,L"Ping Monitor - clic per ripristinare");
    taskbar_restart = RegisterWindowMessageW(L"TaskbarCreated");
    SDL_SetWindowsMessageHook(hook,this);
}
bool Desktop::ensure_icon() {
    if (!window || installed) return installed;
    icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    installed = Shell_NotifyIconW(NIM_ADD,&icon);
    return installed;
}
void Desktop::sync(bool enabled) {
    if (enabled) ensure_icon();
    else if (installed) {
        Shell_NotifyIconW(NIM_DELETE,&icon);
        installed = false;
    }
}
Desktop::~Desktop() {
    if (window) SDL_SetWindowsMessageHook(nullptr,nullptr);
    sync(false);
}
bool Desktop::hide() {
    if (!ensure_icon()) return false;
    SDL_HideWindow(window);
    return true;
}
void Desktop::restore() {
    if (!window) return;
    SDL_RestoreWindow(window);
    SDL_ShowWindow(window);
    if (!IsWindowVisible(icon.hWnd) || IsIconic(icon.hWnd))
        ShowWindow(icon.hWnd,SW_RESTORE);
    SDL_RaiseWindow(window);
}
void Desktop::hook(void* ctx,void* hwnd,unsigned msg,Uint64,Sint64 lparam) {
    auto& d = *static_cast<Desktop*>(ctx);
    if (hwnd != d.icon.hWnd) return;
    if (msg==tray_message && (lparam==WM_LBUTTONUP || lparam==WM_RBUTTONUP ||
                          lparam==NIN_BALLOONUSERCLICK)) d.restore();
    if (d.taskbar_restart && msg==d.taskbar_restart && d.installed) {
        d.installed = false;
        if (!d.ensure_icon()) d.restore();
    }
}
void Desktop::notify(const std::string& text) {
    if (!ensure_icon()) return;
    icon.uFlags = NIF_INFO;
    icon.dwInfoFlags = NIIF_INFO;
    wcscpy(icon.szInfoTitle,L"Ping Monitor");
    MultiByteToWideChar(CP_UTF8,0,text.c_str(),-1,icon.szInfo,256);
    Shell_NotifyIconW(NIM_MODIFY,&icon);
}
void Desktop::compact(bool enabled) {
    if (!window) return;
    static int width=1200,height=900;
    if (enabled) SDL_GetWindowSize(window,&width,&height);
    SDL_SetWindowMinimumSize(window,enabled?400:900,enabled?160:560);
    SDL_SetWindowSize(window,enabled?560:width,enabled?240:height);
    SDL_SetWindowAlwaysOnTop(window,enabled ? SDL_TRUE : SDL_FALSE);
}
std::filesystem::path Desktop::choose_csv() {
    wchar_t file[4096]{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = icon.hWnd;
    dialog.lpstrFilter = L"Sessioni Ping Monitor (*.csv)\0*.csv\0\0";
    dialog.lpstrFile = file;
    dialog.nMaxFile = 4096;
    dialog.lpstrInitialDir = L"sessions";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog)) return file;
    return {};
}
