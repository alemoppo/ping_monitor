#pragma once
#include <psapi.h>
#include <SDL_syswm.h>

// Separate opt-in Windows integration harness. No user INI, no external traffic.
static Uint64 frames = 0;
static bool capture = false;
static AppConfig smoke_config() {
    AppConfig cfg;
    cfg.target_count = 4;
    cfg.rolling_avg = 2;
    cfg.tray = true;
    for (int i=0;i<4;i++) strcpy(cfg.targets[i].ip,i%2 ? "::1" : "127.0.0.1");
    return cfg;
}
static void smoke_frame(int w,int h) {
    ++frames;
    if (!capture) return;
    capture = false;
    auto image = SDL_CreateRGBSurfaceWithFormat(0,w,h,32,SDL_PIXELFORMAT_RGBA32);
    if (!image) return;
    glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,image->pixels);
    auto pixels = static_cast<unsigned char*>(image->pixels);
    for (int y=0;y<h/2;++y)
        std::swap_ranges(pixels+y*image->pitch,pixels+(y+1)*image->pitch,pixels+(h-1-y)*image->pitch);
    SDL_SaveBMP(image,"build/smoke.bmp");
    SDL_FreeSurface(image);
}
static double cpu_ms() {
    FILETIME start,end,kernel,user;
    GetProcessTimes(GetCurrentProcess(),&start,&end,&kernel,&user);
    auto value = [](FILETIME t) { return (Uint64(t.dwHighDateTime)<<32) + t.dwLowDateTime; };
    return double(value(kernel)+value(user))/10000;
}
static bool smoke_step(SDL_Window* window,App& app) {
    static int stage = 0;
    static Uint64 previous = SDL_GetTicks64();
    static double cpu = cpu_ms();
    Uint64 now = SDL_GetTicks64();
    if (now-previous < (stage==0 ? 1500u : 5000u)) return false;
    PROCESS_MEMORY_COUNTERS mem{};
    GetProcessMemoryInfo(GetCurrentProcess(),&mem,sizeof mem);
    SDL_SysWMinfo info{};
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window,&info)) std::exit(2);
    HWND native = info.info.win.window;
    bool visible = IsWindowVisible(native) && !IsIconic(native);
    double next = cpu_ms();
    printf("stage %d: %llu ms, frames %llu, CPU %.3f%% of one core, working set %.1f MiB, samples %lld, visible %d\n",
        stage,now-previous,frames,(next-cpu)*100/(now-previous),double(mem.WorkingSetSize)/1048576,
        (long long)app.rows[0]->history.stats.total(),visible);
    fflush(stdout);
    cpu = next;
    previous=now;
    switch (++stage) {
        case 2:
            for (int i=0;i<4;i++) app.start(i);
            break;
        case 3: SDL_MinimizeWindow(window); break;
        case 4:
            if (visible || frames || !(SDL_GetWindowFlags(window)&SDL_WINDOW_HIDDEN)) std::exit(2);
            for (auto& r : app.rows)
                if (r->history.stats.valid<15) std::exit(2);
            PostMessageW(native,Desktop::tray_message,1,WM_LBUTTONUP);
            capture=true;
            break;
        case 5:
            if (!frames || !visible) std::exit(2);
            return true;
    }
    frames=0;
    return false;
}
