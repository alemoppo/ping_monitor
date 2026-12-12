#define SDL_MAIN_HANDLED
#include "app.h"
#include <cassert>
#include <chrono>
#include <cmath>
#include <iostream>

static void check(bool result, const char* message) {
    if (!result) {
        std::cerr << "FAIL " << message << std::endl;
        std::exit(1);
    }
}
static void statistics() {
    History h;
    h.add({1000,0,Status::Ok},4,30);
    h.add({1100,10,Status::Ok},4,30);
    h.add({1200,20,Status::Ok},4,30);
    h.add({1300,30,Status::Ok},4,30);
    const auto& p = h.points.front();
    check(p.q1==7.5 && p.median==15 && p.q3==22.5 && p.mean==15,"quartiles / zero");
    check(h.stats.jitter==10 && std::abs(h.stats.deviation()-std::sqrt(125))<.001,"jitter and variance");
    check(std::abs(h.p95-28.5)<.001 && std::abs(h.p99-29.7)<.001,"p95 p99");
    h.add({1400,0,Status::Timeout},4,30);
    h.add({1500,0,Status::Unreachable},4,30);
    h.add({1600,0,Status::Dns},4,30);
    h.add({1700,20,Status::Ok},4,30);
    check(h.stats.interruptions==1 && h.stats.downtime()==300 && h.stats.events.size()==1,"recovery");
    check(h.stats.lost==2 && h.stats.errors==1 && h.points.back().valid==1,"errors vs loss");
    h.add({62000,0,Status::Timeout},1,30);
    check(h.recent_loss==100 && !h.recent_valid,"60 s expiry");
    for (int i=0;i<2000;++i) h.add({63000+i*100,10,Status::Ok},1,512,false);
    check(h.points.size()==512 && h.points.front().time()==211800,"fixed history");
    h.trim(5);
    check(h.points.size()==5 && h.points.front().time()==262500,"shrink");
    h.add({263000,0,Status::Ok},1,512);
    check(h.points.size()==6 && h.recent.size()<=600,"expand");
    for (int i=0;i<512;++i) h.add({264000+i,20,Status::Ok},999,512,false);
    check(h.points.back().valid==512 && h.points.back().raw.size()==512,"maximum group");
    check(next_deadline(100,110,500)==600 && next_deadline(100,1101,500)==1600,"skip slow probes");
    History offline;
    offline.add({1000,0,Status::Timeout},2,30);
    offline.add({2000,0,Status::Timeout},2,30);
    check(offline.stats.loss()==100 && offline.stats.streak==2 && offline.stats.uptime()==0 &&
          offline.stats.downtime()==1000 && offline.points.front().lost==2,"all packets lost");
    offline.add({3000,0,Status::Ok},2,30);
    check(offline.stats.streak==0 && offline.stats.interruptions==1 &&
          offline.stats.valid==1 && offline.stats.events.size()==1,"zero-ms recovery");
    std::cout << "PASS statistics, bounds, clock" << std::endl;
}
static void files() {
    namespace fs = std::filesystem;
    fs::path dir = "build";
    auto file = dir/"test.ini";
    AppConfig c;
    c.target_count=4;
    c.use_mean=true;
    c.rolling_avg=1000;
    c.max_points=1000;
    c.targets[3].interval=.125f;
    strcpy(c.targets[3].label,"Router test");
    check(config_save(c,file),"save");
    auto read = config_load(file);
    check(read.use_mean && read.max_points==512 && read.rolling_avg==512 &&
          read.targets[3].interval==.125f && !strcmp(read.targets[3].label,"Router test"),"configuration");
    History h,h2;
    h.add({1000,0,Status::Ok},2,30);
    h.add({1100,0,Status::Timeout},2,30);
    h.add({1200,10,Status::Ok},2,30);
    std::string source;
    fs::path exported;
    check(export_recent(dir,"::1",0,h,exported),"export");
    check(load_csv(exported,2,30,source,h2) && source=="::1" && h2.stats.total()==3 &&
          h2.stats.lost==1 && h2.points.size()==2 && h2.stats.downtime()==100,"CSV roundtrip");
    check(!load_csv(file,2,30,source,h2) && h2.stats.total()==3,"reject broken session");
    Recorder recorder(2);
    check(recorder.open(dir,"localhost",0),"start rotating log");
    auto part1 = recorder.file();
    Stats st;
    for (auto s : h.recent) {
        st.add(s);
        check(recorder.write(s,"127.0.0.1",st),"log raw sample");
    }
    check(recorder.close() && part1!=recorder.file(),"rotate at limit");
    check(load_csv(part1,1,30,source,h2) && h2.stats.total()==2 &&
          load_csv(recorder.file(),1,30,source,h2) && h2.stats.total()==1,"read both parts");
    std::cout << "PASS config, CSV and replay" << std::endl;
}
static void network() {
    sockaddr_storage addr{};
    check(resolve_host("192.168.1.23",addr),"ipv4 resolution");
    auto bytes = reinterpret_cast<unsigned char*>(&reinterpret_cast<sockaddr_in*>(&addr)->sin_addr);
    check(bytes[0]==192 && bytes[1]==168 && bytes[2]==1 && bytes[3]==23,"byte order");
    check(!valid_host("-t") && !valid_host("bad host") && resolve_host("localhost",addr),"host and input");
    check(parse_legacy("time<1ms TTL=128").ok() && parse_legacy("durata<1ms TTL=128").ms==0 &&
          parse_legacy("durata=17ms TTL=64").ms==17 && parse_legacy("time=22ms").ms==22 &&
          parse_legacy("???").status==Status::Parse,"localized output");
    HANDLE stop = CreateEventW(nullptr,TRUE,FALSE,nullptr);
    for (const char* host : {"127.0.0.1","::1"}) {
        Probe p;
        auto s = p.send(host,true,stop);
        std::cout << host << " " << p.endpoint() << " " << status_name(s.status) << std::endl;
        check(s.ok() && p.endpoint()==host,"native loopback");
    }
    Probe legacy;
    auto s = legacy.send("127.0.0.1",false,stop);
    std::cout << "ping.exe " << status_name(s.status) << std::endl;
    check(s.ok() && s.ms<128,"ping.exe loopback");
    CloseHandle(stop);
    std::cout << "PASS native IPv4, IPv6, DNS, legacy" << std::endl;
}
static void threads() {
    AppConfig c;
    c.target_count=4;
    for (auto& t:c.targets) {
        strcpy(t.ip,"127.0.0.1");
        t.interval=60;
    }
    App a(c);
    for (int i=0;i<4;++i) a.start(i);
    auto limit = GetTickCount64()+3000;
    while (GetTickCount64()<limit) {
        WaitForSingleObject(a.wake,50);
        a.update();
        if (a.rows[0]->history.stats.valid && a.rows[1]->history.stats.valid &&
            a.rows[2]->history.stats.valid && a.rows[3]->history.stats.valid) break;
    }
    Row* third = a.rows[2].get();
    check(third->history.stats.valid==1,"worker result");
    a.reset(0);
    check(!a.rows[0]->history.stats.total(),"reset");
    a.remove(1);
    limit = GetTickCount64()+1000;
    while (a.cfg.target_count==4 && GetTickCount64()<limit) {
        WaitForSingleObject(a.wake,50);
        a.update();
    }
    check(a.cfg.target_count==3 && a.rows[1].get()==third && third->worker,"stable target");
    a.shutdown();
    check(GetTickCount64()<limit && !a.busy(),"cancellable interval");
    std::cout << "PASS four workers, reset, remove, stop" << std::endl;
}
static void rendering() {
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename=nullptr;
    io.DisplaySize={1200,820};
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
    unsigned char* pixels;
    int w,h;
    io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    AppConfig c;
    c.target_count=4;
    App a(c);
    auto frame = [&]{
        ImGui::NewFrame();
        a.render();
        ImGui::Render();
        check(ImGui::GetDrawData()->TotalVtxCount>0,"draw");
    };
    frame();
    for (auto& r:a.rows)
        for (int i=0;i<2048;++i)
            r->history.add({1700000000000LL+i*500,i%30,i%20 ? Status::Ok : Status::Timeout},4,512,false);
    a.pause();
    a.rows[0]->history.trim(5);
    check(a.view.frozen[0].size()==512,"frozen plot");
    frame();
    a.pause();
    io.DisplaySize={900,560};
    frame();
    a.compact=true;
    io.DisplaySize={560,240};
    frame();
    ImGui::DestroyContext();
    std::cout << "PASS ImGui headless, pause, 4x512 points and compact mode" << std::endl;
}
int main() {
    WSADATA data{};
    check(WSAStartup(MAKEWORD(2,2),&data)==0,"Winsock");
    statistics();
    files();
    rendering();
    network();
    threads();
    WSACleanup();
}
