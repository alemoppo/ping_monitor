#pragma once
#include "config.h"
#include <array>
#include <imgui.h>

struct View {
    bool paused = false;
    Tick span = 0, end = 0;
    std::array<std::deque<Point>,MAX_TARGETS> frozen;
    void live() { *this = View{}; }
};
struct App;
ImVec4 trace_color(int idx, bool dark);
void chart_render(App& app);
