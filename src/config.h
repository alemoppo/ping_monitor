#pragma once
#include "model.h"
#include <filesystem>

struct TargetConfig {
    char ip[128] = "8.8.8.8";
    char label[48] = "";
    float interval = 0.5f;
    bool use_icmp = true;
    bool visible = true;
};
struct AppConfig {
    TargetConfig targets[MAX_TARGETS];
    int target_count = 1, max_points = 30, rolling_avg = 4;
    int warning = 100, critical = 300, y_limit = 0, seconds = 0, alert_after = 3;
    bool dark_mode = true, use_mean = false, boxes = true;
    bool tray = false, alerts = false, record = false, auto_start = false;
    bool low_power = false;
    void validate();
};
AppConfig config_load(const std::filesystem::path& file = "ping_monitor.ini");
bool config_save(const AppConfig& cfg, const std::filesystem::path& file = "ping_monitor.ini");
