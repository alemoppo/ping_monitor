#include "session.h"
#include "ping.h"
#include <charconv>
#include <atomic>
#include <sstream>
#include <iomanip>

namespace fs = std::filesystem;
static const char header[] = "unix_ms,target,ip,status,rtt_ms,event,total,lost,errors,avg_ms,down_ms";

fs::path Recorder::file() const {
    auto path = stem;
    path += "_" + std::to_string(part) + ".csv";
    return path;
}
bool Recorder::rotate() {
    if (!close()) return false;
    ++part;
    rows = 0;
    flushed = 0;
    std::error_code ec;
    if (fs::exists(file(),ec) || ec) return false;
    out.open(file());
    out << header << '\n';
    return bool(out);
}
bool Recorder::open(const fs::path& dir, const std::string& target, int slot) {
    if (!valid_host(target) || !close()) return false;
    std::error_code ec;
    fs::create_directories(dir,ec);
    if (ec) return false;
    host = target;
    SYSTEMTIME t;
    GetLocalTime(&t);
    char name[96];
    static std::atomic<unsigned> sequence{0};
    snprintf(name,sizeof name,"%04d%02d%02d_%02d%02d%02d_%03d_T%d_%lu_%u",t.wYear,t.wMonth,t.wDay,
             t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,slot+1,GetCurrentProcessId(),++sequence);
    stem = dir / name;
    part = 0;
    return rotate();
}

bool Recorder::write(Sample s, const std::string& endpoint, const Stats& stats) {
    if (rows >= limit && !rotate()) return false;
    const char* event = "";
    if (s.lost() && stats.down_since==s.time && stats.streak==1) event = "DOWN";
    if (s.ok() && !stats.events.empty() && stats.events.back().end==s.time) event = "UP";
    out << s.time << ',' << host << ',' << endpoint << ',' << status_name(s.status) << ',';
    if (s.ok()) out << s.ms;
    out << ',' << event << ',' << stats.total() << ',' << stats.lost << ',' << stats.errors << ',';
    if (stats.valid) out << std::fixed << std::setprecision(3) << stats.mean;
    out << ',' << stats.downtime() << '\n';
    ++rows;
    // Keep a useful tail even if the application is interrupted.
    if (rows==1 || s.time-flushed>=2000 || *event) {
        out.flush();
        flushed = s.time;
    }
    return bool(out);
}
bool Recorder::close() {
    if (!out.is_open()) return true;
    out.close();
    bool ok = bool(out);
    out.clear();
    return ok;
}

bool export_recent(const fs::path& dir,const std::string& host,int slot,const History& h,fs::path& file) {
    Recorder r(MAX_POINTS*MAX_GROUP + MAX_GROUP);
    if (!h.stats.total() || !r.open(dir,host,slot)) return false;
    Stats stats;
    auto append = [&](Sample s) {
        stats.add(s);
        return r.write(s,"",stats);
    };
    for (auto& p : h.points) for (auto s : p.raw) if (!append(s)) return false;
    for (auto s : h.pending) if (!append(s)) return false;
    file = r.file();
    return r.close();
}

template<class T> static bool number(const std::string& text,T& out) {
    auto end = text.data()+text.size();
    auto result = std::from_chars(text.data(),end,out);
    return result.ec == std::errc{} && result.ptr==end;
}
bool load_csv(const fs::path& file,int group,int capacity,std::string& target,History& data) {
    std::ifstream in(file);
    std::string line, host;
    if (!std::getline(in,line) || line!=header) return false;
    History h;
    while (std::getline(in,line)) {
        if (line.size()>1024) return false;
        std::istringstream row(line);
        std::string time, name, ip, status, ms;
        if (!std::getline(row,time,',') || !std::getline(row,name,',') ||
            !std::getline(row,ip,',') || !std::getline(row,status,',') ||
            !std::getline(row,ms,',') || !valid_host(name)) return false;
        if (host.empty()) host = name;
        Sample s{};
        if (name!=host || !number(time,s.time) || s.time<=0 || s.time<h.stats.last ||
            s.time>32503680000000LL) return false;
        bool found = false;
        for (auto code : {Status::Ok,Status::Timeout,Status::Unreachable,Status::Local,Status::Parse,Status::Dns}) {
            if (status==status_name(code)) { s.status = code; found = true; break; }
        }
        if (!found || (s.ok() && (!number(ms,s.ms) || s.ms<0 || s.ms>60000))) return false;
        h.add(s,group,capacity,false);
    }
    if (in.bad() || !h.stats.total()) return false;
    h.flush(capacity);
    h.update_recent();
    target = host;
    data = std::move(h);
    return true;
}
