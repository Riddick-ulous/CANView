# CANView

Windows-x64-Anwendung mit C++20-Core, PySide6 und lokaler Named Pipe. Der erste Adapter ist ein virtueller DICV3 mit 1 Mbit/s Classical CAN. Der BMS-Master läuft in einer eigenen, synthetischen CAN-FD/BRS-Demo.

## Voraussetzungen und Befehle

MSVC x64 aus Visual Studio oder den Visual Studio Build Tools mit dem Workload **Desktopentwicklung mit C++** und einem Windows SDK inklusive C++/WinRT. Die GUI braucht Python 3.9 oder eine neuere Python-Version mit einem passenden Windows-x64-Wheel für PySide6 6.10.1. Der Headless-Client braucht nur die Python-Standardbibliothek.

Aus dem Projektwurzelordner in PowerShell ausführen.

| Vorgang | Befehl |
| --- | --- |
| Python-Umgebung einmalig einrichten | `python -m venv .venv` und `.\.venv\Scripts\python.exe -m pip install -r requirements.txt` |
| Windows-Core bauen | `.\scripts\build.ps1` |
| Desktop starten | `.\.venv\Scripts\python.exe -m canview.app` |
| Core- und API-Tests ausführen | `.\.venv\Scripts\python.exe -m unittest discover -s tests -v` |
| Desktop-Smoke-Test | `.\.venv\Scripts\python.exe -m canview.app --smoke` |
| Virtuellen Referenzlauf erfassen | `.\.venv\Scripts\python.exe -m canview.headless reference > build\reference-run.json` |

Der Build erzeugt `build\canview-core.exe`. Die GUI startet standardmäßig eine eigene Core-Instanz namens `desktop`. Während die GUI läuft, liefert `python -m canview.headless --instance desktop channels.status` denselben Sitzungszustand. Ein separat gestarteter Core funktioniert mit `.\build\canview-core.exe --instance bench`, `python -m canview.app --attach --instance bench` und `python -m canview.headless --instance bench stream`. Der Schalter `--manual-clock` macht die Zeit vollständig injizierbar.

## Bedienung

1. **Verbinden** öffnet den virtuellen DICV3. **Peer · 0x321** legt `11 22 33` als einzelnen Peer-Frame auf den virtuellen Bus.
2. **TX armieren** und **Einmal senden** übergeben `0x322 A1 B2 C3`. Die TX-Zeile und der Inspektor zeigen Annahme und Beobachtung. **Stop All** entwaffnet und löscht wartende Aufträge.
3. **DBC importieren** akzeptiert beispielsweise `tests/fixtures/bench.dbc`. Nach dem Import einen weiteren Peer-Frame senden. Die Trace zeigt dessen Signale unter der neuen Bindungsrevision.
4. Eine Trace-Zeile auswählen und ein Signal doppelklicken oder ein Rohfeld wählen. Mausrad zoomt, Ziehen verschiebt das Fenster und ein Treffer springt zum zugehörigen Rohframe. **Zu Live** setzt das Mitscrollen fort. Rechtsklick öffnet Achseneinstellungen.
5. Im **BMS-Master** die Demo öffnen. `LV-Baseline` steht unter **Prüfläufe** bereit. Unter **I/O und Schütze** startet `AIR_N einzeln prüfen` den simulierten Ausgangstest. **Prüfung stoppen** zeigt Abbruch und Cleanup-Evidenz.
6. **Projekt → Projekt speichern** sichert Layout, Plotquelle, Achsen, Panelansicht, DBC-Snapshots und Senderentwürfe. **Projekt öffnen** prüft die gespeicherten Hashes und stellt Bindungen und Entwürfe mit neuer, gesperrter TX-Generation her.

## Ergebnisstand

Der dokumentierte Build wurde mit MSVC 19.51 und Windows SDK 10.0.26100 ausgeführt. Die native Windows-GUI wurde mit PySide6 6.10.1 gestartet und per Smoke-Test bedient. Der Headless-Lauf und 15 Integrationstests prüfen die virtuelle Abnahme.

| Nachweis | Ergebnis |
| --- | --- |
| DICV3-Referenz | Genau ein RX `0x321 11 22 33`, genau ein TX `0x322 A1 B2 C3` und genau eine separate virtuelle Peer-Beobachtung |
| Bridge | Unabhängig ausgewerteter LE-Binärvektor mit CRC `0x9D40BF12`. Fragmentierung, CRC-Fehler, Duplikat, RX-Lücke, 32-Bit-Tickwrap und Epochwechsel |
| DBC | Erwartete Bytes `FE 0F AB C0`, Rohwerte `-2` und `2748`, physikalische Werte `-1,5 V` und `2748`. Mux, Choice, Kollision, atomare Bindungsrevision und fehlerhafte Länge |
| Scheduling | 1.000 lückenlose virtuelle Sollslots, exakt 1 ms zwischen beobachteten Frames. Getrennte Störproben für übersprungene Slots, QueueFull, Schedulerüberlast, langsamen Stream, Stop und erneute Freigabe |
| Projekt | Layout, DBC und Senderentwürfe als versionierte Projektdatei. Pinned DBC-Revision beim Öffnen abgebildet, ungültiger Entwurf atomar abgewiesen, TX gesperrt |
| BMS-Demo | `baseline.lv` und `relay.air_n` als PASS im Headless-Referenzlauf und dokumentierter ABORTED-Fall. GUI-Bedienung derselben Baseline- und Relay-Aktionen. Tests für Frische, Nullwert, fehlende Bindung, Lücke, Zellseitenkohärenz, gemeinsame Alive-/Sequenzvergabe und Abbruchpfade |
| Deployment | Virtuelle Zustandsfolge Validieren, Build, Flash, Verify |

## Umfang und Abweichungen

- Die Abnahme verwendet Geräteslots der injizierten Uhr. Die Windows-Live-Demo kann bei verspäteter Ausführung Slots auslassen. Hardware-Jitter, SWD-Transportgrenze, 60 % Buslast und der Hardware-Rückweg gehören zum späteren Auftrag.
- Der native DBC-Codec unterstützt Integer, Intel/Motorola, physikalische Skalierung, einfache Multiplexer und Choices. Float-Signale und Extended-Mux werden beim Import abgewiesen. Der DICV3-Kanal verarbeitet 11-Bit-Classical-Datenframes. FD-Metadaten werden eingelesen und nur in der isolierten Demo verwendet.
- Fenstergröße und Splitter speichert die GUI zusätzlich lokal. Der Drag-and-drop-Layouteditor und ein vollumfänglicher DBC-/Plot-Editor sind offen. Generatoren werden über die versionierte JSON-Konfiguration eingegeben. Der allgemeine Analyseplot hält eine Serie, die BMS-Vorlage kann mehrere Serien anzeigen.
- Das ausgelieferte BMS-Demo-Paket bindet an eine kleine synthetische DBC und hat ausführbare Handler für `baseline.lv` und `relay.air_n`. Andere Einträge zeigen ihren Sperrgrund. Fehlerdaten und Zellseiten sind Demo-Fixtures. Das emulierte Serviceprotokoll und die Fixture-Grenzen sind ein Testvertrag für die Softwarelogik. Live-Runner-Leases, echte Firmware-/Fixture-Profile und die Freigabe weiterer Prüfroutinen sind offen.
- Das Windows-Testprofil belegt die reproduzierbaren Feature- und Störpfade. Der zehnminütige virtuelle 10.000-Frames/s-Dauertest und die Langzeit-Renderbudgetmessung aus dem Roadmap-Entwurf bleiben offen.

Details, API-Beispiele und Byteoffsets im [v1-Implementierungsvertrag](Dokumentation/07-phase1-vertrag.md). Die existierende [BMS-Offline-Vorschau](Dokumentation/bms-master-vorschau.html) bleibt als Browserdemo verfügbar. Die aktuelle Oberfläche übernimmt Farben, Typografie, Statusdarstellung und Plot-Navigation aus der Cluster-Manager-Referenz.
