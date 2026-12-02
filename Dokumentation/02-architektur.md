# 02 · Architektur

Entwurf · [Anforderungen](01-anforderungen.md) · [Schnittstellen](03-schnittstellen.md) · [Oberfläche](04-oberflaeche.md) · [Validierung](05-validierung-und-roadmap.md)

## Stack-Entscheidung E-01

| Aspekt | C++20-Core x64 + PySide6 | C#/.NET x64 + WPF | CPython-Core x64 + PySide6 |
| --- | --- | --- | --- |
| Gerätetransport | Native Windows-Transportgrenze für den eigenen SWD-/RTT-Pfad und optionale USB-/UART-Backends. | Ebenfalls über lokalen Bridge-Prozess möglich. | Transport und Binärprotokoll sind möglich; die Last- und Timingbetrachtung der Host-Kette bleibt. |
| DBC | dbcppp (MIT) als Kandidat für Import und Bit-Codec, validiert gegen feste Vektoren und optional cantools im Test. Codec-Zweig für Encoding, Multiplexing und Grenzfälle im ersten Meilenstein bestätigen. | DbcParserLib (MIT) als Kandidat. Gleiche Codec-Prüfung. | cantools (MIT) mit eigener Indexierung, Versionierung und Grenzvalidierung. |
| UI und Paketierung | Native Core-EXE (MSVC/CMake) und PySide6 mit Qt Widgets und QSS wie im Cluster Manager. x64-Paket testet MSVC-Laufzeit, Qt und das konfigurierte Debug-Backend. | Self-contained Windows-Publish möglich. WPF (MIT), eigener XAML-Stil und Plot. | Einfache Übertragung des Qt-Stils. DLL-Bitness, Python-Wheels und Qt-Paket prüfen. |
| Last und Tests | Vorallokierte Batches, frei planbare Worker, kein Interpreter und keine GC-Pausen im nativen Datenpfad. Speicher- und ABI-Tests gehören zur Abnahme. | Gute CPU-Parallelität, Aufwand für allokationsarme Hotpaths und Kontrolle von GC-Effekten. | Für RX eines Classical-Kanals grundsätzlich messbar plausibel. Kombinierte Fragmentierung durch Python-Objekte, GIL, Serialisierung und 1-ms-TX erhöht den Profilierungsaufwand. |

**Entscheidungsvorschlag.** C++20-Core mit PySide6-GUI im separaten Prozess. Der Core besitzt Transportsitzung, Rohdaten, Messzeitabbildung, DBC und Sendepläne. Der DICV3 besitzt bxCAN, Erfassungszeit und 1-ms-Sollslots. Das Windows-Paket benötigt die konfigurierte Probe-Toolchain. Bei Weitergabe Lizenzen und Paketierung der tatsächlich verwendeten Qt-, Compiler- und Debug-Komponenten prüfen.

[Qt for Python und Lizenzen](https://doc.qt.io/qtforpython-6/) · [Qt Deployment](https://doc.qt.io/qtforpython-6/deployment/deployment-pyside6-deploy.html) · [dbcppp](https://github.com/xR3b0rn/dbcppp) · [cantools](https://github.com/cantools/cantools) · [DbcParserLib](https://github.com/EFeru/DbcParser) · [WPF](https://github.com/dotnet/wpf) · [.NET Publish](https://learn.microsoft.com/en-us/dotnet/core/deploying/single-file/)

## Einordnung des 1-ms-Lastfalls

Bei 500 kbit/s entsprechen 60 % rund 300.000 übertragenen Bit/s. Ein 8-Byte-Classical-Frame mit 11-Bit-ID belegt inklusive Intermission 111 Bit vor Stuffing. Mit einem konservativen Stuffing-Budget von bis zu 24 Bit ergibt das rund 2.200 bis 2.700 Frames/s, wenn der Verkehr ausschließlich aus solchen Frames besteht. Ein einzelner 1-ms-Strom dieses Typs belegt rund 22–27 % des Busses. Andere IDs, DLCs, Bitraten, Bitmuster und Fehlerframes verändern die Rate. Kurze Frames können bei gleicher Buslast mehr RX-Ereignisse erzeugen. Das Abnahmeprofil misst die Last auf dem Bus und zählt Frames unabhängig davon. [CiA Classical CAN](https://www.can-cia.org/can-knowledge/can-cc) · [CiA-Fachbeitrag zur Framezeit mit Bit-Stuffing](https://www.can-cia.org/fileadmin/cia/documents/proceedings/2015_oikonomidis.pdf)

**RX.** Ein 1-ms-Stream braucht lückenlose Erfassung im qualifizierten Lastprofil. Die Bridge erfasst vollständige Frames im bxCAN-Empfangspfad mit geräteseitigen Zeitstempeln. Windows liest kompakte Batches und speichert jedes gelieferte Ereignis. GUI und API rendern bzw. konsumieren entkoppelt.

**TX.** Sollslot und Controller-Übergabe auf der MCU-Zeitachse messen. Für den ersten funktionalen Nachweis bestätigt der externe PCAN den Empfang. Die spätere Timingqualifikation braucht eine unabhängige, dafür geeignete Buszeitbasis, etwa Vector. Der Host lädt Plan, Freigabe und Lease. Der DICV3 plant die Slots lokal.

## Zwei Implementierungsschritte

1. **Trockenimplementierung.** C++-Core, PySide6-GUI und API gegen ein virtuelles DICV3-Backend bauen. Ein deterministischer Gegenknoten sendet RX-Fixtures und erfasst lokale TX-Versuche. Das Backend nutzt dieselben Ereignisse, Zustandsübergänge und Bridge-Nachrichten wie der reale Adapter. Die Tests können eine kontrollierte Uhr, Fragmentierung, Rückstau, Verlust und Reconnect einschleusen. Der Deploy-Job ist in dieser Phase simulierbar.
2. **Hardware-in-the-Loop.** Programmer über SWD an das DICV3, PCAN an dessen Classical-CAN-Bus. Im Tool verwendet dieselbe UI/API den realen DICV3-Transport. Ein separates Prüfprogramm am PCAN sendet und beobachtet. Erst den Roh-Roundtrip bei geringer Last nachweisen, danach Timing- und Transportgrenzen ermitteln.

## Projektpanels und Prüfläufe

Der ursprüngliche CAPL-Panel-Wunsch wird über versionierte Projektpakete erfüllt. Die [BMS-Master-Referenz](06-bms-master-panel-vertrag.md) liefert Ansichten, Widgets, Aktionen, Prüfprofile und Prüfdefinitionen. Ein Validator im Core legt die logischen Kanal-/DBC-Bindungen fest und liefert je Widget oder Aktion Auflösungs- und Capability-Status. Die GUI hält Renderer, Layout und Nutzerinteraktion. Auch ein Headless-Client kann ein Panel öffnen und dieselbe Prüfaktion starten.

Die Signalprojektion im Core liefert kohärente Snapshots und fortlaufende Batches mit Qualität, Zeit, Epoche und Referenz auf den Rohframe. GUI-Drosselung und Anzeige-Pause wirken auf Präsentation und Abonnement. Der Runner konsumiert stattdessen den Core-Ereignisstrom und wartet auf frische Werte nach dem jeweiligen Schrittcursor. Durch diesen Pfad lässt sich dasselbe Szenario deterministisch aus einem isolierten BMS-Simulator ausführen. Replay bleibt Beobachtung.

Der Runner ist ein Zustandsautomat im Core mit eigener begrenzter Ereignisqueue. Er pinnt Panelrevision, DBC, Bus-/DUT-Epoche, Prüfprofil und Ressourcen für die Laufdauer. Registrierte Handler führen Schritte aus. Der kanalspezifische Service-Broker besitzt die Alive- und Sequenzvergabe und koordiniert Keepalive und Einzelbefehle. Zeitkritische Busplanung verbleibt an der Geräte-/Transportgrenze. Ein gemeinsamer Zähler hat genau einen Eigentümer pro Kanal und Epoche. Eine Aufteilung des Keepalives auf das Gerät und der Einzelbefehle auf den Host ist nur mit gemeinsamem atomaren Versand- und Zählervertrag zulässig. [API-Vertrag](03-schnittstellen.md#projektpanel-und-prüflauf-api)

Reale Prüfläufe nutzen eine erneuerbare Run-Owner-Lease und reservieren ihre Sender, Service-IDs und benötigten Fixture-Kanäle. Der Core prüft bei jedem schreibenden Schritt aktive Lease und gebundene Freigaben. Run-Stop, Verlust der Lease oder der erwarteten Epoche starten den definierten Abbruch mit begrenzter Cleanup-Frist. Globales Stop All sperrt weitere Busübergaben sofort und erfasst offene Cleanup-Evidenz. Der Ergebnisdatensatz trennt Auftragsannahme, Busbeobachtung, Serviceantwort und physische Messung. Externe Messbelege kommen über registrierte Quellen oder versionierte Benutzereingaben.

## DICV3 als erste Hardware

Der erste Adapter ist der DICV3 aus [Riddick-ulous/DICV3, Commit d51454e](https://github.com/Riddick-ulous/DICV3/tree/d51454e13d933ebba6de13448f6a87948dbcf0af). Das CubeIDE-Projekt verwendet STM32F072RB, MCP2562 im PCB, HSE 16 MHz, einen 48-MHz-APB1-Takt und bxCAN auf PA11/PA12. Die Firmware konfiguriert Prescaler 4, BS1 6, BS2 5, SJW 1 und damit 1 Mbit/s. Der Nutzer hat TX/RX bereits mit Vector geprüft. Brücke, neue RX-Zeitbasis, Datenrate und 1-ms-Senden sind neue Abnahmepunkte. [CubeMX-Profil](https://github.com/Riddick-ulous/DICV3/blob/d51454e13d933ebba6de13448f6a87948dbcf0af/Firmware/DICV3Firmware.ioc) · [CAN-Quelle](https://github.com/Riddick-ulous/DICV3/blob/d51454e13d933ebba6de13448f6a87948dbcf0af/Firmware/Core/Src/CAN.c) · [ST-Referenzhandbuch RM0091](https://www.st.com/resource/en/reference_manual/rm0091-stm32f0x1stm32f0x2stm32f0x8-advanced-armbased-32bit-mcus-stmicroelectronics.pdf)

### Laufzeittransport und Bridge-Image

Start mit einem separaten DICV3-Bridge-Image auf Basis des vorhandenen Board-Builds. Pinmux, Clock, Transceiverpfad und den belegten HAL-/Mailbox-Pfad wiederverwenden. Der Bridge-Modus besitzt bxCAN exklusiv und lässt die normale Display-Anwendung mit ihren periodischen IDs und GPIO-Aktionen aus. Der bestehende DICV3-Build bleibt die Regression und der dokumentierte Rückweg. Der DICV3-Pinmux und die PCB-Netze lassen eine native USB-Erweiterung nur mit geänderter Pinführung zu. Die VCP-Namen am Debug-Stecker haben im abgelegten Layout keinen MCU-Endpunkt. SWD mit einem für laufenden CPU-Zugriff qualifizierten Probe-/Toolpfad ist der erste Transportversuch. OpenOCD RTT ist ein Kandidat. Eine UART-/USB-Lösung setzt nachgewiesene Hardwareverdrahtung voraus. [DICV3-PCB](https://github.com/Riddick-ulous/DICV3/blob/d51454e13d933ebba6de13448f6a87948dbcf0af/ECAD/DIC/DIC.kicad_pcb) · [OpenOCD RTT](https://www.openocd.org/doc/html/General-Commands.html#Real-Time-Transfer-_0028RTT_0029)

Die Firmware publiziert Binärbatches aus einem begrenzten Ring. Ein voller RX-Ring lässt neue Records aus, zählt die Verluste und blockiert die ISR nicht. Bei 1 Mbit/s, 60 % Last und 8-Byte-Standardframes ergeben sich rund 4.400–5.400 Frames/s. Bei 20 Bytes pro Record sind das ungefähr 88–108 kB/s reine Record-Daten. Kurze Frames erhöhen die Record-Rate. SWD dient zunächst der Funktionsabnahme. Sein dokumentiertes Betriebsprofil leitet sich aus gemessenem Durchsatz, DLC-Mix, Pausen zwischen Reads, Puffer und Drop-Zählern ab. Der Desktop warnt bei Überschreitung der qualifizierten Grenzen. Steuerung, Status und Stop haben bei Rückstau reservierte Kapazität. Für höhere Aufzeichnungslast wird ein schnellerer, auf dem jeweiligen Board angebundener Transport wie USB qualifiziert. [Durchsatzabnahme](05-validierung-und-roadmap.md#messziele-vorschlag)

### Lokaler bxCAN-Scheduler

Der Core lädt einen versionierten Plan vor dem Start. Ein Geräte-Timer setzt die Sollslots. Für den ersten Timingnachweis genügen feste Rohpayloads und ein optionales Slot-/Zählerfeld. Die Firmware meldet je Plan, welche dynamischen Felder sie ausführen kann. DBC und Payload-Kompilierung bleiben auf dem Host. Timer-, Empfangs- und TX-Ereignispfad haben begrenzte Laufzeit und dokumentierte Prioritäten.

Je schneller Sender höchstens eine ausstehende Hardwareübergabe und kein Rückstau im Applikations-FIFO. Das bestehende FIFO wird für normale Firmware-Regressionsprüfungen verwendet. Der Bridge-Scheduler nutzt dieselbe HAL-/bxCAN-Hardwaregrenze mit fristgebundener Mailbox-Zuordnung. Bei belegtem Vorgänger Slot auslassen, Fehler zählen und den belegten Abort-/Completion-Status prüfen. Ein bereits gestarteter Frame kann noch enden. Bei ungeklärtem Status Lauf stoppen. Slotindex und Annahmezähler sind getrennt. Stop, Bus-off, Watchdog und Lease-Verlust sperren weitere Übergaben. [STM32F0 RM0091](https://www.st.com/resource/en/reference_manual/rm0091-stm32f0x1stm32f0x2stm32f0x8-advanced-armbased-32bit-mcus-stmicroelectronics.pdf)

## Komponenten und Nebenläufigkeit

~~~mermaid
flowchart TD
    G["PySide6 GUI"] -->|Befehle| P["Lokale API im Core"]
    S["Externe Skripte"] <-->|Befehle und Abos| P
    P -->|Status und Ansichten| G
    P --> C["Sitzung und Senderrevisionen"]
    C --> T["TX-Scheduler und Payload"]
    T --> I["Kanal-I/O und Adapter"]
    I -->|Treiberstatus| T
    I -->|RX und Ereignisse| R["Roh-Ring und Sequenz"]
    R --> D["Trace-Index und DBC-Auswertung"]
    R --> W["Aufzeichnung ab M3"]
    D --> P
~~~

| Grenze | Verantwortung |
| --- | --- |
| GUI-Prozess | Qt-Hauptthread zeichnet und bedient. IPC-Reader/Writer außerhalb des Qt-Hauptthreads. Ein zusammengeführtes Update pro GUI-Takt aktualisiert sichtbare Daten. |
| Core-Steuerung und IPC | Ein autoritativer Sitzungszustand, Projekt-/Senderrevisionen, Lease je Kanalepoch und begrenzte Client-Streams. Headless als Benutzerprozess. GUI schließt standardmäßig einen von ihr für den interaktiven Betrieb gestarteten Core geordnet, beim separat gestarteten Headless-Core meldet sie sich ab. |
| Host-Planung und MCU-Scheduler | Der Core validiert und kompiliert Payload-Masken und Generatorparameter vor dem Start. Der Transportworker lädt Plan, Konfiguration und Lease. Der DICV3 bestimmt Slotzeit, Payload-Schritt und Mailbox-Übergabe; die virtuelle Bridge ersetzt ihn im Test. |
| I/O-Worker pro offenem Kanal | Einziger Host-Aufrufer für Open/Read/Write/Close und Kanalstatus. Kurze RX-Batches, reservierte Steuer-/Evidenzkapazität und priorisierte Stop-Nachrichten. I/O wartet auf Daten, Steuerung und Heartbeat, die 1-ms-Frist liegt auf dem DICV3. |
| Analyse-Worker | Batchweise Analyse aus dem Roh-Ring mit eigenem Cursor. Dekodiert ausgewählte Signale einmal je Frame und Revision. Signalprojektionen versorgen GUI, API und Prüflauf. Letztwertindex und Quellstatistiken sind von GUI-Filtern unabhängig. |
| Panelauflösung und Prüflauf | Core-seitiger Validator, Widget-/Action-Bindungen, Ressourcenbesitz und Run-Zustand. Signalereignisse und Fristen werden außerhalb des GUI-Threads verarbeitet. Der Service-Broker serialisiert gemeinsame Transaktionen am jeweiligen Kanal. |
| Aufzeichnungs-Worker (M3) | Separater begrenzter Cursor bzw. Puffer, schreibt rohe Frames, Zeitdomänen, Bindungswechsel, TX-Ereignisse und Lücken. Dateisystemlatenz bleibt außerhalb des I/O-Pfads. |
| Dongle-Deployment | Separater Host-Job mit versioniertem Template und Boardprofil. Adapter-I/O und Scheduler warten nicht auf Codegenerierung, Compiler oder Programmer. Zugriff auf konkrete Programmierprobe und Target wird je Job exklusiv verwaltet. |

PySide6 läuft getrennt vom C++-Core. Der Transportworker liest Batches in vorallokierte Raw-Slots, registriert Sequenzlücken und übergibt ohne Warten auf GUI oder Dateien. DBC-Import, Streamserialisierung und Dateisystem laufen außerhalb dieses Workers. Auf dem DICV3 sind RX-FIFO-Overrun, Firmware-Ringverlust und Transportlücke getrennte Zähler. CPU-Auslastung, Drain-Latenz, Queue-Hochwasserstände und Probe-/Toolversion gehören zur Diagnose.

## Mess- und Betriebszeit

- **Host-Monotonie.** Ein gemeinsamer Host-Zeitursprung pro Core-Instanz für Fristen, Stop, Trace-Eingang und Diagnose. UTC-Anker bei Sitzungsstart für Export und Orientierung. Vorschlag: `QueryPerformanceCounter` und absolute Slots im QPC-Zeitbezug, je Wait verbleibende Zeit neu bestimmen. Nach jedem Wake-up Frist prüfen. Windows-, Treiber- und USB-Jitter separat messen.
- **Adapterzeit.** Rohwert, Tick-Einheit, `clockDomain`, `channelEpoch`, Auflösung und Herkunft erhalten. Pro Domain Wrap nach Adapterformat behandeln, bei Reset/Disconnect neue Epoche. Für Plot/Δ innerhalb einer Domain Adapterzeit bevorzugen. Abbildung auf Hostachse pro Epoche über Anker bei frühem RX plus Drift-/Qualitätsprüfung, mit Host-Eingangszeit als explizitem Fallback. USB-/Treiberverzug begrenzt die Aussagekraft zwischen Zeitdomänen. Host-basierte TX-Auftragszeit und Adapterzeiten bleiben als verschiedene Quellen erkennbar.
- **Chronologie.** Normalisierte Ereignisse bekommen eine global steigende `seq` des Core-Eingangs. Die Live-Trace bleibt in dieser Eingangsreihenfolge stabil. Messzeit und Verspätung werden ausgewiesen. Für Plot pro Quelle nach Messzeit sortieren, verspätete Punkte bei ausreichender Historie nachtragen. Δ in der Trace bezieht sich auf das vorherige sichtbare Datenereignis derselben Zeitdomäne und Epoche. Bei fehlender Vergleichbarkeit bleibt Δ leer. Letztwert-Zykluszeit läuft auf ungefilterten, vergleichbaren Frame-Zeitpunkten. Keine Zyklusmessung über eine bekannte Lücke oder einen Reconnect.
- **DICV3.** Die Bestands-App verwendet im RX-Pfad `HAL_GetTick()` in Millisekunden. Die Bridge erfasst einen monotonen Hardwaretimer-Tick beim FIFO-Auslesen. TIM2 ist im Bestand bereits auf 1 MHz und 32 Bit vorbereitet. Seine Eignung für Zeitstempel und Compare-Scheduler, Wrap und Interruptlatenz werden am Board verifiziert. Timestamp-Herkunft `mcuRxDrain` als solche ausgeben. [DICV3-Initialisierung](https://github.com/Riddick-ulous/DICV3/blob/d51454e13d933ebba6de13448f6a87948dbcf0af/Firmware/Core/Src/main.c) · [Microsoft QPC-Zeitstempel](https://learn.microsoft.com/de-de/windows/win32/sysinfo/acquiring-high-resolution-time-stamps)

## RX- und TX-Pfad

**RX.** Ein Classical-Frame mit `0x101` kommt am DICV3 an. Der MCU-Worker übernimmt Header, Payload, RX-Tick und RX-Sequenz aus dem FIFO. Der Core ergänzt Host-Eingangszeit, Session, Epoche und DBC-Zuordnung. Trace, Plot und Aufzeichnung referenzieren denselben Originalframe.

**TX.** GUI und API senden dieselbe Sollkonfiguration. Der Core prüft Capability, Armierung, Epoche und Payload. DICV3 nimmt Einzelaufträge oder vorbereitete Sendepläne an und quittiert pro Versuch die bxCAN-Mailboxannahme und getrennt den Controller-Ausgang. PCAN und gegebenenfalls Vector liefern externe Busbeobachtung außerhalb der Produkt-API. [Evidenz](03-schnittstellen.md#tx-evidenz-und-echo)

## Fristen, Puffer und Stop

| Punkt | Entscheidungsvorschlag und sichtbare Wirkung |
| --- | --- |
| Zeitplanung | Termine `t0 + n × Periode` auf der Gerätezeit. Der Core schickt bei zyklischen Läufen Plan und Freigabe, die Firmware übernimmt den einzelnen Slot. `DeadlineMissed` bzw. `skippedPending` bleibt ein Fehler am Sollslot. Ohne freie und eindeutig zugeordnete Mailbox gibt es keinen Nachholversuch. |
| Konkurrenz | Fällige Läufe nach Frist, dann rotierend bei Gleichstand. Einmal-TX läuft als kurzfristiger Slot mit derselben Gate-Prüfung. Stop und Zustandswechsel haben Vorrang. Gleichzeitige Buslast und CAN-Arbitrierung werden am Zweitknoten gemessen. |
| Befehle und TX | Startbudget 256 Kontrollbefehle und 64 ausstehende TX-Versuche pro Kanal. Bei Voll `QueueFull` mit Scope und Zähler, keine stille Wiederholung. Stop ist ein eigenes Signal plus Generation, unabhängig von der Füllung. Diagnose bei drohender Überlast pro Quelle begrenzen. |
| RX und Historie | Roh-Ring maximal 250.000 Ereignisse oder 120 s, was zuerst erreicht wird. Sequenzabstand ergibt exakte Cursorverluste im Core. Abgelaufene Historie ist sichtbar. Treiber- oder Geräte-Overruns bleiben bei fehlender Stückzahl als Ereignis mit Anzahl unbekannt erhalten. |
| Analyse, IPC und Aufnahme | Analyse-Cursor zeigt Lücken und verwirft veraltete Cache-Arbeit. Pro Client startweise 4.096 Ereignisse oder 4 MiB gepuffert. Bei Rückstau älteste reine Streamevents mit Gap entfernen, Steuernachrichten erhalten reservierten Puffer. Dauerhaft blockierten Client trennen. Aufnahme bekommt begrenzten Puffer (Vorschlag 65.536 Ereignisse oder 16 MiB), markiert bzw. beendet bei nachhaltigem Rückstau oder Dateifehler mit letztem dauerhaft geschriebenen Index und Verlustgrund. |
| Stop All | Core entwaffnet Kanal und erhöht Generation, verwirft ausstehende Software-TX und wartet auf Barrieren aller betroffenen I/O-Worker sowie bei Geräteplanung auf das Ergebnis von `stopSchedule`. Nach bestätigter Barriere beginnen keine neuen Übergaben der alten Generation. Bereits laufende bzw. angenommene Versuche können noch auf dem Bus ankommen. Bei blockiertem Worker oder ungeklärtem Gerätestatus bleibt Stop als ausstehend sichtbar. Die Geräte-Lease begrenzt lokale Planung bei Transportverlust. |
| Bus-off und Disconnect | MCU sperrt TX bei Busfehler und abgelaufener Lease. Transportverlust entwaffnet auch im Host, markiert laufende Versuche nach Evidenz und beendet die Session. Neustart oder Recovery erzeugt neue Epoche, ein Lauf braucht erneute bewusste Freigabe. |

Ziele und Startbudgets sind Vorschläge. Der RX-Pfad verwandelt weder GUI-Downsampling noch eine konsumierte Analyselücke in physische Busverluste. [Messziele und Überlasttests](05-validierung-und-roadmap.md#messziele-vorschlag)

## STM32-Dongle-Deployment

Erster Build ist ein separates DICV3-Bridge-Image aus dem vorhandenen STM32CubeIDE-/HAL-Projekt. Der erste Deployment-Ablauf verwendet ein festes DICV3-Boardprofil. Manifest, Image und Debug-Symbole sind versioniert. Die Core-UI aktiviert den Build-/Flash-Job nach qualifiziertem CLI-Ablauf. Ein validierter Targetkatalog für weitere Pins, Takte und MCU-Typen folgt nach diesem Nachweis.

Im Trockenlauf verwendet die App einen simulierten Deployment-Job. Der erste reale Referenz-Build verwendet die STM32CubeIDE-Projektkonfiguration aus der verifizierten DICV3-Revision. Für die App-Integration einen reproduzierbaren CLI-Build und STM32CubeProgrammer über SWD nachweisen. Der Deployment-Job baut vor der Flash-Freigabe, prüft Ziel und Artefakt, verifiziert danach und bestätigt das neue Profil per Handshake. Flashwerkzeug und Laufzeit-Probe-Backend dürfen das Gerät nur nacheinander besitzen. [STM32CubeProgrammer](https://www.st.com/en/development-tools/stm32cubeprog.html) · [Zielprofil und Zustände](03-schnittstellen.md#stm32-zielprofil-und-deployment)
