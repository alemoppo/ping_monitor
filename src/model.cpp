#include "model.h"
#include <algorithm>
#include <cmath>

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

Tick next_deadline(Tick deadline, Tick now, int interval) {
    // Skip missed slots after a slow reply. Never issue a burst to catch up.
    return deadline + std::max<Tick>(1, (now-deadline + interval-1)/interval) * interval;
}

static double percentile(const int* sorted, int count, double p) {
    if (!count) return 0;
    double pos = p * (count-1);
    size_t i = size_t(pos);
    return sorted[i] + (pos-i) * (sorted[size_t(std::ceil(pos))]-sorted[i]);
}

static Point aggregate(const std::vector<Sample>& data) {
    Point p;
    p.raw = data;
    std::array<int, MAX_GROUP> values;
    for (auto s : data) {
        if (s.ok()) {
            values[p.valid++] = s.ms;
            p.mean += s.ms;
        } else if (s.lost()) ++p.lost;
        else ++p.errors;
    }
    if (p.valid) {
        std::sort(values.begin(), values.begin()+p.valid);
        p.mean /= p.valid;
        p.low = values.front();
        p.high = values[p.valid-1];
        p.q1 = percentile(values.data(),p.valid,.25);
        p.median = percentile(values.data(),p.valid,.5);
        p.q3 = percentile(values.data(),p.valid,.75);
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
    points.push_back(aggregate(pending));
    pending.clear();
    trim(capacity);
}

void History::add(Sample s, int group, int capacity, bool refresh) {
    stats.add(s);
    group = std::clamp(group,1,MAX_GROUP);
    pending.reserve(group);
    pending.push_back(s);
    if (int(pending.size()) >= group) flush(capacity);

    // Keep valid RTTs sorted as the time window slides. Repeated RTTs are
    // separate entries, and losses and local errors don't enter the percentiles.
    while (!recent.empty() && (recent.size() >= RECENT_LIMIT || recent.front().time <= s.time-60000)) {
        auto expired = recent.front();
        recent.pop_front();
        if (expired.ok()) {
            auto end = recent_rtt.begin()+rtt_count;
            auto first = std::lower_bound(recent_rtt.begin(),end,expired.ms);
            std::move(first+1,end,first);
            --rtt_count;
        } else if (expired.lost()) --recent_lost;
    }
    recent.push_back(s);
    if (s.ok()) {
        auto end = recent_rtt.begin()+rtt_count;
        auto first = std::upper_bound(recent_rtt.begin(),end,s.ms);
        std::copy_backward(first,end,end+1);
        *first = s.ms;
        ++rtt_count;
    } else if (s.lost()) ++recent_lost;
    if (refresh) update_recent();
}
void History::update_recent() {
    recent_valid = rtt_count;
    recent_sent = rtt_count + recent_lost;
    recent_loss = recent_sent ? 100.0 * recent_lost / recent_sent : 0;
    p95 = percentile(recent_rtt.data(),rtt_count,.95);
    p99 = percentile(recent_rtt.data(),rtt_count,.99);
}
