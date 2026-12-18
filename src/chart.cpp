#include "app.h"
#include <algorithm>
#include <cmath>
#include <climits>
#include <cstdio>

ImVec4 trace_color(int idx,bool dark) {
    static const ImVec4 night[] = {{.20f,.85f,.71f,1},{.38f,.68f,1,1},{.98f,.80f,.37f,1},{.82f,.56f,1,1}};
    static const ImVec4 day[] = {{.02f,.47f,.36f,1},{.08f,.36f,.78f,1},{.67f,.42f,0,1},{.57f,.23f,.78f,1}};
    return dark ? night[idx] : day[idx];
}
static void tooltip(const Point& p, const char* name) {
    if (!ImGui::BeginTooltip()) return;
    ImGui::TextUnformatted(name);
    if (p.valid) {
        ImGui::Text("Media %.2f   Mediana %.2f ms",p.mean,p.median);
        ImGui::Text("Min %d   Q1 %.2f   Q3 %.2f   Max %d",p.low,p.q1,p.q3,p.high);
    }
    ImGui::Text("Persi %d   Errori %d   Totale %d",p.lost,p.errors,int(p.raw.size()));
    ImGui::Separator();
    std::string values;
    for (auto s : p.raw) {
        if (!values.empty()) values += "  ";
        values += s.ok() ? std::to_string(s.ms) : status_name(s.status);
    }
    ImGui::PushTextWrapPos(480);
    ImGui::TextUnformatted(values.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

void chart_render(App& app) {
    const auto& c = app.cfg;
    auto& view = app.view;
    auto series = [&](int i) -> const std::deque<Point>& {
        return view.paused ? view.frozen[i] : app.rows[i]->history.points;
    };
    Tick oldest = INT64_MAX, newest = 0;
    for (int i=0;i<c.target_count;++i) {
        auto& pts = series(i);
        if (!c.targets[i].visible || pts.empty()) continue;
        oldest = std::min(oldest,pts.front().time());
        newest = std::max(newest,pts.back().time());
    }
    auto dl = ImGui::GetWindowDrawList();
    ImVec2 origin = ImGui::GetCursorScreenPos();
    float width = std::max(300.f,ImGui::GetContentRegionAvail().x);
    float height = std::max(168.f,ImGui::GetContentRegionAvail().y-4);
    ImGui::InvisibleButton("##plot",ImVec2(width,height));
    const bool dark = c.dark_mode;
    auto text = ImGui::GetColorU32(ImGuiCol_Text);
    auto grid = ImGui::GetColorU32(ImGuiCol_Border);
    dl->AddRectFilled(origin,{origin.x+width,origin.y+height},
                      dark ? IM_COL32(17,23,34,255) : IM_COL32(246,248,251,255),6);
    if (!newest) {
        const char* msg = "In attesa di punti visibili";
        dl->AddText({origin.x+(width-ImGui::CalcTextSize(msg).x)/2,origin.y+height/2-7},text,msg);
        return;
    }
    float left = origin.x+60, top = origin.y+42, w = width-114, h = height-80;
    Tick full = std::max<Tick>(1000,newest-oldest);
    Tick span = view.span ? view.span : (c.seconds ? Tick(c.seconds)*1000 : full);
    Tick end = view.end ? view.end : newest;
    auto& io = ImGui::GetIO();
    bool hover = ImGui::IsItemHovered();
    if (hover && io.MouseWheel) {
        if (!view.paused) app.pause();
        double ratio = std::clamp((io.MousePos.x-left)/w,0.f,1.f);
        Tick zoom = std::clamp<Tick>(Tick(span*std::pow(.75,io.MouseWheel)),100,
                                    std::max(full,Tick(c.seconds)*1000));
        end += Tick((zoom-span)*(1-ratio));
        span = view.span = zoom;
        view.end = end;
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0)) {
        if (!view.paused) app.pause();
        view.end = end -= Tick(io.MouseDelta.x*span/w);
    }
    end = std::clamp(end,std::min(newest,oldest+span),newest);
    if (view.end) view.end = end;
    Tick start = end-span;
    auto x = [&](Tick t){ return left + float(double(t-start)/span)*w; };
    double ceiling = 10;
    for (int i=0;i<c.target_count;++i) {
        if (!c.targets[i].visible) continue;
        double sum = 0;
        int n=0, lost=0, lo=INT_MAX, hi=0;
        for (auto& p : series(i)) {
            if (p.time()<start || p.time()>end) continue;
            lost += p.lost;
            if (!p.valid) continue;
            sum += p.mean*p.valid;
            n += p.valid;
            lo = std::min(lo,p.low);
            hi = std::max(hi,p.high);
        }
        ceiling = std::max(ceiling,hi*1.1);
        char buf[128];
        if (n) snprintf(buf,sizeof buf,"T%d  %d / %.1f / %d   -%d",i+1,lo,sum/n,hi,lost);
        else snprintf(buf,sizeof buf,"T%d  --   -%d",i+1,lost);
        dl->AddText({origin.x+12+i*(width-24)/c.target_count,origin.y+10},
                    ImGui::GetColorU32(trace_color(i,dark)),buf);
    }
    if (c.y_limit) ceiling = c.y_limit;
    auto y = [&](double v){return top+h-float(v/ceiling)*h;};
    for (int i=0;i<=4;++i) {
        double ms = ceiling*i/4;
        char buf[32];
        snprintf(buf,sizeof buf,"%.1f",ms);
        dl->AddText({left-ImGui::CalcTextSize(buf).x-10,y(ms)-7},text,buf);
        dl->AddLine({left,y(ms)},{left+w,y(ms)},grid);
    }
    // Keep the origin fixed at the newest sample even while panning a paused chart.
    const int ticks = std::max(2,int(w/110));
    const Tick step = ((span-1)/(ticks*1000)+1)*1000;
    const Tick offset = ((newest-end+step-1)/step)*step;
    for (Tick t=newest-offset;t>=start;t-=step) {
        char label[32];
        snprintf(label,sizeof label,"%lld s",(long long)((t-newest)/1000));
        dl->AddText({x(t)-ImGui::CalcTextSize(label).x/2,top+h+12},text,label);
        dl->AddLine({x(t),top},{x(t),top+h},grid);
    }

    const Point* nearest = nullptr;
    int index = 0;
    float best = 18*18;
    dl->PushClipRect({left-7,top-7},{left+w+7,top+h+7},true);
    for (int i=0;i<c.target_count;++i) {
        if (!c.targets[i].visible) continue;
        auto col = ImGui::GetColorU32(trace_color(i,dark));
        auto red = IM_COL32(240,75,83,255);
        auto amber = IM_COL32(245,150,35,255);
        bool prev = false;
        ImVec2 last;
        const auto& pts = series(i);
        float half = std::clamp(w/std::max<size_t>(1,pts.size())*.18f,1.f,12.f);
        for (auto& p : pts) {
            if (p.time()<start || p.time()>end) continue;
            double v = c.use_mean ? p.mean : p.median;
            ImVec2 pos{x(p.time()),y(v)};
            auto color = v>=c.critical ? red : v>=c.warning ? amber : col;
            if (p.valid && prev) dl->AddLine(last,pos,p.lost ? red : color,1.8f);
            prev = p.valid>0;
            last = pos;
            if (c.boxes && p.valid>1) {
                dl->AddLine({pos.x,y(p.high)},{pos.x,y(p.low)},col);
                for (int ms : {p.low,p.high}) dl->AddLine({pos.x-half,y(ms)},{pos.x+half,y(ms)},col);
                dl->AddRectFilled({pos.x-half,y(p.q3)},{pos.x+half,y(p.q1)},(col & 0x00ffffff)|0x77000000);
                dl->AddLine({pos.x-half,y(p.median)},{pos.x+half,y(p.median)},text);
            }
            if (p.lost || p.errors) {
                auto mark = p.lost ? red : amber;
                dl->AddLine({pos.x-4,pos.y-4},{pos.x+4,pos.y+4},mark,2);
                dl->AddLine({pos.x-4,pos.y+4},{pos.x+4,pos.y-4},mark,2);
            } else dl->AddCircleFilled(pos,half<2 ? 2 : 4,color,10);
            float dx = pos.x-io.MousePos.x, dy = pos.y-io.MousePos.y;
            if (hover && dx*dx+dy*dy<best) {
                best = dx*dx+dy*dy;
                nearest = &p;
                index = i;
            }
        }
    }
    dl->PopClipRect();
    if (nearest) tooltip(*nearest,app.rows[index]->source.c_str());
}
