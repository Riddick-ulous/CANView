# CANView v1 · Vertrag der Trockenimplementierung

Spezifikationsbasis `fbc0853d59e496b5f3e55a09d36febf29f84457a` mit `01` bis `06`, Panelrevision 1 und zugehöriger HTML-Vorschau. Der Build-, Start- und Prüfpfad steht in der [README](../README.md).

## Lokale API und Besitz

Windows Named Pipe `\\.\pipe\CanTool-v1-<UserSID>[-<instance>]`. AppContainer-Prozesse verwenden den lokalen AppContainer-Namensraum. Der Server registriert die Pipe mit expliziter Benutzer-ACL und sperrt Remote-Clients. Der Python-Client gleicht den Server-PID im Handshake mit der über Windows ermittelten Pipe-Identität ab. In der GUI-Startvariante kommt der Abgleich mit dem Kindprozess hinzu.

Vier Bytes unsigned little-endian enthalten die exakte Länge der folgenden UTF-8-JSON-Nachricht, höchstens 1 MiB. Requests und Responses werden auf einem Steuerhandle abgewickelt. Eine eigene Verbindung wird nach `events.subscribe` zum Eventstream. Ein Subscriber beendet sein Abo durch Schließen dieses Handles. Ein `events.read` mit zu altem Cursor liefert `HistoryExpired`. Der Stream stellt stattdessen einen expliziten `Gap` vor seine nächste verfügbare Batch. Idle-Batches halten vorgeschobene Zeit und Cursor aktuell. Eine Batch enthält höchstens 128 Events. Die Streams lesen einen begrenzten Ring und blockieren den Core beim Schreiben der Pipe nicht.

`sessionId + seq` identifiziert einen Frame. `cursor` identifiziert die Position im Eventjournal. Epoch, Zeitstempel, Slotindex und Sequenzen werden als Dezimalstrings übertragen. CAN-ID, DLC und dokumentierte kleine Zustandszahlen bleiben JSON-Zahlen. Eine Bindungsrevision gilt ab dem nächsten Ingress. `tx.send`, `senders.start`, `checks.start` und `checks.respond` verlangen einen stabilen `clientKey`. Semantisch gleiche Wiederholungen erhalten das ursprüngliche Ergebnis, bis der Eintrag verdrängt wird. Ein gleiches Schlüsselfeld mit abweichenden Argumenten liefert einen Fehler.

### Beispiele

```json
{"id":"1","op":"hello","args":{"version":1}}
{"id":"1","ok":true,"result":{"version":1,"serverPid":4242,"simulated":true,"manualClock":true,"maxMessageBytes":1048576}}
{"id":"2","op":"channels.open","args":{"channelKey":"dicv3:can0","busConfig":{"frameFormat":"classical","nominalBitrate":1000000}}}
{"id":"3","op":"channels.arm","args":{"channelKey":"dicv3:can0","channelEpoch":"1","armedGeneration":"1"}}
{"id":"4","op":"tx.send","args":{"channelKey":"dicv3:can0","channelEpoch":"1","armedGeneration":"2","clientKey":"probe-01","frame":{"id":802,"idFormat":"standard","frameFormat":"classical","dlc":3,"dataHex":"A1 B2 C3"}}}
{"id":"4","ok":true,"result":{"attemptId":"a1","status":"queued"}}
{"id":"5","op":"sim.advance","args":{"ms":0}}
{"id":"5","ok":true,"result":{"nowNs":"0"}}
```

```json
{"topic":"all","cursor":"5","nowNs":"0","events":[{"type":"TxEvidence","cursor":"5","timeNs":"0","simulated":true,"data":{"attemptId":"a1","status":"controllerAccepted","channelEpoch":"1","timeNs":"0","simulated":true,"source":"virtual-dicv3"}}]}
{"id":"6","ok":false,"error":{"code":"StaleEpoch","message":"Channel epoch changed","details":{},"retryable":false}}
```

Der Core vergibt Armierungsgenerationen. `channels.arm` bekommt den aktuellen Wert und bestätigt die wirksame Generation. `tx.send` und `senders.start` verwenden diesen Rückgabewert. `tx.get` liefert Auftrag, Controllerannahme und Peer-Beobachtung als eigene Evidenzschritte. Eine eindeutige Annahme erzeugt genau eine TX-Trace-Zeile. Die Peer-Beobachtung enthält ein eigenes dekodiertes Frameobjekt und seine `wireAttempt`-Korrelation. Ein Frame kann nach einem injizierten Beobachtungsausfall mit Controllerannahme und ohne Peer-Evidenz enden. Bei `OutcomeUnknown` entwaffnet der Core und bricht ausstehende TX-Versuche ab.

```json
{"id":"b1","op":"panels.open","args":{"panelId":"ekart.ress-packcontroller.bms-master","panelRevision":1,"mode":"demo","profileId":"PCB_LV"}}
{"id":"b2","op":"checks.start","args":{"panelInstanceId":"panel1","panelRevision":1,"checkId":"baseline.lv","parameters":{},"clientKey":"baseline-01"}}
{"id":"b3","op":"checks.respond","args":{"runId":"b1","promptId":"confirm-lv","expectedStepRevision":2,"value":true,"evidenceRef":"virtual-operator","clientKey":"confirm-01"}}
```

## Operationen

| Gruppe | Implementierter Pfad |
| --- | --- |
| Kanal | `channels.list/getCapabilities/open/close/status/arm` |
| Ereignis und Frame | `events.subscribe/read`, `frames.read` mit `afterSeq`. Topics `all`, `checks.events` und `signals` verwenden denselben Cursor. |
| DBC | `dbc.import/bind/list`. Import nimmt `text` (UTF-8) oder `dataHex` mit `encoding` entgegen. Bind nimmt `expectedRevision`, `hashes[]` und optional `choices[]` mit numerischer `id` und `sha256` für Kollisionen. |
| Sender | `tx.send/get`, `senders.preview/create/list/get/update/start/pause/resume/stop/status/stopAll`. `preview` gibt das kodierte Startframe zurück. `update` nimmt `senderId`, `expectedRevision` und das vollständige `config`-Objekt. |
| Panel | `panels.validate/open`, `signals.snapshot`, `checks.list/validate/start/status/respond/stop/result`, `fixture.status`. `panels.open` liefert die isolierte Kanal-/DBC-Bindung. |
| Projekt | `project.snapshot/restore` für DBC-Dateien, Bindungsrevisionen und Senderentwürfe. `restore` erwartet `project`, prüft Hashes und Entwürfe, meldet das Revisionsmapping und entwaffnet bei erfolgreicher Übernahme. |
| Injektion | `sim.advance`, `sim.peerSend`, `sim.peerBatch`, `sim.disconnect`, `sim.busOff`, `sim.nextTxFault`, `sim.bmsFault`, `deployment.simulate`, `core.shutdown`. |

**Scheduler.** `periodMs` ist ganzzahlig ab 1. `latenessBudgetUs` ist optional und standardmäßig 0. Start der manuellen Uhr kann Slot 0 mit `sim.advance(ms=0)` abarbeiten. Ein Sprung über fällige Sollslots meldet `SlotGap`. Pro Tick und Sender ist höchstens ein Versuch für den jüngsten fälligen Slot möglich. Am Defaultbudget von 16 periodischen Versuchen pro Tick resultiert weiterer Bedarf in `SimulatorBudget`. Die Single-TX-Queue hat 32 Plätze. Accepted-Counter reagieren ausschließlich auf eindeutige Annahme. Pause verschiebt die Sollzeit um die Pausendauer. Stop und Reconnect verlangen gegebenenfalls eine neue Freigabe und einen neuen Run. Das Testprofil enthält 1.000 virtuelle Sollslots mit exakt 1 ms Messabstand.

**Zeit und Störungen.** `sim.advance(ms, stepMs?)` darf höchstens 10.000 ms und 1.000 Schritte in einem Request bewegen. Ohne `stepMs` wird der Zielzeitpunkt direkt angesprungen. DICV3-RX erzeugt einen 32-Bit-Tick bei 1 MHz. Die Simulation bildet ihn innerhalb eines Wrap-Horizonts in die injizierte Zeit ab. `sim.peerSend` ohne Frame verwendet `0x321 11 22 33`. `sim.peerBatch` nimmt bis zu 32 Frames. `fragmentBytes`, `badCrc`, `duplicate`, `drops` und `channelEpoch` erlauben kontrollierte Störungen.

**BMS-Run.** Die Demo nutzt eine eigene Session, Framefolge, DBC und Fixture-Zustände. Die Baseline wartet auf einen versionierten Bedienerprompt und wertet danach neue Telemetrie aus. Der AIR_N-Pfad startet virtuell in Ruhestellung. Keepalive und Einzelbefehle teilen sich pro Demo-Bus einen Alive- und einen Transaktionszähler. Die Antwort muss Befehl, Sequenz und Epoche treffen und nach dem Auftrags-Cursor liegen. Der Run wartet auf neue Switch- und Actual-Belege. Der virtuelle Einzeltest hat eine 5-s-Run-Frist. Beim regulären Stopp wird begrenzt Maske 0 und EXIT versucht. Beim globalen Stop All wird sofort entwaffnet und der unabhängige virtuelle Fixture-Pfad abgeschaltet. Der Ergebnisdatensatz unterscheidet Stop-Grund, Shutdown-Anforderung, Antworten und Fixture-Zustand.

## CANB-Bridge v1

Alle Mehrbytefelder sind little-endian. Der Parser akzeptiert beliebige Read-Fragmentierung. Der maximale Payload beträgt 4.096 Bytes. Ungültige Magic, Version, Typ, Reserviertbits, Länge oder CRC führen zur Resynchronisation. Die Sequenz der Datenpakete beginnt pro Epoche bei 1. Die primäre Lückenerkennung verwendet die pro Epoche fortlaufende RX-Sequenz in den Nutzdaten.

| Offset | Feld | Format |
| --- | --- | --- |
| 0 | Magic | Vier ASCII-Bytes `CANB` |
| 4 | Version | `u8`, fest `1` |
| 5 | Typ | `u8`, `1` Steuerrequest, `2` RX-Batch, `3` TX-Request, `4` Steuerantwort |
| 6 | Reserviert | `u16`, null |
| 8 | Payloadlänge | `u32`, ohne Header und CRC |
| 12 | Sequenz | `u64` |
| 20 | Nutzdaten | Größenvorgabe aus Header |
| 20 + Länge | Prüfsumme | CRC-32/ISO-HDLC über Header und Payload, als `u32` gespeichert |

`hello/welcome` prüft Version, Nonce und Request-ID. `open/opened` korreliert Request-ID, Port und neue Epoche und enthält ein virtuelles Session-Token. Die v1-Trockensimulation verwendet Epoche und Wire-Attempt für binäre TX-Requests. Lease und Tokenprüfung in einer realen Firmware-Bridge sind Teil des späteren Runtime-Profils.

RX beginnt mit `port:u16` (`0`), `count:u16` (`1..32`), `epoch:u64` und `firstRxSeq:u64`. Ein Record besteht aus `tick:u32`, `id:u32`, `dlc:u8`, `flags:u8`, `reserved:u16` und `data[8]`. DICV3-v1 verwendet Standard-Datenframes, Null bei Flags/Reserviertbits und Null-Padding hinter dem Payload. TX verwendet einen Record und die Wire-Attempt-Nummer im entsprechenden Sequenzfeld. Der virtuelle Controller dekodiert den TX-Request und übergibt eine eigene Datenlieferung an den separaten Peer-Parser.

### Referenzvektor

```text
43 41 4E 42 01 02 00 00 28 00 00 00 01 00 00 00
00 00 00 00 00 00 01 00 01 00 00 00 00 00 00 00
01 00 00 00 00 00 00 00 00 00 00 00 21 03 00 00
03 00 00 00 11 22 33 00 00 00 00 00 12 BF 40 9D
```

Erwartet sind 64 Bytes gesamt, 40 Bytes Payload, Packet-/RX-Sequenz `1`, Epoche `1`, Tick `0`, ID `0x321` und drei gültige Bytes `11 22 33`. Die Prüfsumme `0x9D40BF12` ist als `12 BF 40 9D` gespeichert. [Der Integrationstest](../tests/test_phase1.py) liest die Felder unabhängig mit Python-`struct` und vergleicht `zlib.crc32` mit der festen Fixture und dem vom C++-Core erzeugten Vektor.

## Vorlage für den späteren Vergleich

Den virtuellen Lauf über `python -m canview.headless reference` erfassen. Das JSON enthält den Bridge-Vektor, die zwei Frame-Referenzen, TX-Annahme, virtuelle Peer-Beobachtung, Stop-Status und drei BMS-Ergebnisse. Prozess- und Sitzungskennungen werden beim Start neu vergeben. Für die spätere messbare Gegenprobe bilden CAN-ID, DLC, Payload, Richtung sowie getrennte Controller- und Busbeobachtung den Vergleich. In Phase 1 standen ausschließlich virtuelle Adapter zur Verfügung.
