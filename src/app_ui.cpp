#include "app.h"
#include <algorithm>
#include <cstdio>

static void hint(const char* text) {
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",text);
}
static void number(App& a,const char* label,int& v) {
    ImGui::SetNextItemWidth(86);
    if (ImGui::InputInt(label,&v,0,0)) a.dirty = true;
}
static void preferences(App& a) {
    auto& c = a.cfg;
    if (!ImGui::BeginPopup("Preferenze")) return;
    ImGui::TextUnformatted("Grafico e soglie");
    int capacity = c.max_points, group = c.rolling_avg;
    number(a,"Punti per traccia (5-512)",c.max_points);
    number(a,"Ping per punto (1-512)",c.rolling_avg);
    int seconds = c.seconds;
    number(a,"Finestra in secondi (0 = tutto)",c.seconds);
    number(a,"Asse Y in ms (0 = automatico)",c.y_limit);
    number(a,"Avviso in ms",c.warning);
    number(a,"Critico in ms",c.critical);
    number(a,"Perdite consecutive per avviso",c.alert_after);
    c.validate();
    if (seconds!=c.seconds) a.view.live();
    if (capacity!=c.max_points || group!=c.rolling_avg) {
        for (auto& row : a.rows) {
            if (group!=c.rolling_avg) row->history.flush(c.max_points);
            row->history.trim(c.max_points);
        }
        a.view.live();
    }
    a.dirty |= ImGui::Checkbox("Usa media invece della mediana",&c.use_mean);
    a.dirty |= ImGui::Checkbox("Boxplot",&c.boxes);
    a.dirty |= ImGui::Checkbox("Tema scuro",&c.dark_mode);
    ImGui::Separator();
    ImGui::TextUnformatted("Monitoraggio in background");
    a.dirty |= ImGui::Checkbox("Riduci nell'area di notifica",&c.tray);
    a.dirty |= ImGui::Checkbox("Notifiche di latenza, perdita e ripristino",&c.alerts);
    a.dirty |= ImGui::Checkbox("Avvia i ping all'apertura",&c.auto_start);
    a.dirty |= ImGui::Checkbox("Basso consumo (15 FPS in uso)",&c.low_power);
    ImGui::BeginDisabled(a.busy());
    a.dirty |= ImGui::Checkbox("Registra automaticamente in sessions/",&c.record);
    ImGui::EndDisabled();
    if (a.busy()) ImGui::TextDisabled("Ferma i ping per cambiare la registrazione.");
    ImGui::EndPopup();
}
static void current(const Row& r) {
    auto& h = r.history;
    if (h.recent.empty()) ImGui::TextDisabled("%s",r.worker ? "In attesa" : "Pronto");
    else {
        auto s = h.recent.back();
        if (s.ok()) ImGui::Text("%d ms",s.ms);
        else ImGui::TextColored({1,.42f,.29f,1},"%s",status_name(s.status));
    }
}
static void details(const Row& r) {
    auto& h = r.history;
    auto& s = h.stats;
    if (!s.total()) {
        ImGui::TextDisabled("In attesa dei dati della sessione.");
        return;
    }
    ImGui::TextColored({.34f,.65f,.92f,1},"%s  %s  %s    %s",
        r.replay ? "Archivio" : r.worker ? "In corso" : "Riepilogo",r.source.c_str(),
        r.source!=r.endpoint ? r.endpoint.c_str() : "",
        r.log.active() ? "CSV attivo" : "");
    ImGui::Text("Risposte %lld   Persi %lld / %lld (%.2f%%)   Errori %lld   Persi consecutivi %lld",
                (long long)s.valid,(long long)s.lost,(long long)(s.lost+s.valid),s.loss(),
                (long long)s.errors,(long long)s.streak);
    if (s.valid) ImGui::Text("Min %d   Media %.2f   Max %d   Jitter %.2f   Dev. std. %.2f ms",
                             s.low,s.mean,s.high,s.jitter,s.deviation());
    else ImGui::TextDisabled("Nessuna risposta valida");
    if (h.recent_valid)
        ImGui::Text("Ultimi 60 s    P95 %.2f ms    P99 %.2f ms    Perdita %.2f%%",h.p95,h.p99,h.recent_loss);
    else if (h.recent_sent) ImGui::TextUnformatted("Ultimi 60 s    Perdita 100%");
    else ImGui::TextDisabled("Ultimi 60 s    Nessuna misura di rete");
    if (s.last>s.first && s.valid+s.lost)
        ImGui::Text("Disponibilità %.2f%%    Interruzioni %lld    Durata %.2f s",s.uptime(),
                    (long long)s.interruptions,s.downtime()/1000.);
    else ImGui::TextDisabled("Disponibilità in attesa di dati");
    ImGui::SameLine();
    if (ImGui::SmallButton("Registro")) ImGui::OpenPopup("Interruzioni");
    if (ImGui::BeginPopup("Interruzioni")) {
        ImGui::TextUnformatted("Ultime 64 interruzioni dal primo campione");
        if (s.down_since) ImGui::Text("+%lld s   senza risposta",(long long)((s.down_since-s.first)/1000));
        if (!s.interruptions) ImGui::TextDisabled("Nessuna interruzione");
        for (auto it=s.events.rbegin();it!=s.events.rend();++it)
            ImGui::Text("+%lld s   durata %.2f s",(long long)((it->begin-s.first)/1000),
                        (it->end-it->begin)/1000.);
        ImGui::EndPopup();
    }
}
static void compact_panel(App& a) {
    if (ImGui::Button("Vista completa")) {
        a.compact = false;
        a.desktop.compact(false);
    }
    for (int i=0;i<a.cfg.target_count;++i) {
        const auto& t = a.cfg.targets[i];
        const auto& r = *a.rows[i];
        const char* name = r.replay ? r.source.c_str() : t.label[0]?t.label:t.ip;
        ImGui::TextColored(trace_color(i,a.cfg.dark_mode),"T%d  %.18s",i+1,name);
        ImGui::SameLine(200);
        current(r);
        ImGui::SameLine(355);
        ImGui::Text("Persi %.1f%%",r.history.stats.loss());
    }
}

static void toolbar(App& a) {
    auto& c = a.cfg;
    bool running = a.busy();
    if (ImGui::Button(running?"Ferma tutti":"Avvia tutti")) {
        int n = c.target_count;
        for (int i=0;i<n;++i) {
            if (running) a.stop(i);
            else a.resolve(i);
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(c.target_count==MAX_TARGETS);
    if (ImGui::Button("+ Target")) a.add();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Impostazioni")) ImGui::OpenPopup("Preferenze");
    preferences(a);
    ImGui::SameLine();
    ImGui::BeginDisabled(running);
    if (ImGui::Button("Diagnostica")) ImGui::OpenPopup("Profilo diagnostico");
    ImGui::EndDisabled();
    if (ImGui::BeginPopupModal("Profilo diagnostico",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Sostituire le righe e lo storico con gateway, Google DNS e Cloudflare?\n"
                               "L'ultima destinazione viene conservata se diversa.");
        if (ImGui::Button("Applica")) { a.set_profile(); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (ImGui::Button("Annulla")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Compatta")) {
        a.compact = true;
        a.desktop.compact(true);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(running || a.selected < 0);
    if (ImGui::Button("Apri CSV")) {
        auto path = a.desktop.choose_csv();
        if (!path.empty()) {
            auto& r = *a.rows[a.selected];
            if (load_csv(path,c.rolling_avg,c.max_points,r.source,r.history)) {
                r.replay = true;
                r.endpoint.clear();
                a.view.live();
                a.message = "Archivio aperto su T"+std::to_string(a.selected+1)+" - "+r.source;
            } else a.message = "Formato della sessione non valido";
        }
    }
    hint("Carica un CSV nella traccia selezionata a monitoraggio fermo");
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(a.selected < 0 || !a.rows[a.selected < 0 ? 0 : a.selected]->history.stats.total());
    if (ImGui::Button("Esporta CSV")) {
        std::filesystem::path file;
        auto& r = *a.rows[a.selected];
        a.message = export_recent("sessions",r.source,a.selected,r.history,file)
            ? "Storico esportato in "+file.string() : "Esportazione non riuscita";
    }
    hint("Esporta i campioni in memoria della traccia selezionata");
    ImGui::EndDisabled();
}
static void targets(App& a) {
    auto& c = a.cfg;
    int remove = -1;
    for (int i=0;i<c.target_count;++i) {
        auto& t = c.targets[i];
        auto& r = *a.rows[i];
        ImGui::PushID(i);
        ImGui::PushStyleColor(ImGuiCol_Text,trace_color(i,c.dark_mode));
        char id[8];
        snprintf(id,sizeof id,"T%d",i+1);
        float dpi = ImGui::GetStyle().FontScaleDpi;
        if (ImGui::Selectable(id,a.selected==i,0,{27*dpi,26*dpi}))
            a.selected = a.selected == i ? -1 : i;
        hint("Clic per mostrare i dettagli, di nuovo per nasconderli");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        a.dirty |= ImGui::Checkbox("##visible",&t.visible);
        hint("Mostra o nascondi la traccia");
        ImGui::SameLine();
        ImGui::BeginDisabled(bool(r.worker));
        ImGui::SetNextItemWidth(std::clamp(ImGui::GetContentRegionAvail().x-750,135.f,260.f));
        if (ImGui::InputTextWithHint("##host","IP / hostname / processo",t.ip,sizeof t.ip)) {
            a.reset(i);
            a.dirty = true;
        }
        hint("IPv4, IPv6, hostname o processo con connessioni TCP IPv4");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(102);
        a.dirty |= ImGui::InputTextWithHint("##label","Nome",t.label,sizeof t.label);
        ImGui::SameLine();
        a.dirty |= ImGui::Checkbox("ICMP",&t.use_icmp);
        hint("Preferisce l'API nativa. Disattiva per forzare ping.exe (italiano o inglese)");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(65);
        if (ImGui::InputFloat("s",&t.interval,0,0,"%.3f")) { c.validate(); a.dirty = true; }
        hint("Intervallo in secondi, da 0.1 a 3600");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(r.stopping);
        if (ImGui::Button(r.stopping?"...":r.worker?"Stop":"Go",{52,0})) {
            if (r.worker) a.stop(i); else a.resolve(i);
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset")) a.reset(i);
        ImGui::SameLine();
        ImGui::BeginDisabled(c.target_count==1);
        if (ImGui::Button("X")) remove = i;
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        ImGui::SameLine();
        current(r);
        if (r.replay) { ImGui::SameLine(); ImGui::TextDisabled("CSV %.16s",r.source.c_str()); }
        else if (r.history.stats.total()) {
            const auto& st = r.history.stats;
            ImGui::SameLine();
            if (!st.valid && !st.lost)
                ImGui::TextDisabled("Errori %lld",(long long)st.errors);
            else if (st.valid && ImGui::GetContentRegionAvail().x>=225)
                ImGui::TextDisabled("Media %.1f ms    Persi %lld (%.1f%%)",st.mean,(long long)st.lost,st.loss());
            else if (ImGui::GetContentRegionAvail().x>=95)
                ImGui::TextDisabled("Persi %.1f%%",st.loss());
        }
        ImGui::PopID();
    }
    if (remove>=0) a.remove(remove);
}
void App::render() {
    ImGui::SetNextWindowPos({0,0});
    ImGui::SetNextWindowSize(ImGui::GetMainViewport()->Size);
    ImGui::Begin("Ping Monitor",nullptr,ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse);
    if (compact) compact_panel(*this);
    else {
        toolbar(*this);
        ImGui::Separator();
        targets(*this);
        if (!message.empty()) {
            if (ImGui::SmallButton("OK")) message.clear();
            ImGui::SameLine();
            ImGui::TextUnformatted(message.c_str());
        }
        if (selected >= 0) {
            ImGui::Separator();
            details(*rows[selected]);
        }
        ImGui::Separator();
        if (ImGui::Button(view.paused?"Riprendi":"Pausa grafico")) pause();
        ImGui::SameLine();
        if (view.paused) ImGui::TextColored({.93f,.64f,.24f,1},"Grafico in pausa   |   Min / media / max (ms)   -persi");
        else ImGui::TextDisabled("Rotella per zoom, trascina per scorrere   |   Min / media / max (ms)   -persi");
        chart_render(*this);
    }
    ImGui::End();
}
