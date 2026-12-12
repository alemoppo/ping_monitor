#pragma once
#include "model.h"
#include <filesystem>
#include <fstream>

class Recorder {
    std::ofstream out;
    std::filesystem::path stem;
    std::string host;
    int part = 0, rows = 0;
    Tick flushed = 0;
    const int limit;
    bool rotate();
public:
    explicit Recorder(int max_rows = 100000) : limit(max_rows) {}
    bool open(const std::filesystem::path& directory, const std::string& target, int slot);
    bool write(Sample s, const std::string& endpoint, const Stats& stats);
    bool close();
    bool active() const { return out.is_open(); }
    std::filesystem::path file() const;
};

bool export_recent(const std::filesystem::path& directory, const std::string& target,
                   int slot, const History& data, std::filesystem::path& file);
bool load_csv(const std::filesystem::path& file, int group, int capacity,
              std::string& target, History& data);
