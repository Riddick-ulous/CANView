# CANView implementieren · virtueller DICV3, anschließend Hardware-in-the-Loop

Arbeite im bereitgestellten **CANView-Projektordner**. Lies zuerst die dortigen Arbeitsregeln und den aktuellen Stand. Verwende die mitgelieferten Dokumente als Spezifikation:

- `01-anforderungen.md`, `02-architektur.md`, `03-schnittstellen.md`, `04-oberflaeche.md`, `05-validierung-und-roadmap.md`
- `06-bms-master-panel-vertrag.md` und `bms-master.panel.json` für die Panelintegration
- `bms-master-vorschau.html` als visuelle Referenz und Offline-Demo

Der Dokumentensatz kann im Projektwurzelordner oder unter `docs/` liegen. Prüfe Versionen, statt aus älteren Abschriften zu implementieren. Phase 1 ist der Auftrag für diese Implementierung. Phase 2 ist der anschließende Hardwareauftrag, für den später eine separate Freigabe und ein konkreter Prüfaufbau vorliegen.

## Phase 1 · Trockenimplementierung

Baue eine startbare Windows-x64-Anwendung mit **C++20-Core**, **PySide6-GUI** und **lokaler Named-Pipe-API**. GUI und Headless-Client verwenden dieselben Core-Operationen. Verwende ein virtuelles DICV3-Backend und einen deterministischen virtuellen Gegenknoten mit injizierbarer Zeit. In dieser Phase werden Sendeaufträge ausschließlich in der Simulation verarbeitet.

### 1. Erster lauffähiger Durchstich

1. Richte Projektstruktur und Abhängigkeiten nachvollziehbar ein. Stelle je einen dokumentierten, reproduzierbaren Befehl für Build, App-Start und Tests bereit. Nutze bestehende Dateien und Regeln im Projekt.
2. Implementiere in diesem Durchstich Discovery, Kanal öffnen/schließen, explizite TX-Freigabe, Rohframe-RX, Einzel-TX, TX-Evidenz, Stop All und den Ereignisstream. Halte Zustände, Sequenz und Epoche im Core. GUI und Headless-Client sollen denselben Ablauf auslösen können.
3. Lege feste Referenzfixtures an. Der virtuelle Peer sendet Standardframe `0x321`, DLC 3, Payload `11 22 33`. Er erscheint genau einmal als DICV3-RX. Die App sendet `0x322`, DLC 3, Payload `A1 B2 C3`. Der Frame erscheint als DICV3-TX und wird genau einmal vom virtuellen Peer beobachtet. Unterscheide Auftrag, Backend-Annahme und beobachtetes Ergebnis.
4. Vervollständige den v1-Vertrag für diesen Pfad mit Request-/Response-/Event-Beispielen und einem unabhängig ausgewerteten Bridge-Binärvektor samt CRC. Teste auch Fragmentierung, fehlerhaften Rahmen, Epochwechsel und Stop/Reconnect.

### 2. Analysieren und senden

- Implementiere DBC-Import und -Bindung, Roh-/Signalinspektion, Trace und Filter, Plot und Zeitcursor. Lege eine kleine DBC-Fixture mit unabhängig erwarteten Bytes und Signalwerten an. Teste Decoder- und Encoderpfad sowie Fehler- und Lückenverhalten.
- Setze die UI gemäß `04-oberflaeche.md` um. Der Cluster-Manager-Stil ist die Referenz. Die Live-Graphen bewegen das sichtbare Zeitfenster weich mit bis zu 30 Hz. Messpunkte behalten ihre Originalzeitstempel. Zoom/Pan hält den sichtbaren Ausschnitt fest und „Zu Live“ setzt das Mitscrollen fort. Trace und Plot springen über dieselbe Frame-Referenz zur Messstelle.
- Implementiere zyklisches Senden und die vereinbarte Generatorsemantik über denselben Core-Vertrag. Teste im Simulator 1-ms-Sollslots, fehlende Slots ohne Nachholburst, Stop All, Überlast, Rückstau und Reconnect ohne automatische TX-Freigabe. Melde diese Ergebnisse als virtuelle Nachweise.

### 3. BMS-Panel als zweiter virtueller Abnahmefall

- Importiere `bms-master.panel.json` und nutze die acht Ansichten als Referenz für Panelrenderer, DBC-/Kanalbindung, Condition Lights, Werte, Plots, Fachtabellen und registrierte Aktionen. Zeige „Aus“, „unbekannt“, „veraltet“ und „Datenlücke“ unterscheidbar. Geplante Prüfaktionen bleiben erkennbar gesperrt.
- Betreibe die Demo mit einem isolierten virtuellen BMS und synthetischen Messquellen. Ein Panel-Button und ein Headless-Client starten dieselbe Aktion. Abnahmefälle sind `baseline.lv` und ein simulierter Schaltpfad mit korreliertem Serviceauftrag und dokumentiertem Abbruch.
- Implementiere und teste die vereinbarte gemeinsame Alive- und Sequenzvergabe für Keepalive und Einzelbefehle. Der Core verwaltet Run-Zustand, Fristen, Stop und Belege. Simulationsergebnisse sind eindeutig als Demo markiert. Flash-/Deployment-Aufrufe bleiben simuliert.

### Abschluss von Phase 1

Führe Build, App-Start und die vereinbarten Tests aus. Berichte konkret, welche Abläufe funktioniert haben, welche noch offen sind und mit welchen Befehlen sich der Stand reproduzieren lässt. Dokumentiere getroffene Schnittstellenentscheidungen und Abweichungen zur Spezifikation. Halte einen reproduzierbaren virtuellen Referenzlauf für den späteren Vergleich mit Hardware bereit. Phase 1 endet mit der virtuellen Abnahme.

## Phase 2 · Geplanter DICV3-Hardware-in-the-Loop-Test

Beginne Phase 2 nach Freigabe durch den Nutzer und sobald der reale Prüfaufbau verfügbar ist. Stelle das bestehende DICV3-Firmwareprofil und seinen Rückweg sicher, bringe das separate Bridge-Image in Betrieb und prüfe den Runtime-Attach am laufenden Target. Der Attach darf keinen Reset oder CPU-Halt auslösen. Flashen ist ein eigener bewusst gestarteter Vorgang.

**Prüfaufbau:** Windows-CANView ↔ Programmer/SWD ↔ DICV3 ↔ terminierter Classical-CAN-Bus ↔ PCAN ↔ externes Prüfprogramm. Der PCAN ist der externe Buspartner. CANView öffnet den realen DICV3-Adapter. Starte mit der abgestimmten Bitrate aus dem DICV3-Profil, vorgesehen sind 1 Mbit/s.

1. Stelle Discovery, Attach und Kanalöffnung her. Notiere Boardrevision, Firmwarestand, Probe und tatsächliche Busparameter.
2. Wiederhole die Referenzframes bei geringer Last in beide Richtungen. PCAN `0x321` erscheint als DICV3-RX in CANView. CANView `0x322` erscheint als DICV3-TX und ist am PCAN mit unveränderten Bytes sichtbar. Prüfe danach kurze Folgen, Stop All und Reconnect. Halte Busbeobachtung und Controller-Evidenz separat fest.
3. Bestimme das nachhaltig verlustfreie SWD-Profil separat. Dokumentiere Framerate, DLC-Mix, Pausen und die Verlustschicht. Die 60-%-Referenzlast ist ein separates Leistungsprofil. Für höhere Last oder CAN FD ist ein entsprechend qualifizierter schnellerer Link wie USB auf einem geeigneten eigenen Target vorgesehen.
4. Weise reales 1-ms-TX getrennt mit unabhängiger Hardware-Zeitbasis nach. Kriterien sind genau ein Frame je Sollslot, vollständige Slotfolge, Abstand höchstens 2 ms und kein Nachholburst. Hardware-BMS-Prüfungen folgen auf einem qualifizierten eigenen FD-Target mit bestätigtem Firmware-, DBC- und Fixture-Profil.
