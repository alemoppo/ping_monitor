#include "worker.h"
#include <chrono>
#include <algorithm>
#include <cmath>
#include <stdexcept>

Worker::Worker(TargetConfig cfg, HANDLE wake) {
    if (!stop_event) throw std::runtime_error("Evento Windows non disponibile");
    try {
        thread = std::thread([this,cfg,wake] {
            Probe probe;
            const int interval = std::clamp(int(std::lround(cfg.interval*1000)),100,3600000);
            Tick deadline = GetTickCount64();
            while (WaitForSingleObject(stop_event,0) == WAIT_TIMEOUT) {
                unsigned epoch = generation.load();
                Sample s = probe.send(cfg.ip,cfg.use_icmp,stop_event);
                if (WaitForSingleObject(stop_event,0) != WAIT_TIMEOUT) break;
                using namespace std::chrono;
                s.time = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
                {
                    std::unique_lock<std::mutex> lock(mutex);
                    // Bound the backlog even while Windows suspends the UI during a drag.
                    space.wait(lock,[this] {
                        return queue.size()<256 || WaitForSingleObject(stop_event,0)!=WAIT_TIMEOUT;
                    });
                    if (WaitForSingleObject(stop_event,0)!=WAIT_TIMEOUT) break;
                    queue.push_back({s,probe.endpoint(),epoch});
                }
                SetEvent(wake);
                Tick now = GetTickCount64();
                deadline = next_deadline(deadline,now,interval);
                if (WaitForSingleObject(stop_event,DWORD(deadline-now)) != WAIT_TIMEOUT) break;
            }
            finished = true;
            SetEvent(wake);
        });
    } catch (...) {
        CloseHandle(stop_event);
        throw;
    }
}
Worker::~Worker() {
    stop();
    if (thread.joinable()) thread.join();
    CloseHandle(stop_event);
}
void Worker::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        SetEvent(stop_event);
    }
    space.notify_one();
}
void Worker::take(std::deque<Result>& local) {
    local.clear();
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (queue.empty()) return;
        queue.swap(local);
    }
    space.notify_one();
    while (!local.empty() && local.front().generation != generation.load()) local.pop_front();
}
