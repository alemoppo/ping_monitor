#include "config.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <windows.h>

void AppConfig::validate() {
    target_count = std::clamp(target_count,1,MAX_TARGETS);
    max_points = std::clamp(max_points,5,MAX_POINTS);
    rolling_avg = std::clamp(rolling_avg,1,MAX_GROUP);
    warning = std::clamp(warning,1,59999);
    critical = std::clamp(critical,warning+1,60000);
    y_limit = std::clamp(y_limit,0,60000);
    seconds = std::clamp(seconds,0,86400);
    alert_after = std::clamp(alert_after,1,100);
    for (auto& t : targets)
        t.interval = std::isfinite(t.interval) ? std::clamp(t.interval,0.1f,3600.f) : .5f;
}

static std::string trim(std::string s) {
    auto begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    return s.substr(begin, s.find_last_not_of(" \t\r\n")-begin+1);
}

AppConfig config_load(const std::filesystem::path& file) {
    AppConfig c;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in,line)) {
        auto sep = line.find('=');
        if (sep == std::string::npos) continue;
        auto k = trim(line.substr(0,sep)), v = trim(line.substr(sep+1));
        int n = int(strtol(v.c_str(),nullptr,10));
        if (k == "target_count") c.target_count = n;
        else if (k == "max_points") c.max_points = n;
        else if (k == "rolling_avg") c.rolling_avg = n;
        else if (k == "dark_mode") c.dark_mode = n != 0;
        else if (k == "use_mean") c.use_mean = n != 0;
        else if (k == "warning") c.warning = n;
        else if (k == "critical") c.critical = n;
        else if (k == "seconds") c.seconds = n;
        else if (k == "y_limit") c.y_limit = n;
        else if (k == "alert_after") c.alert_after = n;
        else if (k == "boxes") c.boxes = n != 0;
        else if (k == "tray") c.tray = n != 0;
        else if (k == "alerts") c.alerts = n != 0;
        else if (k == "record") c.record = n != 0;
        else if (k == "auto_start") c.auto_start = n != 0;
        else if (k == "low_power") c.low_power = n != 0;
        else for (int i=0; i<MAX_TARGETS; ++i) {
            auto suffix = std::to_string(i);
            auto& t = c.targets[i];
            if (k == "ip"+suffix) snprintf(t.ip,sizeof t.ip,"%s",v.c_str());
            if (k == "label"+suffix) snprintf(t.label,sizeof t.label,"%s",v.c_str());
            if (k == "interval"+suffix) t.interval = strtof(v.c_str(),nullptr);
            if (k == "use_icmp"+suffix) t.use_icmp = n != 0;
            if (k == "visible"+suffix) t.visible = n != 0;
        }
    }
    c.validate();
    return c;
}

bool config_save(const AppConfig& c, const std::filesystem::path& file) {
    auto temp = file;
    temp += ".tmp";
    std::ofstream out(temp);
    for (int i=0;i<c.target_count;++i) {
        auto& t = c.targets[i];
        out << "ip" << i << '=' << t.ip << '\n'
            << "label" << i << '=' << t.label << '\n'
            << "interval" << i << '=' << t.interval << '\n'
            << "use_icmp" << i << '=' << t.use_icmp << '\n'
            << "visible" << i << '=' << t.visible << '\n';
    }
    out << "target_count=" << c.target_count << '\n'
        << "max_points=" << c.max_points << '\n'
        << "rolling_avg=" << c.rolling_avg << '\n'
        << "dark_mode=" << c.dark_mode << '\n'
        << "use_mean=" << c.use_mean << '\n'
        << "warning=" << c.warning << '\n'
        << "critical=" << c.critical << '\n'
        << "seconds=" << c.seconds << '\n'
        << "y_limit=" << c.y_limit << '\n'
        << "alert_after=" << c.alert_after << '\n'
        << "boxes=" << c.boxes << '\n'
        << "tray=" << c.tray << '\n'
        << "alerts=" << c.alerts << '\n'
        << "record=" << c.record << '\n'
        << "auto_start=" << c.auto_start << '\n'
        << "low_power=" << c.low_power << '\n';
    out.close();
    return out && MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING);
}
