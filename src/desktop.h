#pragma once
#include <SDL.h>
#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <string>


class Desktop {
    SDL_Window* window = nullptr;
    NOTIFYICONDATAW icon{};
    UINT taskbar_restart = 0;
    bool installed = false;
    bool ensure_icon();
    static void hook(void*, void*, unsigned, Uint64, Sint64);
public:
    static constexpr UINT tray_message = WM_APP + 57;
    void init(SDL_Window*);
    ~Desktop();
    bool hide();
    void restore();
    void notify(const std::string& text);
    void sync(bool enabled);
    void compact(bool enabled);
    std::filesystem::path choose_csv();
};
