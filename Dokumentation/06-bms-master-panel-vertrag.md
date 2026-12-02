# BMS-Master-Panel für das CAN-Tool

Entwurf v0.2 · BMS-Referenzpaket zu CANView · RESS-PackController als erstes Referenzprojekt

## 1. Auftrag und Freigabegrenze

Ein Projektpanel soll den BMS-Master beobachten, Messdaten mit der Trace abgleichen und wiederholbare Prüfabläufe ausführen. Der erste Einsatz ist die PCB-Abnahme am Prototyp und an der nächsten Revision: LV-Baseline, AIR-Actual-Botch-Wire, vier physische Treiberpfade und die Spannungsmessketten mit einem definierten 0/15/30-V-Stimulus. Ein Ergebnis führt zum Messbeleg oder zum konkreten Schaltplan-, Footprint-, Layout- oder Rework-Befund.

| Kategorie | Vorgabe |
|---|---|
| Anforderung | Eigene Projektansicht mit Schaltflächen, Makros, Werteanzeigen, Zeitplots, Zustandsleuchten, Signalbrowser und Prüfabläufen. Dieselben fachlichen Aktionen lassen sich per lokaler API ohne Fenster aufrufen. |
| Bestätigter BMS-Stand | CAN FD/BRS mit 1/4 Mbit/s. `BOARD_BRINGUP` mit `DEV_OUTPUT_TEST`, vier Ausgangsmasken, analoge AIR-Actual-Klassen und 500-ms-Session-Timeout. 017 belegt AIR-OPEN und EEPROM-Testpage. Die tatsächliche elektrische Relaisfunktion muss pro Pfad belegt werden. TLE-Inkrement 6 steht im Quell-/Buildstand, Hardware-Nachweis offen. |
| Architekturanschluss | Nativer CAN-Core, adapterunabhängiger Transport, lokale API v1 über Named Pipe, getrennte Steuer- und Streamverbindung, bestehende TX-/Sender-Evidenz und Geräte-Scheduler. Das Panel ist ein Projektpaket auf dieser API. |
| Vorschlag | Deklarative Paneldefinition mit Logikbindungen und Aktionen. Der C++-Core verwaltet Prüfläufe, Ausgabe, Zeitgrenzen und Ressourcen. UI und Headless-Client starten dieselben registrierten Aktionen. Der native Core betreibt alle zyklischen CAN-Sender. |
| Offene Integrationspunkte | Reale DBC samt Hash, exaktes Target-Image und Fähigkeitstabelle je Build, belegte Board-/Fixture-ID, Messgeräteadapter, Toleranzen und Schaltzeiten. Der 30-V-Prüfstand erhält ein eigenes Fixture-Profil mit geprüfter Verdrahtung und unabhängiger Abschaltung. |

Die Vorlage `bms-master.panel.json` ist der importierbare Entwurf für den nachfolgend beschriebenen Vertrag. Der tatsächliche Importer und die neuen API-Operationen gehören in die CAN-Tool-Implementierung. Die Vorschau demonstriert Layout und Bedienlogik offline.

## 2. Oberfläche

Die Sitzungsleiste bleibt in allen Ansichten sichtbar. Sie zeigt **DUT/Boardrevision**, Adapter und logischen Kanal, FD/BRS und effektive Bitraten, DBC-Hash, Quelle (Live, Replay oder Demo), Alter der letzten BMS-Daten, TX-Freigabe, Fixture-Freigabe, aktiven Lauf und **Prüfung stoppen**. Anschluss, Armierung und Prüflaufstart sind getrennte Aktionen. Globales **Stop All** bleibt über den CAN-Core erreichbar.

| Ansicht | Widgets und Inhalte | Bedienung |
|---|---|---|
| **Übersicht** | HV-, DCDC-, Charge- und Developer-State, HVReady, autoritativer Bus, Runtime. LEDs für Scheduler, Watchdog, DangerV, POR und Shutdown Chain. Spannungen, Strom, Leistung, SOC/SOH, Zell-/Temperaturgrenzen, Leistungslimits und primärer Fault mit Qualitätsstatus. | Vom Wert zum DBC-Signal, zur Zeitkurve oder zum zugehörigen Raw-Frame springen. |
| **I/O und Schütze** | Vier Kanäle mit Spalten für Auftrag, Serviceantwort, Firmware-Switch, Intended (soweit verfügbar), Actual und externe Messung. AIR_N/P als Enum. Digitale Roh-/Bestätigungsbits und Zustandsverlauf separat. | Einzelprüfung mit begrenzter Einschaltzeit über denselben Runner wie die Sequenz. Kein freier Toggle oder Kombinationsmasken im ersten PCB-Profil. |
| **Analog** | VACCU/VVEHI/VDCDC, VBatt, VDDA, Leakage-Sense, NTC1–5. Je Kanal Raw, skalierter Messwert, Quality und externe Referenz. Kurven, Einzelwert, Sollband, Cursor, Nullwert und Δ zum Referenzpunkt. | 0/15/30-V-Schrittfolge führen, Messwert manuell mit Herkunft erfassen oder DAQ übernehmen, Rohframe öffnen. |
| **Safety und Faults** | Aktive/gemerkte Faults, Severity, Reset-Policy, erste/letzte Beobachtung, Scheduler-/Watchdog-Status, POR, SC, TSAL, DangerV, IMD und CAN-Diagnose. Unbekannte Fault-IDs als Zahl. | Fault-Übergang markieren, Scope-Beleg verknüpfen, Freigabegründe anzeigen. Safe-Rearm separat und explizit nur für ein unterstütztes Profil. |
| **Stack** | TLE-Transportzustand, Anzahl gültiger Slaves, Zell-/NTC-Matrix, Min/Max/Delta, Paging-Vollständigkeit und Balancing-Status. Auf Wunsch Verlauf ausgewählter Kanäle. | Ein-Slave-Test und Ring/Fallback mit physischer Bedieneraktion. Stackgröße und Indizes folgen dem Firmwareprofil. |
| **Service** | EEPROM-Bootstatus, Testpage, Konfiguration und Service-Journal mit Busy/OK/Fehler und Sequenz. | `CONFIG_READ` separat. Testpage und Stage/Commit nur als eigene Prüfaktion mit Write-Vorbedingungen und nachvollziehbarem Ergebnis. |
| **Prüfläufe** | Setup, Schritte, aktuelle Messanforderung, Grenzwerte, Ausführung und Nachweis. Ergebnis pro Schritt `PASS/FAIL/ABORTED/NOT_RUN`. Historie pro Platine und Revision. | Ablauf wählen, Vorschau/Validierung, starten, stoppen, Belege öffnen, Befund und JSON-Ergebnis exportieren. |
| **Signalbrowser / Trace** | Vollständiger DBC-Katalog mit ID, Raw, Physical, Enum, Einheit, Quality, Alter, Mux und Kanal. Sichtbare Rohframes und Annotationen. | Beliebige verfügbare Signale als LED, Einzelwert oder Plot in eine Kopie des Panels ziehen. |

**LED-Logik.** Jede Leuchte hat Zustandstext. Ein echter LOW-/Aus-Zustand bleibt von unbekannt, stale, ungültig und ungebunden unterscheidbar. Bei `DangerVoltage` ist aktives HIGH rot, bei `SchedulerHealthy` ist HIGH grün. Polarität ist Widget-Konfiguration. Der Header zeigt Betriebsstatus unabhängig vom jeweils geöffneten Tab. Ein unbekannter oder eingefrorener Wert erteilt keine Freigabe.

**Beispiel I/O-Zeile.** `AIR_N | ON angefordert | SERVICE_OK | Switch=1 | Intended=1 | CLOSED | Spule gemessen | Kontakt gemessen`. Jede Stufe hat eigene Zeit und Quelle. `SERVICE_OK` bestätigt die Verarbeitung des Befehls. Die tatsächliche Schaltung belegt die unabhängige Messung.

## 3. BMS-Datenvertrag

| ID | DBC-Nachricht | Verwendung |
|---|---|---|
| `0x100` | `VCU_BMS_Control` | Im PCB-Prüfprofil nur die definierte Basiskommunikation, 100 ms mit Alive. Leistungsanforderungen bleiben 0. |
| `0x101/0x102` | `PackCurrentStatus` / `InverterStatus` | Beobachtung im Fahrzeugprofil. Gezielte Stimulation in einem eigenen, freigegebenen HIL-Profil. |
| `0x110` | `BMS_Status` | Zustand, Schalter, digital/kompatibel publiziertes Actual, Runtime, Leistungs- und Packdaten. Nominal 20 ms. |
| `0x111` | `BMS_SafetyDiag` | Safety-Eingänge, Fault-Bitmaps, Scheduler, Watchdog, CAN-/TLE-/EEPROM-Diagnose. Nominal 100 ms. |
| `0x112` | `BMS_Analog` | ADC-Raw/Physical, Quality, Analog-Samplecounter und -Zeit, AIR-Actual-Klassen. Nominal 20 ms. |
| `0x118/0x119` | `BMS_CellPage` / `BMS_TemperaturePage` | Zell- und Temperaturseiten. Version, Pageindex, Samplecounter und Validbits beachten. |
| `0x120/0x121` | `BMS_ServiceRequest` / `BMS_ServiceResponse` | Ereignisgetriebene Developer- und NVM-Transaktionen. |

- Jede Signalbindung referenziert logischen Kanal, gepinnten DBC-Hash, Nachricht/Signal und bei Bedarf Richtung, Frameformat und Mux. Der Importer überprüft Typ, Signaleinheit, Choices, Frame-ID und Länge. Felder ohne belastbare Zuordnung können per DBC-Browser ergänzt werden. Ein fehlendes Pflichtsignal sperrt nur die betroffenen Prüfungen. Bei DBC-Wechsel, Buswechsel oder Reconnect muss die Bindung neu aufgelöst werden.
- Signalereignis mit `sessionId, channelKey, channelEpoch, rxSeq, dbcHash, message, signal, raw, physical, unit, choice, quality, captureTime, clockDomain`. Definition für Datenqualität pro Quelle. `FRESH / STALE / INVALID / UNSUPPORTED / GAP` sind Anzeige-/Runnerzustände. BMS-eigene Quality und Transportalter bleiben einzeln verfügbar. Fristen aus dem Profil dienen zunächst der Anzeige. Prüfgrenzen werden als eigener Satz freigegeben.
- UI zeigt gebündelte Projektionen. Makros warten auf neue, kohärente samples mit `rxSeq > startCursor`, passende Bus-/DUT-Epoche und eigene Frist. Die sichtbare Trace-Pause und Plot-Decimation beeinflussen den Runner nicht. Gap, Resetverdacht oder unerwarteter Wechsel des autoritativen Busses sperrt den laufenden Hardwaretest.
- Die vier 64-Bit-Faultfelder als verlustfreie Hex-Strings oder `u64` übertragen. Active/Latched und Low/High getrennt halten. Faultnamen, Severity und Reset-Policy stammen aus der zur Firmware passenden Fault-Matrix. BMS-Reported-Actual, Status-Bool und externe Messung besitzen getrennte Quellen.
- Zell-/Temperaturseiten nur für denselben Kanal, dieselbe Epoche, Protokollversion und Samplecounter zusammenführen. Fehlende Seiten markieren, partielle Vektoren ausweisen, Gültigkeitsbits anwenden. `BOARD_BRINGUP` erwartet einen Slave, `PACK_162S2P` 18. Die feste DBC-Seitenanzahl allein bestimmt nicht die Zahl gültiger Messwerte.
- Build-/Capability-Identität für schreibende Tests durch das gewählte Prüfprofil und einen belegten Firmwarestand binden. Telemetriesignaturen können die Identität plausibilisieren. Bei uneindeutigem Build oder unbekannter Funktionsunterstützung bleibt die betroffene schreibende Aktion gesperrt. SWD/Profileintrag mit Artefakthash ist für den ersten Einsatz eine mögliche Quelle. Ein expliziter Build-/Capabilities-Datensatz ist eine optionale spätere BMS-Erweiterung.

## 4. API-Erweiterung für Panels und Prüfungen

Die gemeinsame Schnittstellenspezifikation steht in [03](03-schnittstellen.md#projektpanel-und-prüflauf-api). Dieses Kapitel konkretisiert BMS-spezifische Daten und Ressourcen. Die Referenz-JSON v1 ist ein Import-Testfall. Ihre direkte Schreibweise `action.op` plus `checkId` bzw. `scope` wird auf die interne, registrierte Aktion normalisiert.

### Bestehende Operationen übernehmen

`channels.*`, `dbc.*`, `events.subscribe`, `frames.read`, `tx.send` und `senders.*` aus CAN-Tool-API v1 bleiben Grundlage. `tx.send` bestätigt die Aufnahme in die Core-Queue. Treiberannahme, Busbeobachtung, Serviceantwort und physische Messung sind getrennte Ereignisse. Projektaktionen dürfen weder den Adapter direkt öffnen noch das periodische Senden an GUI-Timer koppeln.

### Neue, versionierte Operationen

Die folgenden Namen sind Vertragsvorschläge für API v1. Bestandsoperationen und ihre Semantik bleiben erhalten.

| Operation | Eingabe und Rückgabe |
|---|---|
| `panels.validate / panels.open` | `panelDocument` bzw. `panelId, panelRevision, channelBindings, dbcBindings, fixtureProfile`. Liefert Capability- und Bindungsdiagnose pro Widget/Aktion, `panelInstanceId` und Projekt-Revision. Öffnen lädt Layout und Abos. |
| `signals.snapshot / signals.subscribe` | Signalreferenzen, Epoche und optional Cursor. Liefert Samplebatches plus explizite Gaps. Standardmäßig genügt die Signalprojektion von `events.subscribe` als Implementierung des Abos. |
| `checks.list / checks.validate` | `panelInstanceId, checkId, parameters`. Liefert Pflichtsignale, Capabilities, benötigte Fixture-Kanäle, Zeitgrenzen, Quellen und Sperrgründe. Validierung ist lesend. |
| `checks.start / checks.renewLease` | `checkId, panelInstanceId, panelRevision, parameters, clientKey`, bei Live zusätzlich `channelEpoch, armedGeneration, fixtureApprovalId` soweit benötigt. Liefert Run, Zustand, Modus und ggf. Lease-Kennung und Frist. Erneuerung ist an den Run-Owner gebunden. Schreibende Läufe reservieren Sender, Service-IDs und Fixture-Kanäle. |
| `checks.status / checks.stop` | `runId`, bei Stop eine Begründung. Liefert Schritt, Frist, Messstand und Abbruch-/Cleanup-Zustand. Wiederholter Stop ist idempotent. Cleanup-Evidenz bleibt abrufbar. |
| `checks.respond` | `runId, promptId, expectedStepRevision, value, evidenceRef, clientKey`. Antwort auf geführte Bedieneraktion oder beaufsichtigte Messwerteingabe. Abgelaufene/überholte Prompts werden abgewiesen. |
| `checks.result` | `runId`. Liefert maschinenlesbares Ergebnis mit Parameter-, Firmware-, DBC- und Fixture-Snapshot, Messwerten, Toleranzen, Qualitäts- und Fehlercodes, Raw-Trace-Referenzen und Belegen. |
| `fixture.capabilities / fixture.status` | Nach Schnittstellenfreigabe. Liefert Fixture-Identität, einen getrennten externen Freigabestatus, beobachtete Quellen und Gültigkeit. Ein reines CAN-Profil kann externe Messwerte über geführte Bedienereingabe mit Herkunft erfassen. |

Makros sind parametrisierte Prüfläufe. Ein Button referenziert eine registrierte `actionId`, die auf `checks.start`, `checks.stop` oder eine dafür vorgesehene View-Operation abbildet. Importierte Projekte laden deklarative Bedingungen und Schritte. Für eigene Skripte gilt derselbe Client-/Ressourcenvertrag. Es findet keine automatische Ausführung beliebigen Codes beim Projektimport statt.

```json
{"id":"req-41","op":"checks.start","args":{"panelInstanceId":"p8","panelRevision":1,"checkId":"relay.air_n","channelEpoch":"e7","armedGeneration":"g3","fixtureApprovalId":"fixture-approval-24","parameters":{"limitsProfile":"proto-a-approved"},"clientKey":"run-airn-001"}}
{"id":"req-41","ok":true,"result":{"runId":"b17","state":"preflight"}}
{"topic":"checks.events","cursor":"c96","events":[{"kind":"StepChanged","runId":"b17","stepId":"observe","state":"waitingForEvidence","deadlineMonoMs":14672,"sources":["controller","fixture"]}]}
```

Zusätzliche Fehlercodes `UnboundSignal, WrongFirmwareProfile, FixtureNotReady, MeasurementMissing, ConditionNotMet, ServiceDenied, EvidenceGap, CheckTimeout, OutcomeUnknown`. Für „nicht unterstützt“ bleiben die bestehenden Capability-Fehler nutzbar. Deduplizierung mit `clientKey` analog zur TX-API. Bei unbekanntem Ausgang wird kein Schaltbefehl blind wiederholt.

### Generatoren, Session und Stop

1. Der Runner erwirbt die Schreibressourcen für den aktuellen Kanal, die aktuelle Epoche und die Fixture-Freigabe. Die registrierte Prüfroutine hält eine kurze kontrollierte Lease. Anders als bei allgemeinen persistenten Sendern beendet der Verlust der Runner-Lease den Bench-Lauf. Das Schließen der GUI stoppt einen GUI-gebundenen Lauf. Headless-Läufe brauchen einen lebenden, expliziten Run-Owner.
2. Der Core plant `0x100` alle 100 ms und die wiederholten `DEV_MODE_ENTER`-Nachrichten mit 100 ms als Startwert für dieses Prüfprofil. `ServiceRequestAliveCounter` läuft über alle Serviceframes pro Bus. `ServiceSequence` korreliert einzelne Transaktionen, unabhängig vom Alive. Ein gemeinsamer Service-Broker serialisiert Keepalive und Einzelbefehle. Dafür braucht die API einen gemeinsam besessenen Zähler und eine atomare Sende-/Sequenzvergabe über periodische und Einzel-TX. Ein losgelöster Periodiksender mit eigenem Counter reicht hier nicht. CAN-Tool-Zählerstand, eindeutig akzeptierter TX und Annahme durch das BMS bleiben getrennte Signale.
3. Ein Lauf startet in Ruhestellung. `DEV_MODE_ENTER` (7), Modus `DEV_OUTPUT_TEST=1`, dokumentierter Build-Key aus dem Firmwareprofil. Danach `DEV_OUTPUT_SET` (8) mit einer der Masken `0x01/0x02/0x04/0x08` oder `0x00`. Pro Schritt nur ein aktiver Ausgang. Auswertung wartet auf korrelierte Serviceantwort und neue Status-/Messdaten. EEPROM-Transaktionen nutzen die vorgesehene One-Shot-Semantik mit `BUSY → OK/ERR` zur selben Sequenz. `DEV_OUTPUT_SET` verlängert den Keepalive nicht.
4. Bei regulärem Ende oder Run-Stop folgt bei intakter Verbindung ein begrenzter Versuch mit Maske 0 und `DEV_MODE_EXIT` (9), anschließend Ende der Run-Sender und Freigabeentzug. Globales `Stop All` disarmiert den Core sofort. Cleanup-TX wird dann nicht als zugestellt angenommen. In beiden Fällen wird die für den Lauf verwendete, unabhängige Fixture-Freigabe für Prüfquelle und Spulenversorgung entzogen. Busverlust, Reset, Buswechsel, Zeitüberschreitung und Messlücke führen zu Abbruch. Kein automatischer Wiederanlauf. Die Ergebnisanzeige unterscheidet „TX gestoppt“, „Abschaltung angefordert“, „physisch bestätigt“ und „Zustand unbekannt“.
5. Backend-Timing, Hardware-Überwachung und Abschaltung sind getrennt. Das BMS hat 500 ms Developer-Timeout. Für den Prüfstand gelten zusätzlich eine maximale Einschaltzeit pro Pfad und ein separat wirkender Abschaltpfad. `PCB_30V` referenziert den geprüften isolierten, strombegrenzten Aufbau. Die Panelaktion ist kein Ersatz für die physische Abschaltung und keine HV-Freigabe. [DGUV Information 209-093](https://publikationen.dguv.de/widgets/pdf/download/article/3982)

## 5. Prüfprogramme und Testtiefe

| Prüffall | Eingabe und Erfolg | Phase |
|---|---|---|
| LV-Baseline | Bestückung/Rework, Versorgung und VDDA, Startpegel, Telemetrie, keine Runtime-Rücksprünge, Scheduler/Watchdog und sichere Ruhestellung. | P0 |
| AIR-Actual | Je AIR_N/P `OPEN → CLOSED → OPEN`, Zeitverhalten um 100 ms aufzeichnen. Separater LV-Fehlertest für `SHORT_TO_GND`, `INVALID`, Fault 87/88 und dokumentierten Rearm, sofern Profil unterstützt. | P0 |
| Vier Relais/Schaltpfade | Je Ausgang aus/ an/ aus, andere Ausgänge bleiben aus. Spule/Treiber, Hauptkontakt oder Zweig und Actual messen. Danach optional je 30-V-Zweig im dafür vorgesehenen Aufbau. Die Boards erlauben bekannte Messbelege oder neue Messung je Ausgang. | P0 |
| HV-Messketten 0/15/30 V | VAccu, VVehi und VDcdc **jeweils am vorgesehenen Anschlusspaar** mit DMM-/DAQ-Referenz prüfen. Beispielanker bei 3,3 V: 30 V entsprechen nominal ca. 133 Counts Δ. Nullpunkt, Kanalzuordnung und Skalierung separat bewerten. | P0 |
| Stop, Watchdog, Shutdown Chain | Keepalive-Ausfall und `DEV_MODE_EXIT` getrennt im vorgesehenen LV-Aufbau prüfen. CAN-Zustand, physische Abfallzeit, Gate-/Latch-Reaktion und unabhängigen Fixture-Stop protokollieren. | P0 |
| CAN2, Dual-CAN, Failover | Anschluss-/RX-/TX-Nachweis je Kanal. Failover und Rückkehr in einem eigenen Run, exklusiver Kanalbesitz und getrennte Adapter-/DUT-Zeitbasis. Ein normaler Ausgangstest bricht bei unerwartetem Autoritätswechsel ab. | P1 |
| Board ADC / TSAL / IMD / Leakage | VBatt-Knick, VREF/VDDA, NTC1–5, Leakage-Sense; TSAL/DangerV-/IMD-Hardwarepfade mit definierten Stimuli und Messpunkten. Spätere Firmwaredecoder als eigene Capability. | P1 |
| TLE-Stack | Ein Slave zuerst. Beide Kommunikationspfade, Zell-/Temperatur-Samplecounter, TMPMUX, Referenzen, Ring/Fallback. Anschließend 18-Slave-Profil separat. Balancing-Ausgänge bleiben bis eigener Freigabe gesperrt. | P1/P2 |
| EEPROM | `CONFIG_READ`, expliziter Testpage-Selbsttest bei Bedarf; Stage/Commit und Power-Cycle als separates Persistenzprogramm. Write-Gates inkl. bestätigter AIR-OPEN-Zustände beachten. | P1 |
| Integrierter Systempfad | Normaler HV-/DCDC-Stateflow, Vorladen mit Ersatz-Zwischenkreis, Laden, Fehlerreaktionen und Last-Persistenz nur mit nachgewiesenen Firmware- und Fixture-Fähigkeiten. | P2 |

P0 ist der erste PCB-Prüfumfang. Weitere Prüfungen erscheinen als Capability-gebundene Einträge. In M1 dient das Panel als zweite Abnahme nach dem virtuellen DICV3-Roundtrip. Demo nutzt ein isoliertes virtuelles BMS und simulierte Messquellen. `baseline.lv` und ein virtueller Schaltpfad belegen UI-/API-Gleichheit und Service-Matching. M2 prüft DICV3/Classical. Reale BMS-Inbetriebnahme setzt das qualifizierte eigene CAN-FD-Target, ein bestätigtes Firmware-/DBC-Profil und die passende Fixture-Freigabe voraus. Der vollständige wiederholbare Bench Runner benötigt Leases, Service-Broker, Evidenz/Recorder und Fixture-Adapter. Der 1-ms-Timingnachweis bleibt adapter- und lastprofilgebunden. Dieser BMS-Testfall verwendet primär 20/100-ms-Telemetrie und 100-ms-Sender.

## 6. Was das BMS-Projekt zur Integration liefert

| Übergabe | Inhalt und Zeitpunkt |
|---|---|
| DBC und Protokoll-Snapshot | `pack_controller.dbc` mit SHA-256, Git-Commit und erwarteten Nachrichtentakten, DLCs, Enums, Quality-/Validbits und Profilabweichungen. Historische DBCs zu 007/010/017 für Live-vs.-Replay-Abnahme, je Trace mit eigener Bindung. |
| Firmwareprofil | `BOARD_BRINGUP`-Artefakt mit Hash, Protokollversion, vorhandener Developer-/EEPROM- und TLE-Funktion; separates Profil für `PACK_162S2P`. Prüfvorschläge für Alive, Reset, Safety-Gates, Serviceantworten und Faults aus den Quellverträgen. |
| Board-Profil | Getesteter Board-/Rework-Stand, Steckverbinder und I/O-Mapping, Analog-Skalierung und Kanalbezüge, Zuordnung der beiden Botch-Wires, ruhende und aktive Rückmeldungen, je dokumentierter Messpunkt und Signaldomäne. |
| Fixture-/Limitsprofil | Mess- und Bedienkanäle, genaue Quelle und Aufbauart, freigegebene Soll-/Grenzwerte, Fristen, maximaler Einschaltzeitraum und Toleranzherkunft. Das CAN-Tool übernimmt die validierten Limits pro Lauf unveränderlich. |
| Referenzdaten | Kleine versionierte ASC-/Signal-Fixtures für Boot, AIR-Botch-Wire, EEPROM BUSY/OK, Session-Ablauf und typische Fehler. Physische Scope-/DAQ-Belege ergänzen die Sequenzen zur Hardwareabnahme. |

Die aktuelle Firmware reicht für den ersten BMS-spezifischen Integrationsschritt. Ein zusätzlicher Firmware-„Panelmodus“ ist dafür unnötig. Spätere Änderungen, falls eine konkrete Messlücke sie erfordert, sind ein expliziter Diagnosesatz für Build/Capabilities, AIR-ADC-Rohwerte über CAN und aussagekräftige Reset-/Fehlerursachen. Vor Erweiterung dokumentieren, welche Daten derzeit nur via SWD oder externem Messgerät verfügbar sind.

## 7. Panelimport und Abnahme

Die JSON-Datei legt **Tabs, Widgettypen, Bindungen, LED-Polaritäten, Buttons, Prüfprofile und -schritte** fest. Root-Felder `schemaVersion, kind, panelId, panelRevision, bindings, profiles, tabs, checkCatalog`. Die logischen Aliase `bms-main` und `pack-controller` werden im Importdialog auf Kanal und konkrete DBC aufgelöst. `bms-backup` ist optional. Capabilities stammen aus Host und Projektprofil. `checkId` verweist auf den Katalog und `evidence` auf registrierte Messquellen. Schritte mit `expect` verwenden typisierte Vergleiche. `equals` vergleicht den DBC-Wert, `stateIs` einen vorab auf den DBC-Choice-Wert abgebildeten semantischen Zustand. Ein `limitsRef` verweist auf die abgenommenen physischen Werte und Zeitgrenzen im Fixture-Profil. Der Importer muss Referenzen, Operatoren, Maschinenzustände und Grenzen auflösen, bevor er schreibende Tests anbietet. Ein Profil ohne freigegebene Grenzwerte kann Referenzmessungen aufzeichnen. Es erhält kein numerisches PASS aus Beispielwerten.

Die erste Implementierung kann definierte `type`-/`operation`-Werte auf registrierte Runner-Handler abbilden. Für jedes neue Makro prüft der Importer Eingaben, bekannte Schritte, belegte Fähigkeiten und eine Abbruchroute. Ein Eintrag mit `definitionStatus: "planned"` zeigt seinen vorgesehenen Prüfzweck und bleibt in der Ausführung gesperrt.

| Abnahmepunkt | Erwartung |
|---|---|
| Import und Bindung | JSON öffnen, Tabs vollständig anlegen, DBC/Kanalzuordnung speichern. Fehlende oder mehrdeutige Bindungen zeigen Reparaturhinweis und sperren nur abhängige Aktionen. |
| Virtuell / Trace | DBC-Samples und aufgezeichnete Legacy-Traces abspielen, Stale/Gaps, Status-/Analog-Protokollwechsel und Steckerziehen simulieren. Replay darf keinen physischen TX auslösen. |
| API / GUI | Derselbe `checkId` und dasselbe Profil liefern headless und aus der GUI dieselben Schritte, Ressourcen und Resultate. Pause der Anzeige stoppt weder Erfassung noch Runner. |
| Fehlerinjektion | Queue-/TX-Fehler, verspätetes oder falsches `0x121`, Busy ohne Abschluss, fehlendes Actual, zusätzliche Relaisbewegung, fehlende DAQ-Probe, Stop, Reset, Watchdog und Disconnect führen zum passenden Ergebnis und nachvollziehbaren Cleanup. |
| Physische Abnahme | Reales FD-Backend und Board am Prüfstand. Jeder PASS verweist auf erforderliche Messkanäle und den passenden Rohtrace. Manuelle Evidenz trägt Messgerät, Zeit, Messpunkt und Bediener. |

**Projektquellen:** [CAN-Tool-Schnittstellen](https://chatgpt.com/library?file_id=libfile_e20496e2ce38819180031a2ebab0d55f&account_id=personal) · [CAN-Tool-Oberfläche](https://chatgpt.com/library?file_id=libfile_c1cfa9984fbc81918fe14047a28febea&account_id=personal) · [PCB-Prüfablauf](https://chatgpt.com/library?file_id=libfile_b68752c5e20c81918387ca336ae1ebd8&account_id=personal) · [IBN-Matrix](https://chatgpt.com/library?file_id=libfile_4c7c414dabe48191b79691010ad77ba2&account_id=personal).
