#pragma once
#include "ping.h"
#include "config.h"
#include <atomic>
#include <mutex>
#include <thread>
#include <condition_variable>

struct Result {
    Sample sample;
    std::string endpoint;
    unsigned generation;
};

// One worker per stable heap object. No references to UI rows or chart buffers.
class Worker {
    HANDLE stop_event = CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::thread thread;
    std::mutex mutex;
    std::condition_variable space;
    std::deque<Result> queue;
    std::atomic<unsigned> generation{0};
    std::atomic<bool> finished{false};
public:
    Worker(TargetConfig cfg, HANDLE wake);
    ~Worker();
    void stop();
    void reset() { ++generation; }
    bool done() const { return finished.load(); }
    void take(std::deque<Result>& local);
};
