#define SDL_MAIN_HANDLED
#include "app.h"
#include <SDL_opengl.h>
#include "imgui_impl_sdl2.h"
#include "imgui_impl_opengl3.h"
#include "icon_data.h"
#include <SDL_syswm.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#ifdef MONITOR_SMOKE_TEST
#include "../tests/smoke.h"
#endif

static auto get_window_dpi() {
    auto user32 = GetModuleHandleW(L"user32.dll");
    auto address = user32 ? GetProcAddress(user32,"GetDpiForWindow") : nullptr;
    UINT (WINAPI* get_dpi)(HWND) = nullptr;
    static_assert(sizeof(get_dpi)==sizeof(address));
    std::memcpy(&get_dpi,&address,sizeof(get_dpi));
    return get_dpi;
}

static float window_scale(SDL_Window* window) {
    static const auto get_dpi = get_window_dpi();
    SDL_SysWMinfo info{};
    SDL_VERSION(&info.version);
    if (get_dpi && SDL_GetWindowWMInfo(window,&info)) {
        UINT dpi = get_dpi(info.info.win.window);
        if (dpi) return std::clamp(dpi / 96.0f,1.0f,3.0f);
    }
    int display = SDL_GetWindowDisplayIndex(window);
    float dpi = 0;
    if (display >= 0 && SDL_GetDisplayDPI(display,&dpi,nullptr,nullptr)==0 && dpi >= 96)
        return std::clamp(dpi / 96.0f,1.0f,3.0f);
    return 1.0f;
}

static void theme(bool dark, float scale, const ImGuiStyle& base) {
    ImGui::GetStyle() = base;
    if (dark) ImGui::StyleColorsDark();
    else ImGui::StyleColorsLight();
    auto& style = ImGui::GetStyle();
    style.FrameRounding = 4;
    style.PopupRounding = 6;
    style.WindowPadding = {14,14};
    style.FramePadding = {8,5};
    style.ItemSpacing = {8,6};
    if (dark) {
        style.Colors[ImGuiCol_WindowBg] = {.075f,.10f,.15f,1};
        style.Colors[ImGuiCol_Button] = {.14f,.25f,.37f,1};
        style.Colors[ImGuiCol_FrameBg] = {.12f,.18f,.25f,1};
        style.Colors[ImGuiCol_CheckMark] = {.26f,.84f,.72f,1};
    }
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
}

static void run(SDL_Window* window,App& app) {
    app.desktop.init(window);
    bool dark = app.cfg.dark_mode;
    float scale = window_scale(window);
    const ImGuiStyle base_style = ImGui::GetStyle();
    theme(dark,scale,base_style);
    if (app.cfg.auto_start) {
        int n = app.cfg.target_count;
        for (int i=0;i<n;++i) app.resolve(i);
    }
    bool quit = false, draw = true, check_dpi = false;
    Uint64 next = 0, save_at = 0;
    int extra = 2;
    while (!quit) {
#ifdef MONITOR_SMOKE_TEST
        if (smoke_step(window,app)) break;
#endif
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL2_ProcessEvent(&e);
            if (e.type == SDL_QUIT || (e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_CLOSE))
                quit = true;
            if (e.type==SDL_WINDOWEVENT && e.window.windowID==SDL_GetWindowID(window)) {
                switch (e.window.event) {
                    case SDL_WINDOWEVENT_MINIMIZED:
                        if (app.cfg.tray) app.desktop.hide();
                        break;
                    case SDL_WINDOWEVENT_MOVED:
                    case SDL_WINDOWEVENT_SIZE_CHANGED:
                    case SDL_WINDOWEVENT_DISPLAY_CHANGED:
                    case SDL_WINDOWEVENT_RESTORED:
                    case SDL_WINDOWEVENT_SHOWN:
                        check_dpi = true;
                        break;
                }
            }
            if (e.type!=SDL_SYSWMEVENT) {
                draw = true;
                extra = 2; // ImGui may defer the release event or a tooltip to a later frame.
            }
        }
        if (quit) break;
        bool new_data = app.update();
        Uint64 now = SDL_GetTicks64();
        // A short grace period combines near-simultaneous replies into one redraw.
        // Input can still wake the window at the normal interactive frame rate.
        if (new_data && !draw && !extra)
            next = std::max(next,now+(app.cfg.low_power ? 200 : 32));
        draw |= new_data;
        bool hidden = SDL_GetWindowFlags(window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED);
        if (app.dirty && !save_at) save_at = now+500;
        if (save_at && now>=save_at) { app.save(); save_at=0; draw=true; }
        if (!hidden && (draw || extra) && now>=next) {
            float current_scale = check_dpi ? window_scale(window) : scale;
            check_dpi = false;
            if (dark!=app.cfg.dark_mode || current_scale!=scale) {
                dark = app.cfg.dark_mode;
                scale = current_scale;
                theme(dark,scale,base_style);
            }
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();
            app.render();
            app.desktop.sync(app.cfg.tray || app.cfg.alerts);
            ImGui::Render();
            int w,h;
            SDL_GL_GetDrawableSize(window,&w,&h);
            glViewport(0,0,w,h);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
#ifdef MONITOR_SMOKE_TEST
            smoke_frame(w,h);
#endif
            SDL_GL_SwapWindow(window);
            draw = false;
            if (extra) --extra;
            if (ImGui::IsAnyItemActive() && ImGui::IsMouseDown(0)) extra = 2;
            next = now + (app.cfg.low_power ? 67 : 16);
            continue;
        }
        // Wake on native input or a worker result, even if the window is hidden.
        DWORD timeout = 1000;
        if (!hidden && (draw || extra)) timeout = DWORD(next>now ? next-now : 0);
        if (save_at) timeout = std::min(timeout,DWORD(save_at>now ? save_at-now : 0));
        MsgWaitForMultipleObjectsEx(1,&app.wake,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
    SDL_HideWindow(window);
    app.shutdown();
    app.save();
}

int main() {
    SDL_SetMainReady();
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2,2),&data)) return 1;
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS,"permonitorv2");
    if (SDL_Init(SDL_INIT_VIDEO)<0) { WSACleanup(); return 1; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);
    auto window = SDL_CreateWindow("Ping Monitor",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,
        1200,820,SDL_WINDOW_OPENGL|SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI);
    auto gl = window ? SDL_GL_CreateContext(window) : nullptr;
    if (!gl) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Ping Monitor",SDL_GetError(),window);
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        WSACleanup();
        return 1;
    }
    SDL_SetWindowMinimumSize(window,900,560);
    auto icon = SDL_CreateRGBSurfaceFrom((void*)icon_pixels,ICON_WIDTH,ICON_HEIGHT,32,ICON_WIDTH*4,
        0x000000ff,0x0000ff00,0x00ff0000,0xff000000);
    if (icon) { SDL_SetWindowIcon(window,icon); SDL_FreeSurface(icon); }
    SDL_GL_SetSwapInterval(1);
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    char windows[MAX_PATH]{};
    if (GetWindowsDirectoryA(windows,MAX_PATH)) {
        std::string font = std::string(windows)+"\\Fonts\\segoeui.ttf";
        if (GetFileAttributesA(font.c_str())!=INVALID_FILE_ATTRIBUTES)
            ImGui::GetIO().Fonts->AddFontFromFileTTF(font.c_str(),16.f);
    }
    bool sdl = ImGui_ImplSDL2_InitForOpenGL(window,gl);
    bool renderer = sdl && ImGui_ImplOpenGL3_Init("#version 130");
    int result = 1;
    if (renderer) {
#ifdef MONITOR_SMOKE_TEST
        App app(smoke_config());
#else
        App app(config_load());
#endif
        if (app.wake) { run(window,app); result=0; }
        ImGui_ImplOpenGL3_Shutdown();
    }
    if (sdl) ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(gl);
    SDL_DestroyWindow(window);
    SDL_Quit();
    WSACleanup();
    return result;
}
