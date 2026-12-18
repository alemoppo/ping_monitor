#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <vector>

constexpr int MAX_TARGETS = 4;
constexpr int MAX_POINTS = 512;
constexpr int MAX_GROUP = 512;
using Tick = int64_t;
enum class Status { Ok, Timeout, Unreachable, Dns, Local, Parse };
const char* status_name(Status s);
struct Sample {
    Tick time; // Unix milliseconds at completion
    int ms;
    Status status;
    bool ok() const { return status == Status::Ok; }
    bool lost() const { return status == Status::Timeout || status == Status::Unreachable; }
};

struct Point {
    std::vector<Sample> raw;
    double mean = 0, median = 0, q1 = 0, q3 = 0;
    int low = 0, high = 0, valid = 0, lost = 0, errors = 0;
    Tick time() const { return raw.back().time; }
};
struct Outage { Tick begin, end; };
struct Stats {
    int64_t valid = 0, lost = 0, errors = 0, streak = 0, interruptions = 0;
    Tick first = 0, last = 0, down_since = 0, down_ms = 0;
    double mean = 0, m2 = 0, jitter = 0;
    int low = 0, high = 0, previous = 0;
    std::deque<Outage> events;
    void add(Sample s);
    int64_t total() const { return valid + lost + errors; }
    double loss() const { return valid + lost ? 100.0 * lost / (valid + lost) : 0; }
    double deviation() const;
    Tick downtime() const { return down_ms + (down_since ? last - down_since : 0); }
    double uptime() const { return last > first ? 100.0 * (1.0 - double(downtime())/(last-first)) : 0; }
};

struct History {
    Stats stats;
    std::deque<Point> points;
    std::vector<Sample> pending;
    std::deque<Sample> recent;
    double p95 = 0, p99 = 0, recent_loss = 0;
    int recent_valid = 0, recent_sent = 0;
    void add(Sample s, int group, int capacity, bool refresh = true);
    void update_recent();
    void flush(int capacity);
    void trim(int capacity);

private:
    static constexpr int RECENT_LIMIT = 601;
    std::array<int, RECENT_LIMIT> recent_rtt{};
    int rtt_count = 0, recent_lost = 0;
};
Tick next_deadline(Tick deadline, Tick now, int interval);
