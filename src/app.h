#pragma once
#include "worker.h"
#include "session.h"
#include "desktop.h"
#include "chart.h"
#include <memory>

struct Row {
    History history;
    std::unique_ptr<Worker> worker;
    Recorder log;
    std::string source, endpoint;
    bool stopping = false, removing = false, replay = false;
    bool down_alert = false, slow_alert = false;
};
struct App {
    explicit App(const AppConfig& config);
    ~App();
    AppConfig cfg;
    HANDLE wake = CreateEventW(nullptr,FALSE,FALSE,nullptr);
    Desktop desktop;
    std::array<std::unique_ptr<Row>,MAX_TARGETS> rows;
    std::deque<Result> batch;
    View view;
    std::string message;
    bool dirty = false, compact = false;
    int selected = -1;
    void start(int i);
    void resolve(int i);
    void stop(int i);
    void reset(int i);
    void remove(int i);
    void add();
    void pause();
    bool busy() const;
    bool update();
    void render();
    void save();
    void set_profile();
    void record(int i);
    void shutdown();
};
