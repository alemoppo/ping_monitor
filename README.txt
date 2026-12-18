PING MONITOR
============

Desktop per Windows x64, C++17 con SDL2, Dear ImGui e OpenGL 3.
La versione principale si trova in src/. ping.py è il prototipo Python originale.
Il programma usa il DPI del monitor corrente. Spostando la finestra tra schermi
con ridimensionamenti diversi, ridisegna font e spaziatura alla scala corretta.

AVVIO E DISTRIBUZIONE
---------------------
Apri bin/ping_monitor.exe. Per distribuire la build MinGW di questo progetto
copia l'eseguibile e bin/SDL2.dll nella stessa cartella. I runtime GCC, C++
e pthread sono collegati staticamente. Le dipendenze di sistema di Windows e
un driver OpenGL compatibile restano necessari.

    mingw32-make -j4 package

Crea build/ping_monitor-win64.zip con l'eseguibile, SDL2.dll e le licenze.
Estrai lo ZIP prima di avviare l'applicazione. Il target usa tar.exe di Windows.

Le impostazioni in ping_monitor.ini e la directory sessions/ sono relative
alla cartella di lavoro del processo. Se avvii il programma da un collegamento,
usa una cartella di lavoro scrivibile. Il file INI è compatibile con le chiavi
precedenti. Le nuove opzioni di registrazione, avvio dei ping e notifiche sono
disattivate in origine.

COMPILAZIONE
------------
In PowerShell con il toolchain MinGW-w64 di MSYS2 installato, ad esempio

    $env:Path = "C:\msys64\mingw64\bin;" + $env:Path
    mingw32-make -j4
    mingw32-make run

Sono necessari g++ e mingw32-make per Windows. Le librerie sono incluse in
vendor/ (SDL2 2.32.10 e Dear ImGui). Il Makefile usa cmd.exe per le ricette.
I sorgenti dell'applicazione sono compilati come C++17.
Le ricompilazioni sono incrementali. mingw32-make clean elimina gli oggetti
gli eseguibili e lo ZIP generati. Mantiene impostazioni, DLL e sessioni.

    mingw32-make -j4 test
    mingw32-make -j4 smoke

Il primo comando esegue test numerici, di persistenza, grafica ImGui senza
finestra, stop e rimozione durante il monitoraggio. Richiede il loopback
IPv4 e IPv6 e ping.exe italiano o inglese. Il test di Stop durante un timeout
si esegue se l'indirizzo di prova è instradato al loopback e non risponde.
Non vengono inviati ping esterni.
Il secondo apre temporaneamente una finestra di test, misura CPU di processo
in percentuale di un core e working set, minimizza, ripristina e si chiude.
Usa solo 127.0.0.1 e ::1, senza caricare le preferenze personali. Scrive una
cattura della propria finestra in build/smoke.bmp. I file dei test sono in build/.
I consumi variano con GPU, driver, dimensioni della finestra e carico.

USO
---
- Aggiungi fino a quattro destinazioni con + Target. Imposta indirizzo, nome
  facoltativo e intervallo da 0,1 a 3600 secondi. Go avvia una nuova sessione
  e sostituisce lo storico della riga. Ferma la riga per modificare l'indirizzo.
- ICMP attivo usa le API Windows per IPv4 e IPv6. Con un hostname il DNS viene
  aggiornato ogni minuto, con preferenza IPv4 e nuovo tentativo dopo 5 s in
  caso di errore. Se l'API nativa non è disponibile o non è accessibile,
  il programma prova ping.exe sullo stesso IP risolto. Disattiva ICMP per
  forzare questa modalità. L'output italiano e inglese è supportato.
  Le risposte sotto 1 ms valgono 0.
- Inserendo un nome di processo, ad esempio programma.exe, Go sostituisce
  il nome con gli IP remoti delle connessioni TCP IPv4 stabilite e aggiunge
  le righe libere necessarie. È una fotografia al momento dell'avvio.
  La tabella UDP di Windows riporta solo endpoint locali. Per una destinazione
  esclusivamente UDP inserisci l'IP remoto direttamente. La misura resta ICMP.
- Stop interrompe l'attesa tra i ping e scarta un eventuale ping ICMP ancora
  in corso. Windows può completare la richiesta in background. Se nel frattempo
  è in corso una risoluzione DNS, la riga si libera quando questa termina.
  Reset riparte da zero e, se registri, apre un nuovo file. X rimuove la riga.
- Il profilo Diagnostica sostituisce le righe dopo conferma. Include il gateway
  IPv4 della rotta verso 8.8.8.8, Google DNS, Cloudflare e l'ultima destinazione
  configurata se diversa. Se il gateway non è disponibile il profilo resta intatto.
- Clicca T1, T2, T3 o T4 per leggere le statistiche dettagliate della riga,
  il registro delle ultime 64 interruzioni o scegliere la traccia per il CSV.
  Clicca nuovamente la traccia selezionata per nascondere i dettagli e lasciare
  più spazio al grafico. I pulsanti CSV richiedono una traccia selezionata.
  La spunta colorata controlla la visibilità. La raccolta rimane attiva.

GRAFICO E STATISTICHE
---------------------
Ogni punto riassume un gruppo di N tentativi consecutivi, da 1 a 512.
Al termine viene mostrato anche il gruppo incompleto. Cambiare N chiude il
gruppo corrente. Ogni traccia conserva da 5 a 512 punti indipendenti in RAM.
Riducendo il limite si conservano i più recenti. I campioni grezzi sono tenuti
solo per lo storico corrente, il gruppo aperto e la finestra statistica recente.

L'asse X mostra i secondi rispetto al punto più recente (0 s). Il registro
indica i secondi trascorsi dal primo campione. Data e ora restano nei dati
di sessione per il calcolo degli intervalli e per i CSV. L'orologio monotono
regola la cadenza di invio. Se una risposta è lenta o scade il timeout di 3 s,
si saltano le scadenze superate senza sovrapporre ping sullo stesso target.
La finestra temporale in secondi e il massimo Y in millisecondi accettano 0
per la scala automatica. La finestra è limitata dai dati ancora in memoria.

- Rotella per lo zoom, trascinamento per scorrere, Riprendi per tornare dal vivo.
  Pausa grafico congela le tracce. Le statistiche e il CSV continuano ad aggiornarsi.
- Passa il puntatore su un punto per leggere campioni e quartili. Il box va
  dal 25° al 75° percentile con mediana e baffi min/max. I percentili usano
  interpolazione lineare. Il punto rappresenta media o mediana secondo le preferenze.
- Le soglie arancione e rossa sono configurabili. Croce rossa per perdita,
  arancione per errore senza perdita. I gruppi senza risposte sono sullo zero.
  La legenda riporta minimo, media, massimo e perdite dei soli punti visibili.
- Media, minimo, massimo, deviazione standard della popolazione e jitter sono
  calcolati sulle risposte valide della sessione. Il jitter è la media delle
  differenze assolute fra risposte valide successive. P95, P99 e perdita recente
  coprono gli ultimi 60 secondi rispetto all'ultimo campione.
- La perdita considera timeout e destinazioni irraggiungibili. Errori DNS,
  di sistema e di lettura dell'output sono separati. La disponibilità temporale
  è stimata dal primo all'ultimo risultato. Un'interruzione parte dalla prima
  perdita e termina con la prima risposta valida. Un server può filtrare ICMP
  pur offrendo un servizio funzionante.

BACKGROUND E SESSIONI
----------------------
La modalità compatta resta in primo piano. Con la riduzione nell'area di
notifica attiva, minimizza e clicca sull'icona per ripristinare. Chiudendo la
finestra si esce. Le notifiche di Windows sono facoltative e dipendono dalle
impostazioni di sistema. Segnalano la soglia critica, il numero configurato
di perdite consecutive e il ripristino. La latenza genera un nuovo avviso
solo dopo essere scesa sotto la soglia di avviso. L'avvio automatico riguarda
i ping all'apertura dell'applicazione e non modifica l'avvio di Windows.

Il grafico si ridisegna per eventi, con un limite di circa 60 FPS durante
l'interazione o 15 FPS a basso consumo. Da minimizzato o nascosto continua
la raccolta senza rendering.

Esporta CSV salva in sessions/ tutti i campioni ancora in memoria per T1-T4
secondo la selezione, incluso il gruppo parziale. Per conservare sessioni
lunghe abilita la registrazione nelle impostazioni prima di avviare i ping.
Ogni traccia ha un file progressivo con rotazione ogni 100.000 righe.
I file rimangono su disco finché l'utente li conserva. Contengono IP e orari.

Le colonne includono timestamp Unix in millisecondi, target, IP risolto
(in registrazione), stato, RTT, transizioni DOWN/UP, totali, media e durata
delle interruzioni. L'ultima riga contiene il riepilogo cumulativo.
Apri CSV a monitoraggio fermo per caricare un singolo file nella traccia
selezionata. Il riepilogo viene ricalcolato sulle righe del file. Il grafico
usa il raggruppamento e la capacità correnti. Il caricamento lascia invariato
l'indirizzo configurato per il prossimo Go.

LICENZE
-------
Progetto in LICENSE. SDL2 è distribuita con licenza zlib, Dear ImGui con
licenza MIT. I rispettivi testi sono nelle directory vendor/.
