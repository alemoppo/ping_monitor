#include "model.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <cstdio>

const char* status_name(Status s) {
    switch (s) {
        case Status::Ok: return "OK";
        case Status::Timeout: return "Timeout";
        case Status::Unreachable: return "Irraggiungibile";
        case Status::Dns: return "DNS";
        case Status::Parse: return "Output sconosciuto";
        default: return "Errore locale";
    }
}

std::string time_label(Tick t, bool date) {
    time_t sec = t / 1000;
    tm local{};
    if (localtime_s(&local, &sec)) return "-";
    char stamp[32], text[48];
    strftime(stamp, sizeof stamp, date ? "%d/%m/%Y %H:%M:%S" : "%H:%M:%S", &local);
    snprintf(text, sizeof text, "%s.%03d", stamp, int(t % 1000));
    return text;
}

Tick next_deadline(Tick deadline, Tick now, int interval) {
    // Skip missed slots after a slow reply. Never issue a burst to catch up.
    return deadline + std::max<Tick>(1, (now-deadline + interval-1)/interval) * interval;
}

static double percentile(const std::vector<int>& sorted, double p) {
    if (sorted.empty()) return 0;
    double pos = p * (sorted.size()-1);
    size_t i = size_t(pos);
    return sorted[i] + (pos-i) * (sorted[size_t(std::ceil(pos))]-sorted[i]);
}

Point aggregate(std::vector<Sample> data) {
    Point p;
    p.raw = std::move(data);
    std::vector<int> values;
    values.reserve(p.raw.size());
    for (auto s : p.raw) {
        if (s.ok()) {
            values.push_back(s.ms);
            p.mean += s.ms;
        } else if (s.lost()) ++p.lost;
        else ++p.errors;
    }
    p.valid = int(values.size());
    if (p.valid) {
        std::sort(values.begin(), values.end());
        p.mean /= p.valid;
        p.low = values.front();
        p.high = values.back();
        p.q1 = percentile(values, .25);
        p.median = percentile(values, .5);
        p.q3 = percentile(values, .75);
    }
    return p;
}

void Stats::add(Sample s) {
    if (!total()) first = s.time;
    last = s.time;
    if (s.ok()) {
        if (down_since) {
            down_ms += last - down_since;
            events.push_back({down_since,last});
            if (events.size() > 64) events.pop_front();
            down_since = 0;
        }
        streak = 0;
        if (!valid) low = high = s.ms;
        low = std::min(low, s.ms);
        high = std::max(high, s.ms);
        if (valid) jitter += (std::abs(s.ms-previous)-jitter) / valid;
        previous = s.ms;
        double delta = s.ms - mean;
        mean += delta / ++valid;
        m2 += delta * (s.ms-mean);
    } else if (s.lost()) {
        ++lost;
        if (++streak == 1 && !down_since) {
            down_since = last;
            ++interruptions;
        }
    } else {
        ++errors;
        streak = 0;
    }
}

double Stats::deviation() const { return valid ? std::sqrt(m2/valid) : 0; }

void History::trim(int capacity) {
    while (int(points.size()) > std::clamp(capacity,5,MAX_POINTS)) points.pop_front();
}
void History::flush(int capacity) {
    if (pending.empty()) return;
    points.push_back(aggregate(std::move(pending)));
    pending.clear();
    trim(capacity);
}

void History::add(Sample s, int group, int capacity, bool refresh) {
    stats.add(s);
    pending.push_back(s);
    if (int(pending.size()) >= std::clamp(group,1,MAX_GROUP)) flush(capacity);
    recent.push_back(s);
    while (recent.size() > 601 || recent.front().time <= s.time-60000) recent.pop_front();
    if (refresh) update_recent();
}
void History::update_recent() {
    std::vector<int> values;
    values.reserve(recent.size());
    int lost = 0;
    for (auto s : recent) {
        if (s.ok()) values.push_back(s.ms);
        if (s.lost()) ++lost;
    }
    std::sort(values.begin(),values.end());
    recent_valid = int(values.size());
    recent_sent = recent_valid + lost;
    recent_loss = recent_sent ? 100.0 * lost / recent_sent : 0;
    p95 = percentile(values, .95);
    p99 = percentile(values, .99);
}
