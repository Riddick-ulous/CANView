# 05 · Validierung und Roadmap

Entwurf · [Anforderungen](01-anforderungen.md) · [Architektur](02-architektur.md) · [Schnittstellen](03-schnittstellen.md) · [Oberfläche](04-oberflaeche.md)

## Meilensteine

| Meilenstein | Umfang und Ausgangskriterium |
| --- | --- |
| M0 · Dokumentation | Architektur, Gerätevertrag und Abnahmekriterien freigeben. Fixtures für den rein virtuellen Start definieren. |
| M1 · Trockenimplementierung | Erst Windows-App mit C++-Core, PySide6-GUI und API, virtuellem DICV3, simulierter Gegenstelle und Referenzframes. Danach BMS-Panel-Import, isolierte Demo-Daten und ein vollständiger Prüflauf per GUI und Headless-API als zweiter Abnahmefall. |
| M2 · DICV3-Hardware-in-the-Loop | Nach M1 das Bridge-Image am DICV3 und den Runtime-Pfad mit Programmer in Betrieb nehmen. PCAN als externer Buspartner. Funktionsabnahme bei geringer Last, anschließend separate Jitter- und Durchsatzmessung. |
| M3 · Reproduzierbare Messung | Rohaufzeichnung, Offline-Trace und Plot, CSV-Export. Ein dokumentiertes versioniertes Logformat mit unveränderlichen DBCs, Gap-Ereignissen und Zeitmetadaten. Aufzeichnung stabil bei Benchmark und Dateifehler. |
| M4 · Eigene weitere Targets | Targetkatalog, CAN FD/BRS auf einem eigenen qualifizierten Target, weitere Transportschnittstellen, ECU-Tap und Mehrkanal. Reale BMS-Freigabe nach FD-/Profil-/Fixture-Nachweis und Abnahme von Service-Broker, Lease, Cleanup und Messbelegen. [BMS-Master-Panel](06-bms-master-panel-vertrag.md) |
| M5 · Replay | Virtueller Replay-Eingang zuerst. Physisches TX-Replay anschließend mit Auswahl von Kanal, ID, Zeitmaßstab und Tempo, Vorschau, Armieren und Abbruch. Gleiche Scheduler-/Evidenzregeln wie Sender. |

Optional für den ersten Feldtest vorziehen: kleine Rohaufzeichnung mit Start/Stop, erneutes Öffnen, Zeitmetadaten, DBC-Revision und Lücken. Offline-Trace/Plots machen Messungen wiederholbar. Optionales Re-Decode erzeugt eine eindeutig beschriftete Variante. CSV dient der Weitergabe und enthält Einheiten, relevanten Zeitursprung und DBC-Referenz. Replay baut auf dem Originalformat auf und braucht zusätzliche Prüfung von Zielbus, Timing und Stoppverhalten.

## Abnahme der Trockenimplementierung

- App und Core starten lokal. Der virtuelle DICV3 ist auswählbar. RX-Fixture und gesendete Testnachricht erscheinen als unterschiedliche Richtungen mit unveränderten Rohbytes und nachvollziehbarer Evidenz.
- DBC-Import/Decode, Plot, gekoppelter Cursor, API-Abonnement, Roh- und DBC-TX, virtuelle Sender und Stop-All sind auf derselben Kernlogik testbar. Der virtuelle Peer verifiziert den TX-Payload.
- Reproduzierbare Tests mit kontrollierter Uhr decken 1-ms-Sollslots, fehlende Slots ohne Nachholburst, CRC-Fehler, Rückstau, Reconnect und neue Epoche ab. Die Ergebnisse qualifizieren die App-Logik.
- Flash-/Deployment-Ablauf in der App über einen Fake prüfen. Für den Abschluss von M1 wird kein Gerät angeschlossen oder geflasht.

### Panel-Referenzfall in M1

1. Den ersten reinen RX-/TX-Roundtrip mit virtuellem DICV3 sichern. Danach [`bms-master.panel.json`](https://chatgpt.com/library?file_id=libfile_8322cd7fbe988191ac3f090df1200449&account_id=personal) als Referenz für den Import einlesen. Acht Tabs, 35 Widgets und 20 Katalogeinträge auflösen. Die elf `planned`-Einträge bleiben als Vorschau gesperrt.
2. Signalalter, gültiges `false`, fehlende Bindung, Datenlücke und inkohärente Zellseiten gezielt simulieren. Anzeige und Rohframe-Verweis prüfen. Einen echten Classical-Kanal als negative Capability-Fixture behandeln. Physischer TX aus Demo/Replay bleibt gesperrt.
3. Dieselbe virtuelle Prüfung aus GUI und Headless starten. `baseline.lv` mit Bedienerprompt, frischen Samples, virtueller Evidenz und maschinenlesbarem Ergebnis abschließen. `relay.air_n` im Simulator als Integrationsfall für den Service-Broker nutzen, inklusive eindeutig korrelierter virtueller Antwort und Abbruchfall. Dieser Nachweis gilt für die Softwarelogik. [BMS-Prüfdefinitionen](06-bms-master-panel-vertrag.md#5-prüfprogramme-und-testtiefe)

## Messziele (Vorschlag)

Referenz: Windows 11 x64, DICV3 mit dokumentierter Probe und Backend-Version, Classical 1 Mbit/s gemäß DICV3-Bestand. Der erste HIL-Test verwendet geringe Last. Für die spätere Durchsatzmessung stufenweise erhöhen, Framerate und DLC-Mix protokollieren und den nachhaltig verlustfreien Bereich bestätigen. Das 60-%-Referenzprofil umfasst gemischten Hintergrundverkehr und einen 1-ms-Strom. Falls dieses Profil über SWD scheitert, gilt der erreichte Bereich als Funktions-/Betriebsgrenze und das Referenzprofil kann auf einem schnelleren eigenen Transport geprüft werden. Jitter zunächst headless und anschließend mit GUI-/IPC-Last messen. CAN FD bei hoher Last erhält ein eigenes Transportprofil.

| Messgröße | Zielvorschlag | Aufbau und Messpunkt |
| --- | --- | --- |
| Hardware-RX | Ersten Roundtrip bei geringer Last ohne fehlende oder doppelte Testframes bestehen. Separates Lastprofil mit 60 % als Referenz, Vorschlag 30 min mit 1-ms-Strom. Varianten mit 8 Byte und kurzen Hintergrundframes (z. B. DLC 2) getrennt prüfen. | Sequenzen und Rohbytes mit unabhängigem Referenzlog vergleichen. RX-FIFO, MCU-Ring, Modell-/Core-Ring und Transportlücken getrennt zählen. Erreicht SWD die Referenzlast nicht, das niedrigere verlustfreie Profil und die Bedingungen dokumentieren. |
| SWD-Laufzeitpfad | Hardware-Gate für den realen Roundtrip nach M1: Attach ohne Halt oder Reset, bidirektionaler Kontroll-/Datenfluss und sichtbare Verluste bei provozierten Pausen. | Byte/s netto, RX-Frames/s, DLC-Mix, Read-Pausen, RAM-/CPU-Budget des STM32F072 und Verlustzähler separat messen. Messgrenze als Profil im Tool hinterlegen. |
| Kurze Frame-Stresslast | 10.000 Frames/s virtuell für 10 min, dann 20.000 Frames/s für 10 s als Überlastprobe. Bei 10.000 keine unerklärte Rohdatenlücke. Bei Überlast Scope und Grenze jeder sichtbaren Lücke stimmen mit der Injektion bzw. den Core-Zählern überein. | Gezielt mehr kurze Frames als im 8-Byte-Profil und langsamen API-Konsumenten einspeisen. Roh-Ingress, Analyse, API, Anzeige und Aufnahme separat vergleichen. |
| UI-Reaktionszeit | Klick → sichtbare Reaktion p95 ≤ 100 ms, p99 ≤ 200 ms. RX im Core → sichtbarer Wert p95 ≤ 150 ms bei Live-Follow. | Mindestens 100 Filter-, Auswahl- und Live-Sprungaktionen unter Hardware-RX-Last. Zeitmesspunkte am Eingangs- und Qt-Paint-/Presentpfad. Separat Aufnahme aktivieren ab M3 und Regression vergleichen. |
| Speicher | Core + GUI zusammen ≤ 512 MiB Private Bytes nach 20 min Referenzlast. Bei gefüllten Ringen Zuwachs ≤ 32 MiB zwischen Minute 20 und 40 bei konstanten Serien/Clients. | Windows-Prozesszähler, Stichprobe pro Sekunde, GUI und Core summieren, Warm-up/History-Sättigung dokumentieren. |
| TX Scheduler-Jitter | Diagnoseziel für 1 ms am DICV3: p99 von `abs(mailboxSubmitTick − scheduledTick)` ≤ 100 µs als Vorschlag. Fehlende, abgelaufene oder abgelehnte Slots sind unter normalen Abnahmebedingungen Fehler. | MCU-Ticks je Slot und Controller-Evidenz, Buszeit unabhängig über Vector. Leerlauf, Lastprofil und Probe-/UI-/IPC-Beanspruchung getrennt berichten. |
| TX Bus-Timing bei 1 ms | **Bestätigt:** pro Sender im stabilen Test genau ein Frame je Sollslot, aufsteigende und lückenlose Slotfolge, Abstand höchstens 2 ms, keine Nachholung. Vorschlag für die Stichprobe: mindestens 100.000 Slots je Lastprofil. p99/p99,9, maximalen und minimalen Abstand erfassen. Numerischer Grenzwert für Mindestabstand normaler aufeinanderfolgender Slots bleibt offen. | Unabhängiger CAN-Zweitknoten oder Analyzer mit Hardware-Zeitstempeln, Vorschlag ≤ 10 µs Auflösung. Reservierte Test-ID mit eindeutigem Sollslot-Tag. In Stufen höchstpriorisierte und repräsentative ID sowie synchronisierte Hintergrundbursts prüfen. Host-Echo ist keine Referenz. |
| TX Bus-Timing bei längeren Perioden | 10, 20 und 100 ms separat, je 10.000 Slots. Startziel p99 der absoluten Periodenabweichung ≤ 2,5 ms bei kontrollierter Hintergrundlast < 30 %. Zusätzlich reale Zielkonfiguration unter Last messen. | Dieselbe externe Hardware-Zeitbasis. Eigenes Echo und UI haben keine Referenzfunktion. |
| Stop All und Reconnect | p95 Core-Eingang → Stop-Barriere ≤ 50 ms im normalen Lastprofil. 0 neue bxCAN-Übergaben der alten Generation nach bestätigter Barriere. 0 zyklische Writes nach neuer Epoche ohne Armieren und Start. | Host-Timeline gegen Zweitknoten mit eindeutigem Testzähler. Bereits angenommene Versuche und am Bus später beobachtete Frames separat aufschlüsseln. |

Obere Abstandsschranke pro Sender auf **alle** beobachteten Abstände im stabilen Lauf anwenden, auch über fehlende Slots. Für Jitter-Perzentile zusätzlich nur aufeinanderfolgende Sollslots auswerten. Beispiel: Slot 42 fehlt, Slot 43 kommt genau 2 ms nach Slot 41. Das Profil fällt wegen des fehlenden Slots durch. Einen verspäteten Slot 42 zusammen mit 43 zu senden fällt wegen des Nachholens durch. Aus einer Störprobe mit absichtlich blockiertem Slot muss eine diagnostizierte Lücke entstehen, ohne nachträgliche Übertragung des abgelaufenen Slots. Störprobe und normales Abnahmeergebnis getrennt ausweisen.

Zur Erkennung von Nachholen Busframes via Sollslot-Tag mit den Soll-/Übergabeereignissen korrelieren. Bei Bedarf Host-/MCU-Zeit und unabhängigen Beobachter über Marker synchronisieren, Messunsicherheit an der Grenze angeben. Reine Bustimestamp-Differenzen verwenden eine einzige unabhängige Uhr. Eine Grenzverletzung sperrt die 1-ms-Freigabe für das geprüfte Profil. MCU-Compute-Latenz, Mailboxstatus und CAN-Arbitrierung getrennt untersuchen. Für eine belastbare Aussage muss die Verkehrsmatrix konkurrierende IDs und maximale Busblockierung enthalten.

## Testmatrix

| Test-ID | Bezug | Aufbau und erwartetes Resultat |
| --- | --- | --- |
| VT-01 | REQ-01, REQ-10, REQ-14 | Virtuell: Attach/Detach, instabile Handles, doppelte logische Kennung, belegter Kanal, Listen-only, FD-Capability. Auswahl und API haben dieselben konsistenten Fehler. Fake-FD 12/64 Bytes und zwei Kanäle bleiben im Vertrag darstellbar. |
| VT-02 | REQ-02, REQ-03 | Standard/Extended mit numerisch gleicher ID, RTR, Status, identische RX-Paare und Filter. Letztwertzähler und Δ nach Spezifikation. Wrap, Epoche und ungültige Zeitergebnisse injizieren. Pause/Scroll/Live verifizieren. |
| VT-03 | REQ-04, REQ-05 | Feste Vektoren aus [03](03-schnittstellen.md#dbc-vertrag) plus signed Extreme, halbe Quantisierung, Enum, Multiplexer inkl. gegenseitig exklusiver Bitbelegung, ungültige DLC, unbekannte IDs, Doppeleintrag und Kollisionsbindung über mehrere DBCs. Reload und alte Revision prüfen. |
| VT-04 | REQ-06, REQ-07, REQ-09 | Gleiche Roh- und DBC-Eingaben über GUI/API. Alle fünf Generatoren an bekannten Phasen, beide Zählertakte, Wrap/Saturate/Error, Range- und Überlappungsfehler. Mit Fake-Uhr QueueFull, Write-Reject, unbekannten Ausgang und Echolücken einspeisen. |
| VT-05 | REQ-06, REQ-08, REQ-09, REQ-14 | Stop-/Write-Rennen, Echo mit/ohne Korrelation, Fault, Reconnect, volle Queue. Host und Fake-Dongle mit deterministischer Uhr: 2-ms-Stall, pending Vorgänger, bestätigte/unklare Cancellation und Lease-Verlust. Kein Nachholen, korrekte Slotfehler und Wiederfreigabe prüfen. |
| VT-06 | REQ-09, REQ-10 | Headless API, zwei Clients, Update mit veralteter Revision, begrenzte Abos, Wiederholung mit Client-Key. ECU-Handshake mit Versionsfehler, Nonce, Rahmenfehler, Timeout, Teilpaketen, RX/TX-Caps und ECU-Besitz. Kein Open oder TX durch Discovery. |
| VT-07 | REQ-03, REQ-11, REQ-12, REQ-16 | Trace und Browser → Plot/Einzelwert, Auswahl, Zoom/Pan und zurück zu Live. Im heruntergerechneten Plot eine kurze Spitze auf ihren exakten Rohframe zurückführen. Rückrichtung zu allen vergleichbaren gekoppelten Plots. Filter, abgelaufene Historie, Freeze, Lücken, inaktive Mux-Zweige, nicht vergleichbare Zeitdomänen und Layout-Restore prüfen. |
| VT-08 | REQ-17, REQ-18 | Import der BMS-Referenz, Aliase und Default-DBC auflösen. Acht Tabs, Aktionen und Planned-Status prüfen. Condition-Light-Qualität, ungebundene Aktion, Quellenwechsel, Gap und Kohärenz prüfen. Demo-Ausgabe bleibt in der virtuellen Session. |
| VT-09 | REQ-06, REQ-09, REQ-18 | GUI und Headless liefern bei gleichen simulierten Eingaben dieselben Schritte und Ergebnisse. Bedienerantwort nach Revision, Stop mit Journal, Besitzerverlust, verspätete Antwort und DBC-/Epoch-Wechsel prüfen. |
| VT-10 | REQ-18 | Virtueller Service-Broker verschränkt Keepalive und Einzelauftrag auf derselben ID. Eindeutige Alive-/Sequenzvergabe, Antwort nach Step-Cursor, keine Doppelung bei Retry, `OutcomeUnknown`, laufbezogener Stop und Stop All prüfen. |
| HW-01 | REQ-01, REQ-02, REQ-06, REQ-10, REQ-12 | DICV3 und externer PCAN. Classical-Standard-Roh-Roundtrip bei geringer Last, 1 Mbit/s nach Bestandsprofil, Discovery und gestufte TX-Evidenz. Extended, RTR und Listen-only separat qualifizieren. |
| HW-02 | REQ-04 bis REQ-09, REQ-12 | DBC-Roundtrip, ID-Kollision, Sinus und beide Zähler, 1/10/20/100-ms-Sender, unabhängiger Timingnachweis unter definierter Last, Stop All GUI und API. |
| HW-03 | REQ-03, REQ-08, REQ-11, REQ-12 | Stufenweiser RX-Lasttest bis zum qualifizierten Profil, API-Rückstau, Transportverlust, Probe-Halt und Bus-off. Reconnect mit neuer Epoche ohne automatische TX-Freigabe. |
| D-01 | REQ-15 | DICV3-Normalbuild und Rückweg belegen. Separate Bridge aus festem Profil, CLI-Build, eindeutige Probe-/Target-ID, Flash und Verify, neuer Handshake und Adaptererkennung. Mocktests für falsches Artefakt, Flash-/Verify-Fehler, fehlenden Handshake und gestörten Runtime-Attach. |
| D-02 | REQ-08, REQ-10, REQ-14, REQ-15 | DICV3 mit lokalem 1-ms-Plan, Stop, Lease-Verlust und externer Slot-Auswertung mit geeignetem Vector-/Messaufbau. Kein Nachholburst bei blockierter Mailbox. |
| M3-01 | REQ-13 | Aufnahme bei Anzeige-Pause, DBC-Umbindung, Recorder-Rückstau, begrenztem Speicher, Dateifehler und abruptem Prozessende. Rohframes, Zeit-/Gap-Records und DBC-Hashes offline wiedergeben; Export gegen Fixture vergleichen. |
| M4-01 | REQ-10, REQ-14, REQ-17, REQ-18 | FD/BRS auf eigenem späteren Target, ECU-Tap und Mehrkanal mit abgeleiteter Zeitdomäne. FD- und Mehrkanal-Freigaben werden separat dokumentiert. |
| M5-01 | REQ-08, REQ-14 | Replay zuerst virtuell, anschließend auf isoliertem CAN-Aufbau. Selektion, Zeitmaßstab, FD/CC-Mismatch, Armierung und Stop am Zweitknoten prüfen. |

## DICV3-Hardwareabnahme

**Aufbau.** Windows-Tool ↔ Programmer/SWD ↔ DICV3 ↔ terminierter Classical-CAN-Bus ↔ PCAN ↔ externes Prüfprogramm, beispielsweise PCAN-View. Das reale DICV3-Backend ist der einzige von der Anwendung geöffnete Adapter. Am DICV3 und PCAN dieselbe nominale Bitrate verwenden, zunächst 1 Mbit/s gemäß DICV3-Profil. [PEAK PCAN-View](https://www.peak-system.com/support/software-information/software/pcan-view/)

1. **Hardware vorbereiten.** DICV3-Version und Probe erfassen, vorhandenen Firmwarestand bzw. Rückweg sichern. Bridge über Programmer bereitstellen. Laufzeit-Attach und Handshake prüfen. Danach den Bus mit PCAN im normalen Classical-Modus verbinden.
2. **PCAN → Tool.** Extern einen Standard-Rohframe senden, z. B. `0x321`, DLC 3 und Bytes `11 22 33`. Erscheint genau einmal als DICV3-RX mit unveränderten Daten. Eine kurze Serie mit Sequenzbyte prüft Reihenfolge und Lücken bei geringer Last.
3. **Tool → PCAN.** Im Tool nach bewusster Sendefreigabe einen anderen Frame senden, z. B. `0x322`, DLC 3 und Bytes `A1 B2 C3`. Im Tool als DICV3-TX mit zugehöriger Controller-Evidenz sichtbar, im externen PCAN-Programm genau einmal mit denselben Bytes empfangen. Beide Richtungen abwechselnd wiederholen. Keine doppelte RX-Zeile für lokales TX.
4. **Robustheit und Profil.** Reconnect, Stop-All, Transportunterbrechung und gestauten RX-Stream prüfen. Danach den Durchsatz wie oben stufenweise messen. Das 1-ms-Bus-Timing gegen eine geeignete unabhängige Hardware-Zeitbasis nachweisen. Den funktionalen Roundtrip, das verfügbare RX-Profil und die TX-Timing-Freigabe getrennt protokollieren.

## Freigabe und offene Punkte

| Vor dem jeweiligen Schritt prüfen | Freigabewirkung |
| --- | --- |
| Vor M2: DICV3-Boardrevision, laufender Firmwarestand, Programmer und externer PCAN | Bitrate, Live-Transport und reproduzierbaren Aufbau festlegen. |
| Vor M1: DBC, Rohframes und unabhängige Sollwerte | Der Trockenlauf startet mit festen Fixtures. Der HIL-Test kann dieselben Bytes als Gegenprobe verwenden. |
| TX-Verkehrsmatrix | Für 1-ms-Läufe die echten IDs, Prioritäten, DLCs, Hintergrundframes und ein Mindestabstands-/Jitterziel für aufeinanderfolgende erfolgreiche Slots festlegen. Keine fehlenden oder nachgeholten Slots, maximal 2 ms Abstand sind gesetzt. |
| Vor M2: CLI-Build und Flashpfad für das feste DICV3-Profil | Wiederholbaren Firmware-Build und Rückweg dokumentieren. Simulierte und reale Deploy-Aufträge verwenden dieselbe Schnittstelle. |
| Interne Verwendung oder Weitergabe, und ob Rohaufzeichnung vor dem ersten Feldtest nötig ist | Legt Paketierungs-/Lizenzprüfungen und ggf. Vorziehen des M3-Recorders fest. |

Später folgen weitere eigene MCU-/Boardprofile, CAN FD, echte ECU-Taps und parallele Kanäle. Der erste HIL-Erfolg ist der bidirektionale Roh-Roundtrip. Die gemessene SWD-Grenze bestimmt, für welche Last das Setup anschließend freigegeben wird.
