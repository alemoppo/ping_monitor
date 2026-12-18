#include "app.h"
#include "proc.h"
#include <algorithm>
#include <cstring>
#include <utility>

App::App(const AppConfig& config) : cfg(config) {
    cfg.validate();
    for (auto& row : rows) row = std::make_unique<Row>();
}
App::~App() {
    shutdown();
    if (wake) CloseHandle(wake);
}
bool App::busy() const {
    for (auto& r : rows) if (r->worker) return true;
    return false;
}
void App::shutdown() {
    for (int i=0;i<cfg.target_count;++i) stop(i);
    while (busy()) {
        WaitForSingleObject(wake,100);
        update();
    }
}
void App::save() {
    if (dirty && !config_save(cfg)) message = "Salvataggio delle preferenze non riuscito";
    dirty = false;
}
void App::pause() {
    if (view.paused) { view.live(); return; }
    view.paused = true;
    for (int i=0;i<cfg.target_count;++i) view.frozen[i] = rows[i]->history.points;
}
void App::record(int i) {
    auto& r = *rows[i];
    if (!r.log.close()) message = "Errore durante la chiusura del CSV";
    if (cfg.record && !r.log.open("sessions",r.source,i)) {
        r.log.close();
        message = "Creazione del CSV non riuscita";
    }
}
void App::start(int i) {
    auto& t = cfg.targets[i];
    auto& r = *rows[i];
    if (r.worker) return;
    if (!valid_host(t.ip)) { message = "Inserisci un indirizzo IP o un hostname valido"; return; }
    try {
        r.worker = std::make_unique<Worker>(t,wake);
    } catch (const std::exception& e) {
        message = e.what();
        return;
    }
    r.source = t.ip;
    r.endpoint.clear();
    r.replay = false;
    r.history = History{};
    r.stopping = r.removing = r.down_alert = r.slow_alert = false;
    record(i);
    view.live();
}
void App::resolve(int i) {
    auto& t = cfg.targets[i];
    if (rows[i]->worker) return;
    if (!t.ip[0] || is_valid_ip(t.ip)) { start(i); return; }
    char ips[PROC_MAX_IPS][PROC_IP_LEN]{};
    int count = 0;
    int match = resolve_process_ips(t.ip,ips,&count);
    size_t len = strlen(t.ip);
    if (match < 0 && (len<4 || _stricmp(t.ip+len-4,".exe")!=0)) { start(i); return; }
    if (!count) {
        message = match<0 ? "Processo non trovato" :
            "Nessun peer TCP IPv4 attivo. Per UDP inserisci l'IP remoto manualmente.";
        return;
    }
    TargetConfig original = t;
    for (int k=0;k<count;++k) {
        if (k && cfg.target_count==MAX_TARGETS) {
            message = "Raggiunto il limite di quattro destinazioni";
            break;
        }
        if (k) add();
        int slot = k ? cfg.target_count-1 : i;
        auto& dst = cfg.targets[slot];
        dst = original;
        strcpy(dst.ip,ips[k]);
        start(slot);
    }
    dirty = true;
}
void App::stop(int i) {
    auto& r = *rows[i];
    if (!r.worker) return;
    r.stopping = true;
    r.worker->stop();
}
void App::reset(int i) {
    auto& r = *rows[i];
    if (r.worker) {
        r.worker->reset();
        record(i);
    } else {
        r.source.clear();
        r.replay = false;
    }
    r.endpoint.clear();
    r.history = History{};
    r.down_alert = r.slow_alert = false;
    view.live();
}
void App::remove(int i) {
    if (cfg.target_count<=1) return;
    if (rows[i]->worker) {
        rows[i]->removing = true;
        stop(i);
        return;
    }
    // Workers own their configuration. Only unique_ptrs move between UI rows.
    for (int j=i;j<cfg.target_count-1;++j) {
        cfg.targets[j] = cfg.targets[j+1];
        rows[j] = std::move(rows[j+1]);
    }
    rows[--cfg.target_count] = std::make_unique<Row>();
    if (selected == i) selected = -1;
    else if (selected > i) --selected;
    view.live();
    dirty = true;
}
void App::add() {
    if (cfg.target_count>=MAX_TARGETS) return;
    auto& t = cfg.targets[cfg.target_count++];
    t = TargetConfig{};
    strcpy(t.ip,"1.1.1.1");
    dirty = true;
}
void App::set_profile() {
    if (busy()) return;
    char gateway[PROC_IP_LEN]{};
    if (!default_gateway(gateway)) { message = "Gateway IPv4 non disponibile"; return; }
    auto custom = cfg.targets[cfg.target_count-1];
    cfg.target_count = 3;
    const char* hosts[] = {gateway,"8.8.8.8","1.1.1.1"};
    const char* names[] = {"Gateway","Google DNS","Cloudflare"};
    for (int i=0;i<3;++i) {
        cfg.targets[i] = TargetConfig{};
        strcpy(cfg.targets[i].ip,hosts[i]);
        strcpy(cfg.targets[i].label,names[i]);
    }
    if (custom.ip[0] && std::none_of(hosts,hosts+3,[&](auto ip){return !strcmp(ip,custom.ip);}))
        cfg.targets[cfg.target_count++] = custom;
    for (auto& row : rows) row = std::make_unique<Row>();
    view.live();
    selected = -1;
    dirty = true;
}
bool App::update() {
    bool changed = false;
    for (int i=0;i<cfg.target_count;++i) {
        auto& r = *rows[i];
        if (!r.worker) continue;
        // Observe completion before draining, so the final queue cannot be missed.
        bool done = r.worker->done();
        r.worker->take(batch);
        for (auto& result : batch) {
            auto s = result.sample;
            r.endpoint = std::move(result.endpoint);
            r.history.add(s,cfg.rolling_avg,cfg.max_points,false);
            const auto& st = r.history.stats;
            if (r.log.active() && !r.log.write(s,r.endpoint,st)) {
                r.log.close();
                message = "Scrittura CSV interrotta. Verifica spazio e permessi.";
            }
            if (!cfg.alerts) continue;
            std::string alert;
            if (st.streak>=cfg.alert_after && !r.down_alert) {
                alert = "Nessuna risposta";
                r.down_alert = true;
            } else if (s.ok() && r.down_alert) {
                alert = "Connessione ripristinata";
                r.down_alert = false;
            } else if (s.ok() && s.ms>=cfg.critical && !r.slow_alert) {
                alert = "Latenza elevata ("+std::to_string(s.ms)+" ms)";
                r.slow_alert = true;
            }
            if (s.ok() && s.ms<cfg.warning) r.slow_alert = false;
            if (!alert.empty()) desktop.notify(r.source+" - "+alert);
        }
        if (!batch.empty()) {
            r.history.update_recent();
            changed = true;
        }
        if (done) {
            changed = true;
            r.worker.reset();
            r.stopping = false;
            r.history.flush(cfg.max_points);
            if (!r.log.close()) message = "Chiusura CSV non riuscita";
            if (r.removing) {
                r.removing = false;
                int count = cfg.target_count;
                remove(i);
                if (cfg.target_count<count) --i;
            }
        }
    }
    return changed;
}
