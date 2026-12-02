# 03 · Schnittstellen und Datenmodell

Entwurf · [Anforderungen](01-anforderungen.md) · [Architektur](02-architektur.md) · [Oberfläche](04-oberflaeche.md) · [Validierung](05-validierung-und-roadmap.md)

## Kanonische Datensätze

| Datensatz | Felder und Invarianten |
| --- | --- |
| `DeviceRef` / `ChannelRef` | `providerId, deviceId, portId, identityQuality`. Laufzeit-Handle separat. `channelEpoch` steigt beim Öffnen, nach Reset oder Fehler-Recovery mit neu aufgebauter Session. `channelKey` ist die Projektbindung. |
| `Frame` | `sessionId, seq, channelKey, channelEpoch, direction, kind, id, idFormat, frameFormat, dlc, payload, brs, esi, stamp, bindingRevision, flags`. Richtung `rx/tx`, Typ `data/remote/error/status`. IDs 0–0x7FF bzw. 0–0x1FFFFFFF. Daten: DLC-Code 0–8 bei Classical, bei FD 0–8 direkt plus 9–15 für 12/16/20/24/32/48/64 Bytes. RTR nur Classical, kein Payload trotz Anforderungslänge. Status/Error mit herstellerspezifischen Details, ohne erfundene Arbitration-ID. Fehlerhafte Reporte erhalten die angelieferten Rohdaten und einen Status. `sessionId + seq` ist die stabile Frame-Referenz innerhalb eines Messstroms, auch für Aufzeichnung und Plot. |
| `Stamp` | `hostIngressNs, measurementNs?, clockDomain, origin, resolutionNs?, nativeTicks?, mappingQuality`. Host-Slot und Write-Zeiten gehören in TX-Evidenz. 64-Bit-Sequenzen und Nanosekunden im JSON als Dezimalstrings. |
| `DecodeResult` | Frame-Referenz, Bindungsrevision, DBC-Hash, Nachrichtenreferenz, Qualität, Signale mit Rohwert, physikalischem Wert, Einheit und optionalem Choice-Label. Signalwerte mit Integer-Präzision oberhalb sicherer JSON-Integer als typisierte Dezimalstrings. Plot-Samples und dargestellte Min-/Max-Werte behalten die Frame-Referenz. |
| `TxAttempt` / `Run` | Ein Versuch hat `attemptId, runId?, configRevision, channelEpoch, slotIndex?, deadlineNs, deadlineClockDomain, writeStartNs?, writeReturnNs?, status, evidence[]`. Lauf enthält `schedulingMode` und das qualifizierte Timingprofil. Laufzustände `idle, running, paused, stopping, stopped, needsRearm, failed`. Lauf-ID, Konfigurationsrevision und Kanalgeneration identifizieren jede Änderung. |
| `Gap` / `BusState` | Lücke mit Schicht, Ursache, `fromSeq/toSeq` falls bekannt, Stückzahl oder `null`, Epoche und Zeitfenster. Buszustand `active, warning, passive, busOff, unknown` nur soweit nachweisbar, getrennt von Kanalzustand `available, opening, online, faulted, disconnected` und TX-Freigabe. |

Channel-/ID-Schlüssel der Letztwertansicht: `(channelKey, channelEpoch, direction, idFormat, frameFormat, id, kind)` für Daten/RTR. RX und TX haben getrennte Zahlen. Beim RX zählen gelieferte Frames. Beim TX zählen eindeutige Annahmen des Backends mit entsprechend ausgewiesener Evidenz. „Zuletzt“ meint den letzten Empfang bzw. die letzte Annahme. Bus-/Statusereignisse bleiben im Ereignisstrom.

## Adaptervertrag

| Operation / Ereignis | Vertrag |
| --- | --- |
| `discover()` | Untätige Kandidaten mit Identität, Verfügbarkeit, SDK-/FW-Metadaten und Kanal-IDs. Keine CAN-Initialisierung, keine TX-Nachricht. Virtuell konfigurierbare Identitäten und Fehler; realer Probe-Transport nach positivem Gerätefilter. |
| `capabilities(ref)` | Fähigkeiten auf Geräte-/Kanalebene jeweils `supported, unsupported, unknown` mit Herkunft (Hersteller, Geräteabfrage, Prüfstand), Grund und aktuellem Besitz/Zugriffsmodus. RX/TX, CC/FD, Std/Ext, RTR, nominal/data Bitrate und Presets/Timing, Listen-only, Empfängerstatus, Busstatus, Zeitstempel, Echo, korrelierte TX-Bestätigung, physischer Mehrfachzugriff, parallele Kanäle. Scheduling-Modi (`host/device`), lokal ausführbare Generatoren, Controller-Cancel und freigegebene Periode mit Profilkennung separat ausgeben. |
| `open(ref, mode, busConfig, access)` / `close(session)` | `busConfig` legt Classical oder FD, nominale Bitrate, bei FD auch Datenbitrate und Timingprofil fest. BRS ist pro FD-Frame auswählbar und vom Kanalprofil abhängig. Betriebsart `normal/listenOnly`, Besitz `exclusive/ecuTap/ecuInjection` soweit angeboten. Effektive Konfiguration zurückmelden. Kein stiller Wechsel der Bitrate oder Betriebsart. Idempotentes Schließen. |
| `readBatch(session, limit)` / `write(session, attempt)` | Reads liefern Frame, Status, Echo und Overrun mit Rohstatus. Leere Queue regulär. Write meldet `accepted, rejected, outcomeUnknown` plus Treiberstatus. Bus-/Adapter-TX-Evidenz später als Event. Bei unklarer Übergabe wird der Lauf pausiert/entwaffnet und es gibt keinen automatischen Wiederholungsversuch. |
| `status(session)` / `watch()` | `BusStateChanged, CapabilityChanged, Disconnected, TransportStalled, Gap, TxEvidence` mit Epoche. GUI zeigt fehlende/ungeklärte Optionen deaktiviert mit Grund, API antwortet mit `UnsupportedCapability` oder `CapabilityUnverified`. |

### DICV3 und virtueller Adapter

DICV3 meldet initial einen einzigen Classical-CAN-Port `can0`, mit dem Boardprofil für 1 Mbit/s. Der erste integrierte Roh-Roundtrip verwendet 11-Bit-Datenframes. Der HAL-/bxCAN-Pfad ist vorhanden. `CAN.h` definiert eine 16-Einträge-Letztwerttabelle und eine Software-TX-Queue mit 32 reservierten Einträgen. Der RX-Callback reicht `StdId` und `HAL_GetTick()` weiter, TX setzt `CAN_ID_STD` und `CAN_RTR_DATA`. Extended-/RTR-Frames müssen anhand des kompletten HAL-Headers separat qualifiziert werden. Display, ADC und LED-Bestand dienen als Regression. Die Bridge erfasst vor bzw. statt der Letztwertverdichtung, beansprucht einen eigenen gebundenen RX-Puffer und ordnet TX-Evidenz der tatsächlichen Mailbox zu. Das alte FIFO ist kein 1-ms-Scheduler. [DICV3 CAN.c](https://github.com/Riddick-ulous/DICV3/blob/d51454e13d933ebba6de13448f6a87948dbcf0af/Firmware/Core/Src/CAN.c) · [DICV3 CAN.h](https://github.com/Riddick-ulous/DICV3/blob/d51454e13d933ebba6de13448f6a87948dbcf0af/Firmware/Core/Inc/CAN.h) · [STM32F0 bxCAN](https://www.st.com/resource/en/reference_manual/rm0091-stm32f0x1stm32f0x2stm32f0x8-advanced-armbased-32bit-mcus-stmicroelectronics.pdf)

Der virtuelle DICV3 ist das erste lauffähige Backend. Ein deterministischer Gegenknoten liefert Testframes und beobachtet TX. Dieselbe Bridge- und Adapter-Semantik deckt Discovery, RX/TX, Besitz, Bus-off und Reconnect ab. Kontrollierte Uhr, Fragmentierung, FIFO-/Ringverlust, Duplikate, Wrap sowie verzögerte Statusereignisse sind injizierbar. Der Fake meldet Simulation explizit und setzt keine reale Hardware-Freigabe.

### TX-Evidenz und Echo

`requested` bezeichnet einen lokalen Auftrag. `driverAccepted` besagt, dass der Host-Treiber `Write` annahm. Bei Geräteplanung steht `controllerAccepted` für die vom Dongle gemeldete Annahme eines einzelnen Slots durch den FDCAN-Controller. Eine Antwort auf das Laden eines Plans zählt dafür nicht. `adapterConfirmed` braucht eine explizite, versuchsbezogene Bestätigung. Ihre Semantik (z. B. TX-Event des CAN-Controllers) kommt aus dem Adapter. `selfEcho` ist ein gekennzeichneter, vom Adapter gemeldeter eigener Frame. `externallyObserved` kann erst ein unabhängiger Beobachter melden und wird mit Quelle und Korrelationsqualität gespeichert. Fehlendes Echo erzeugt keine implizite Bestätigung und keinen Wiederholungsversuch. Eine Anwendung auf der Gegenseite kann ihre Verarbeitung nur über einen eigenen Protokollstatus belegen.

Ereignisse des eigenen Sendepfads werden über `attemptId` und Mailbox-Zuordnung korreliert. Ein lokales Echo bzw. Controller-TX-Ereignis wird als TX-Evidenz ausgewiesen und erhöht den RX-Zähler nicht. Der Erstbackend braucht kein synthetisches Echo. Echte identische Frames von anderen Teilnehmern bleiben getrennte RX-Ereignisse. Der externe PCAN dient beim ersten Hardwaretest als Buspartner außerhalb der Anwendung. Die Anwendung zeigt seinen Frame als DICV3-RX und die eigene Sendung als DICV3-TX. Der tatsächliche Empfang dieser Sendung wird am PCAN geprüft. Zeitgenaue externe Busbeobachtung wird separat qualifiziert.

## DBC-Vertrag

1. Originaldatei als unveränderlichen Snapshot mit SHA-256, Dateiname, Encoding, Parser-Version und Importdiagnostik speichern. Textencoding standardmäßig cp1252, explizit im Import änderbar. Adapter für die native DBC-Bibliothek normalisiert Text, Nachrichten und Signale beim Import. Import in Vorschau, striktes Layout prüfen. Index aus allen Nachrichten vor Lookup aufbauen, damit doppelte Schlüssel auch innerhalb derselben Datei auffallen. Signale prüfen auf Länge/Position, Überlappungen je Multiplexerzweig, Multiplexerbezüge, Faktoren, Grenzen und unterstützte Signaltypen. Fehlerhafte neue Kandidaten verändern die aktive Revision nicht.
2. Auflösung über `(channelKey, idFormat, frameFormat, id)`. DBC-Extended-Markierung nach Bibliothek normalisieren, nicht aus Größe der ID ableiten. CC/FD aus DBC-Metadaten oder explizitem Importmapping. Treffen mehrere Definitionen zu, blockiert der Schlüssel bis zur expliziten Wahl. Keine bevorzugte Ladefolge. Wahl referenziert DBC-Hash und Nachrichten-ID/Position im Snapshot.
3. Änderung wird atomar beim Freigeben eines Zuordnungssnapshots wirksam. Ingress speichert die aktive Bindungsrevision je Frame. Historie behält ihre Revision, optionaler Re-Decode ist ab M3 eine explizite neue Ansicht. Sender und Plotquellen referenzieren eine konkrete Revision. Bei Änderung markiert die GUI abweichende Revisionen. Laufende Sender verwenden den bisherigen Snapshot bis zum bewusst freigegebenen Wechsel. Quellenwechsel in einem Plot erzeugen eine sichtbare Grenze.
4. RX dekodiert bei exakter Nutzdatenlänge und gültigem Format. Beispiele für Qualität: `unbound, ambiguous, invalidLength, unsupportedSignal, invalidMux, decodeError, outOfRange, valid`. Teil- oder Fehldecoding produziert keine erfundenen Samples. Dekodierbare Werte außerhalb DBC-Grenzen erscheinen mit Warnstatus und Rohwert. Wertebeschreibungen per Rohwert zuordnen und physikalischen Zahlenwert behalten. Ein bekannter inaktiver Mux-Zweig liefert kein Sample.
5. TX setzt bei DBC-Nachrichten alle aktiven Pflichtsignale über Basiswerte, validierte explizite Defaults und Generatoren. Unbekannte, fehlende oder inaktive mitgesendete Signale werden abgelehnt. Mux-Schalter und aktiver Zweig müssen vor Encoding feststehen. Integersignale: `raw = (physical − offset)/factor`, kaufmännische Quantisierung mit halben Schritten weg von null, signed als Zweierkomplement. Physikalischer Eingang und rückquantisierter Wert müssen deklarierte sowie darstellbare Grenzen einhalten. Packen über Rohwerte ohne zweite Skalierung. Intel verwendet DBC-LSB-Startbit, Motorola DBC-MSB-Startbit mit DBC-Bitlauf. IEEE-Float-Signale nur nach bestandenem Codec-Test und klarer Native-Quantisierung, sonst Importdiagnose und Sperre der betroffenen TX-/Dekodierfunktion; nicht-endliche Eingaben abweisen. Choices im MVP als Ausgabe, API sendet numerisch in physikalischen Einheiten.

Einfache Prüfdaten für 4 Bytes. Intel signed 12 Bit ab Bit 0 mit Faktor 0,25 und Offset −1 erhält physikalisch −1,5, also Rohwert −2. Motorola unsigned 12 Bit ab DBC-Bit 23 erhält 0xABC. Erwarteter Payload `FE 0F AB C0` bei Null-Padding. [dbcppp](https://github.com/xR3b0rn/dbcppp) · [cantools als mögliche Prüfreferenz](https://cantools.readthedocs.io/en/latest/)

## Generator- und Sendersemantik

| Typ | Parameter und Berechnung |
| --- | --- |
| Konstante | `value`, in physikalischer Einheit bzw. als Rohinteger. |
| Sinus | `offset, amplitude ≥ 0, frequencyHz > 0, phaseCycles`. `offset + amplitude × sin(2π × (frequencyHz × t + phaseCycles))`. |
| Rechteck | `low, high, frequencyHz, dutyCycle, phaseCycles`. `high` falls normierte Phase strikt kleiner als Duty Cycle, sonst `low`. Duty Cycle 0 bis 1. |
| Rampe | `start, end, durationMs, mode=once|repeat|triangle, phaseCycles`. Linear über die normierte Zeitphase. Once hält den Endwert, Repeat springt an der Periodengrenze, Triangle kehrt nach der Dauer um. Ausgangsphase standardmäßig 0. Für Once Startphase 0, für Triangle Phase bezogen auf die volle Hin-und-zurück-Periode. |
| Zähler | `initial, step, min, max, tick=accepted|time, tickMs?, overflow=wrap|saturate|error`. Wert am Slot `initial + step × n`; Wrap über inklusiven Integerbereich via Modulo. Bei Saturate an Grenze klemmen; bei Error betreffenden Versuch ablehnen und Lauf beenden. Integerdomäne. Bei DBC bedeutet ein Schritt eine ganze physikalische Einheit mit anschließender DBC-Quantisierung; UI zeigt replizierte quantisierte Werte. |

Analoge Parameter sind endliche Zahlen. Integerfelder bekommen exakte Integer bzw. explizite Quantisierung (halbe Werte weg von null). Rohbitfeld: `startBit, bitLength, order=lsb0Linear|dbcMotorola, signed`; Rohbyte 0 belegt Bits 0–7. Bitbreite 1–64, Payloadgrenze prüfen, kein implizites DLC-Wachstum. Analoge Generatorwerte außerhalb möglicher Grenzen lehnt die Vorschau bei beweisbarem Überschreiten ab. Runtime-Bereichsfehler beenden den betroffenen Lauf mit Diagnose. Warnung bei Generatorfrequenz/Sendetakt, die Kurvenform oder kurze Pulse unzureichend abtasten können.

**Zeit und Zählen.** Zeitfunktionen verwenden geplante aktive Slotzeit `t` ab explizitem Start, `n = floor(t / tickMs)` für Zeitzähler. In laufender Zeit laufen solche Funktionen über verpasste/abgelehnte Slots hinweg. Für `accepted` beginnt `n=0`. Eindeutige Annahme durch das aktive Backend erhöht den Index. QueueFull, verworfene Deadline und klare Write-Ablehnung erhöhen ihn nicht. Nachträgliche Bestätigungen und Echo beeinflussen ihn nicht. Bei unbekanntem Write-Ausgang Lauf unterbrechen. Neustart erzeugt eine neue Lauf-ID mit Initialzustand. Explizites Pause friert aktive Zeit und Zähler an der bestätigten Barriere ein, einschließlich davor angenommener Versuche. Resume verwendet erhaltene Phase und nächste passende Frist auf verschobener Zeitachse, sofern vom Backend angeboten. Stop/Neustart setzen Phase und Zähler zurück. Anzeige-Pause beeinflusst keinen Sender.

**Payload-Reihenfolge.** Pro Versuch frische Basis, DBC-Generatorsignale einsetzen, aktiven Zweig validieren und auf deterministische Null-Padding-Basis encodieren. Rohmodus nutzt explizite Basisbytes. Danach Rohpatches/Bitfeldgeneratoren auf bisher ungeschriebene Bits anwenden. Zwei dynamische Schreiber für dasselbe Feld oder überlappende Bitmasken werden abgewiesen, auch gegen aktive DBC-Signale und den Mux-Selektor. Basiswerte sind Defaults und dürfen durch den jeweiligen Generator ersetzt werden. MVP-Mux-Selektor bleibt statisch je Senderrevision. Ein späterer deterministischer Post-Encode-Hook reserviert vorab seine Schreibmasken und läuft nach Rohpatches, z. B. Rolling Counter vor Prüfsumme. Standardmäßig schreitet sein Zustand bei eindeutiger Treiberannahme fort. Eine andere Schaltbedingung muss das Profil definieren und der Adapter belegen. Die MVP-Architektur reserviert die Stufe. Die Freischaltung erfordert Testvektoren für Eingabebits, Bytereihenfolge, Initialwert und Update-Takt.

## Discovery und ECU-Bridge

DICV3-Discovery beginnt mit einer ausdrücklich ausgewählten Probe-/Target-Kombination. Der Desktop verbindet sich mit einer freigegebenen Bridge-Transportinstanz, prüft Profil und Bridge-Identität und verwendet anschließend `hello/welcome`. Attach soll das laufende Target weder resetten noch anhalten. Die Auswahl der Probe allein aktiviert kein CAN. Bei späteren Targets kann Discovery über ein bekanntes USB-Interface erfolgen.

**Protokollentwurf.** SWD/RTT, spätere USB-/UART-Backends und der Fake tragen dieselben Bridge-Nachrichten. Gemeinsamer Rahmen mit Magic `CANB`, Fassung, Typ, begrenzter Payloadlänge, Sequenz und CRC-32/ISO-HDLC. Transport-Readgrenzen sind unabhängig von Paketgrenzen. Steuerung darf im ersten Prototyp strukturierte UTF-8-Daten nutzen. Für RX v1 sind kompakte Binärbatches erforderlich. Der Vorschlag pro Classical-Record ist 20 Byte LE mit `tick:u32, id:u32, dlc:u8, flags:u8, reserved:u16, data[8]`. Batch-Header führt Kanal, Epoche, erste RX-Sequenz und Anzahl. Ein Batch enthält fortlaufende Sequenzen. Lücken trennen Batches und führen einen separaten Drop-Status. DLC markiert gültige Payloadbytes. Steuer-/Evidenzpuffer sind begrenzt und vom RX-Datenpuffer entkoppelt. Nach `open/opened` benutzen Requests eine `requestId` sowie Sitzungstoken. TX und Status tragen `attemptId` bzw. `runId/slotIndex`. Bei unbekanntem Ausgang unterbleibt automatisches Re-TX.

~~~json
{"type":"hello","requestId":"h1","application":"can-tool","versions":[1],"nonce":"39bd49dc","want":["rxBatch","txResult"]}
~~~

~~~json
{
  "type":"welcome","requestId":"h1","nonce":"39bd49dc","version":1,
  "features":["rxBatch","txResult","deviceSchedule"],"deviceId":"dicv3-example-0042","bootId":"17",
  "hardware":"DICV3","firmware":"bridge-test-1",
  "channels":[
    {"portId":"can0","frameFormats":["classical"],"idFormats":["standard"],
     "rx":true,"tx":true,"listenOnly":false,"busStatus":true,"sharedAccess":"exclusive",
     "nominalBitrateProfiles":[1000000],"configurableBitrates":[],
     "timestamp":{"origin":"mcuRxDrain","tickHz":1000000,"widthBits":32},
     "limits":["tx-requires-arm","qualified-timing-profile-required"],"maxRxBatch":32}
  ]
}
~~~

Timeout für `hello` startweise 500 ms. Ein weiterer Probeversuch mit neuem Nonce, dann Fehler. Die angezeigte Kennung verbindet Geräte-ID, bestätigtes Boardprofil und Boot-/Session-Kennung. Heartbeat und zeitlich begrenzte TX-Lease sperren bei Probe- oder Transportverlust. Ein Debug-Halt kann der Host nur als `TransportStalled` erkennen, sofern kein separates Debuggerereignis vorliegt. Die Firmware prüft Freigabe und Zeitdiskontinuität vor weiteren Übergaben. Während CPU-Halt kann sie selbst keine Leases auswerten. Ein bereits an bxCAN übergebener Frame kann noch übertragen werden. Runtime-Attach, Reset und Reconnect qualifizieren und nach Fault vor neuer Sendefreigabe eine frische Session verlangen.

~~~mermaid
stateDiagram-v2
    [*] --> Kandidat
    Kandidat --> Aushandlung: bekannter Transport
    Aushandlung --> Verfuegbar: Kennung und Version passen
    Aushandlung --> Gesperrt: Fehler oder Timeout
    Verfuegbar --> Verbunden: Open und Besitz geprüft
    Verbunden --> Getrennt: Unplug oder Stillstand
    Verbunden --> Verfuegbar: Close
    Getrennt --> Kandidat: Geräteereignis
    Gesperrt --> Kandidat: neue Erkennung
~~~

| Besitzmodell | ECU- und Hostverhalten |
| --- | --- |
| Dedizierte Bridge | Das DICV3-Bridge-Image besitzt bxCAN exklusiv. Display-Applikation, deren periodische Sender und die App-normale GPIO-Steuerung sind im Bridge-Image nicht aktiv. Die Bridge vergibt dem Host eine zeitlich begrenzte TX-Lease. |
| ECU-Tap | ECU behält Controller, Bitrate, Filter und normalen Busmodus. Host kann vom ECU-Treiber beobachtete Frames gepuffert abonnieren. Host-RX-only bedeutet keine Host-Injektion, die ECU kann weiterhin ACK/TX erzeugen. Tap-Überlauf und vorgefilterte Sicht deklarieren. |
| ECU-Parallelbetrieb mit TX | Spätere Option. ECU behält Controller und vergibt explizite Injektions-Lease mit ID-/Ratenregeln, begrenzten Queues, eigener Arbitration und sichtbarer Priorität. MVP-Fake prüft Ablehnung und Besitz, real zuerst Tap. |
| Zeitstempel | Hardware-Tick aus CAN-RX-Event bevorzugt. Andernfalls MCU-ISR/Dispatch-Tick oder Host-Eingang mit deklarierter Qualitätsstufe. Boot-ID, Wrap-Breite, Tickrate und Drop-Deltas gehören zum Vertrag. |

### DICV3-Hosttransport

| Option | Beleg und Konsequenz |
| --- | --- |
| SWD-Laufzeitpfad | Der DICV3-Header führt SWDIO und SWCLK zum STM32F072RB. Erste Wahl ist ein gezielter SWD-Spike mit live les-/schreibbarem RAM und kompakter Batching-Schnittstelle. OpenOCD RTT ist ein Kandidat mit messpflichtiger Probe-/Backend-Unterstützung. Ein lokaler Bridge-Prozess darf nur an Loopback gebunden sein. Lesende Identifikation ohne zufällige RAM-Suche oder Speicherzugriffe auf fremde Targets. Den Regionsvertrag aus dem passenden Bridge-Artefakt/ELF ableiten und vor schreibender Kommunikation die Bridge-Kennung prüfen. |
| Native USB-Anbindung | Die DICV3-PCB-Führung verbindet PA11/PA12 mit dem MCP2562. Dieselben Pins führen die USB-Datenfunktionen des STM32F072. Die bestehende CAN-Führung wird für den Erstnachweis verwendet. USB ist ein möglicher Pfad für ein passend verdrahtetes eigenes Board. |
| UART/VCP | `T_VCP_RX/TX` sind am Debug-Header benannt, im abgelegten PCB haben sie keinen MCU-Endpunkt. Ein USB-UART- oder VCP-Pfad benötigt geprüfte MCU-Pins und eine bestätigte Verdrahtung sowie den Durchsatznachweis. |

Der Fake prüft in Schritt 1 denselben Vertrag ohne echte Geräte. Schritt 2 schaltet ausschließlich das DICV3-Backend auf reale Hardware um. Der PCAN verbleibt im externen Prüfprogramm. Das Board wird nach erfolgreichem Handshake wie der virtuelle Adapter registriert. CAN-Treiber, Hosttransport und Windows-API bleiben unabhängige Schnittstellen. [DICV3-Schaltplan](https://github.com/Riddick-ulous/DICV3/blob/d51454e13d933ebba6de13448f6a87948dbcf0af/ECAD/DIC/DIC.kicad_sch) · [DICV3-PCB](https://github.com/Riddick-ulous/DICV3/blob/d51454e13d933ebba6de13448f6a87948dbcf0af/ECAD/DIC/DIC.kicad_pcb) · [STM32F072-Datenblatt](https://www.st.com/resource/en/datasheet/stm32f072rb.pdf) · [OpenOCD RTT](https://www.openocd.org/doc/html/General-Commands.html#Real-Time-Transfer-_0028RTT_0029)

### Transportprofil und Leistungsgrenze

`channels.getCapabilities` liefert Transporttyp und Profilzustand `simulated`, `unqualified`, `functional` oder `qualified`. Ein qualifiziertes Profil nennt CAN-Modus und Bitrate, DLC-/Frame-Mix, geprüfte RX-Frames/s, optional geprüfte RX-Nutzbytes/s sowie die geprüfte Messdauer. `functional` bezeichnet den bestandenen Niedriglast-Roundtrip. Aus funktionaler Freigabe ergibt sich keine bestimmte Durchsatzgarantie. Buslast ist abhängig vom Profil und bleibt Kontext zur gemessenen Framerate. Status und Events geben FIFO-Overflow, MCU-Ringverlust und Transportlücke getrennt aus. Ein überschrittenes Messprofil erzeugt eine Warnung. Erst ein tatsächlich beobachteter Verlust erzeugt einen Gap-Eintrag. Der Betreiber kann für höhere Last einen schnelleren qualifizierten Link wählen.

### Geräte-Schedule v1

| Nachricht | Mindestvertrag |
| --- | --- |
| `installSchedule` | `scheduleId, revision, channelEpoch, frame, periodUs, latenessBudgetUs, generators`. Firmware prüft ihre Capabilities, RAM-/Timingbudget und Buskonfiguration. Ein unveränderlicher Plan ist erst nach vollständiger Validierung startbar. Kein stilles Zurückfallen auf Host-Scheduling. |
| `startSchedule/renewScheduleLease` | `scheduleId, revision, armedGeneration, leaseDurationMs` und für Renewal die aktive `runId`. Start-Antwort mit `runId, startTick, tickHz, clockDomain`. Eindeutige geplante Folge der Slots auf dem Geräte-Timer. |
| `slotStatus` | Ein Slotstatus mit `runId, slotIndex, scheduledTick, submitTick?, eventTick?, status`. Zustände enthalten `controllerAccepted, transmitted, expired, skippedPending, canceled, outcomeUnknown`. Eventverluste über eigene Sequenz/Gaps kennzeichnen. Externe Busmessung bleibt die Freigabegrundlage. |
| `stopSchedule` | Sperrt neue Slots und meldet Abschluss oder ausstehenden Controller-Frame. Bei Lease-Ende, Bus-off oder Transportfehler neue Übergaben sperren. Nach Neuverbindung neuer Lauf erst nach expliziter Armierung. |

Der Startumfang des Geräte-Schedulers umfasst vorab geladene Rohframes und ein optionales Slot-/Zählerfeld. Für dynamische DBC-Stimuli kompiliert der Host die passenden Payload-Masken in einen von der Firmware unterstützten Plan. Firmware bietet weitere Generatoren explizit über Capabilities an. Der Zählertyp `accepted` schaltet beim Host bei `driverAccepted`, beim Geräteplan bei `controllerAccepted`. Der Slotindex folgt in beiden Fällen dem Solltakt und eignet sich als unabhängiges Testmerkmal für ausgelassene Slots.

## STM32-Zielprofil und Deployment

| Profilteil | Daten und Prüfung |
| --- | --- |
| Target und Template | `profileVersion, templateId, templateVersion, mcuPart, package, boardRevision`. Nur unterstützte Kombinationen aus Targetkatalog. Startup, Linkergrenzen und STM32Cube/HAL-Version leitet das Template ab. Projektdateien und Toolchain-Versionen werden im Build-Manifest festgehalten. |
| Takt und CAN | `clockSource, hseMode, hseHz, canControllerKind, canInstance, rxPin, txPin, bitTiming`. DICV3: STM32F072RB/LQFP64, HSE 16 MHz, APB1 48 MHz, bxCAN auf PA11/PA12, Prescaler 4, BS1 6, BS2 5, SJW 1. FD-Parameter gehören nur zu einem späteren FDCAN-fähigen Profil. |
| Board und Transport | DICV3: SWD-Probe und qualifizierter Runtime-Pfad, Flash getrennt von laufender Bridge-Session. MCU-Linkerprofil, vorhandene Pinbelegung, MCP2562 und tatsächliche Bestückung prüfen. Konflikte, unbekannter Board-/Probe-Abgleich oder ungeklärte GPIO-Ruhestellung blockieren die Flash-Freigabe. |
| Build-Nachweis | Manifest enthält Profilhash, Template-/FW-/Protokollversion, Toolchain-Version, Flashbereich und Artefakthash. Flashjob referenziert genau diesen Build und das ausgewählte Ziel. |

Vorgeschlagene Zustände: `draft → validated → built → targetVerified → awaitingFlashApproval → flashing → verified → rediscovered`. Vor dem Flashen Probe und Target zuordnen, tatsächliche Chip-/Flashdaten soweit lesbar mit Profil und Artefakt vergleichen. Identische Chip-ID reicht bei mehreren Boards allein nicht aus. GUI zeigt Probe, Boardprofil, zu ersetzenden Flashbereich und Artefakt vor Bestätigung. Ausführung über unterstützte Programmer-CLI mit festen Argumenten, Ausgabe und Rückgabecode protokollieren. Erst erfolgreiche Verify plus neuer Handshake mit erwarteter Profil-/Firmwarekennung ergibt `rediscovered`. Beim bereitgestellten Dongle ergänzt `welcome` dafür `profileHash, firmwareBuildId, templateVersion` und die tatsächlichen CAN-/Schedule-Capabilities. Abbruch und Verify-/Handshake-Fehler ergeben einen diagnostizierbaren Status mit erneutem, explizitem Recovery-Schritt. Kein automatischer Reflash, kein implizites Full-Erase oder Option-Byte-Ändern, kein automatisches Armieren. Die App darf nur freigegebene Dongle-Targets für dieses Template provisionieren.

[STM32CubeMX Pin- und Clock-Konfiguration](https://www.st.com/en/development-tools/stm32cubemx.html) · [STM32CubeProgrammer CLI und Verify, UM2237](https://www.st.com/resource/en/user_manual/dm00403500-stm32cubeprogrammer-software-description-stmicroelectronics.pdf)

## Lokale API v1

Windows Named Pipe in der Benutzer-Sitzung, z. B. `\\.\pipe\CanTool-v1-<sid>`. Eine explizite ACL für den Benutzer, Remote-Zugriff deaktivieren und Instanzzuordnung prüfen. Standard ohne TCP-Port. Named Pipe unterstützt lokale Skripte und bidirektionale Streams. Dokumentierter Python-Client als Komfortschicht nach Architekturfreigabe. JSON UTF-8, u32-LE-Längenpräfix, maximal 1 MiB pro Nachricht. Request/Response mit `id, op, args` bzw. `id, ok, result|error`; Streams mit `topic, cursor, events`. Neue Verbindungen handeln per `hello(version)` Hauptversion ab. Core läuft unabhängig per Benutzerkommando und wird auch ohne GUI über die Pipe bedient. [Microsoft Named Pipe ACL](https://learn.microsoft.com/en-us/windows/win32/ipc/named-pipe-security-and-access-rights)

GUI und Skripte laden die vollständige Senderkonfiguration vor und erhalten beim Start die Lauf-ID. Bei realer Hardware laufen die einzelnen Slots im DICV3, beim virtuellen Adapter auf dessen simuliertem Timer. Streamverbindungen werden von Steuerverbindungen getrennt, sodass unvollständig gelesene Batches Stop-Befehle nicht aufhalten. Rohframes per JSON-Batch für Skripte zunächst auf höchstens 128 Events bzw. 10 ms Sammelzeit begrenzen, je nachdem was zuerst erreicht wird. GUI erhält gebündelte Trace-/Widget-Projektionen. Ein zusätzliches ausgehandeltes Binärformat wird erwogen, wenn die Messung Serialisierung oder Streamdurchsatz als Engpass zeigt. Der Treiberpfad wartet auf keinen IPC-Konsumenten.

| Operation | Semantik |
| --- | --- |
| `channels.list/getCapabilities/open/close/status` | Inventar, Capability-Gründe, Öffnen und Status samt Epoche, tatsächlicher Bitrate, Busstatus, Scheduling-Modus, geprüftem Timingprofil und Freigabe. |
| `channels.arm` | Explizite Freigabe für eine aktuelle Epoche und Generation. Bei Listen-only, Bus-off, Identitätskonflikt oder unbekannter Capability gesperrt. |
| `events.subscribe/unsubscribe`, `frames.read` | Batch-RX, TX-Evidenz, Laufstatus und Lücken. Filter/Signalprojektion möglich. `frames.read(afterSeq,limit)` auf begrenztem Ring. Bei zu altem Cursor `HistoryExpired` mit ältester verfügbarer Sequenz. |
| `dbc.import/bind/list` | Snapshot laden, Diagnostik lesen und Zuordnung per erwarteter Mapping-Revision committen. |
| `tx.send` | Einzel-TX, gemeinsame Validierung für Raw/DBC. Antwort mit Versuch-ID und Aufnahme oder Ablehnung in die Core-Queue. Späterer Treiberstatus per Ereignis oder `tx.get`. |
| `senders.create/get/list/update` | Persistente `senderId`, Version via `expectedRevision`. Vollständig validierte aktive Änderung wird beim nächsten noch ungeplanten Slot atomar wirksam. Zielkanal, Timing, DBC-Revision und Generatorzustand ändernde Felder erfordern Stop und Neustart. Reine Werteänderung mit kompatiblem Generatorzustand erhält Phase und Counter. Eine schnellere als die freigegebene Periode liefert `TimingUnqualified`. Kontrollierte Labortests können sie ausdrücklich als unqualifizierten Modus freigeben. |
| `senders.start/pause/resume/stop/stopAll` | Start verlangt freie `senderId`, Revision, gültige Epoche und Armierungs-Generation, liefert `runId`. Pause/Resume/Stop adressieren `runId`. Stop All gilt für den gesamten Core und entwaffnet TX. Bestehende Läufe laufen bei bloßem Client-Disconnect gemäß gemeinsamem Sitzungsmodell weiter; bei Core-Shutdown geordnet stoppen. |
| Fehler | `InvalidArgument, UnsupportedCapability, CapabilityUnverified, DbcCollision, InvalidLength, Overlap, OutOfRange, StaleRevision, StaleEpoch, NeedsArm, ChannelBusy, QueueFull, TimingUnqualified, DeadlineMissed, BusOff, Disconnected, OutcomeUnknown`. Antwort mit `code,message,details,retryable` und ggf. `vendorStatus`. |
| Wiederholungen | Mutierende TX-/Start-Befehle tragen `clientKey` für kurzzeitig deduplizierte Wiederholung bei Timeouts. Bei gleicher Kennung und gleichem Inhalt vorhandenen Versuch liefern. Wiederverwendung mit anderen Argumenten ablehnen. Nach Eviction oder Core-Neustart Status über alte Versuch-/Lauf-ID prüfen; unbekannten TX-Ausgang nicht automatisch wiederholen. |

### Projektpanel und Prüflauf-API

Das versionierte `CanToolProjectPanel`-Dokument ist ein deklaratives Projektpaket. Referenz ist [`bms-master.panel.json`](https://chatgpt.com/library?file_id=libfile_8322cd7fbe988191ac3f090df1200449&account_id=personal). Der Import validiert `schemaVersion`, `panelId`, `panelRevision`, `bindings`, `profiles`, `sessionBar`, `tabs` und `checkCatalog`. Logische Aliase binden an Kanal, Frameformat und gepinnten DBC-Hash. Signalpfade der Referenzvorlage ohne expliziten Alias erben `defaultChannel` und `defaultDbc`. Widget-IDs ohne eigenes Feld werden für die Layoutauflösung aus Tab und Position innerhalb derselben Panelrevision abgeleitet. Unbekannte Typen, Operatoren und unauflösbare Bindungen erhalten eine Diagnose an der betroffenen Referenz.

Die Vorlage erlaubt `action` mit `op` und `checkId` bzw. `scope`. Der Importer normalisiert dies intern auf registrierte Aktionen. Zulässig sind freigegebene Prüfoperationen sowie registrierte UI-Aktionen. Ausdrucksoperatoren sind typisiert und auf eine freigegebene Menge wie `equals` und `stateIs` begrenzt. Äußerer Programmstart und beliebige Skriptauswertung gehören zu keinem Import-Handler. Ein `planned`-Eintrag bleibt sichtbar und gesperrt.

| Operation | Erweiterung des API-Vertrags |
| --- | --- |
| `panels.validate` / `panels.open` | Paket via `panelDocument` oder pinnen über `panelId`, `panelRevision`, `mode`, `profileId` und Kanal-/DBC-Zuordnung. `validate` liefert Diagnosen pro Referenz und Capability, `open` liefert zusätzlich `panelInstanceId` sowie den aufgelösten Bindungssnapshot. Öffnen bleibt von Armierung und Prüfstart getrennt. |
| `signals.snapshot` / `events.subscribe` | Snapshot pro Signalauswahl mit `snapshotCursor`. Das Abo ab diesem Cursor liefert nachfolgende Signalproben oder expliziten `Gap`. Eine bestehende Projektion des Event-Abos kann `signals.subscribe` als Client-Komfortfunktion abbilden. |
| `checks.list` / `checks.validate` | Prüfeinträge und aufgelöste Sperrgründe, Pflichtsignale, Capabilities, Ressourcen, Fixture, Grenzwerte und Quellen. Der Aufruf bleibt lesend. |
| `checks.start` / `checks.renewLease` | Start erhält `panelInstanceId`, `panelRevision`, `checkId`, Parameter, `clientKey` und für Live die gültige Epoche, Armierung und erforderliche Fixture-Freigabe. Antwort mit `runId`, `state`, `mode` und bei Lease `leaseId`, `expiresMonoNs`. `renewLease` ist an Run-Owner und dessen Sitzung gebunden. |
| `checks.status` / `checks.stop` | Schritt, Status, Frist und Cleanup-Evidenz per `runId`. Stop ist idempotent und aus GUI oder Headless verfügbar. Dashboard-Run-Stop und globales `senders.stopAll` haben eigene Ereignisse. |
| `checks.respond` / `checks.result` | Bedienerantwort trägt `runId`, `promptId`, `expectedStepRevision`, Wert, `evidenceRef` und `clientKey`. Überholte Antworten schlagen fehl. `result` liefert `PASS/FAIL/ABORTED/NOT_RUN`, Run-Snapshot, Soll/Ist, zur Phase passende Quellen und Raw-Frame-/Evidenzreferenzen. |
| `checks.events` / `fixture.status` | `checks.events` ist ein Topic von `events.subscribe` für Run-/Schrittwechsel, Prompts, Messbelege und Abschluss. `fixture.status` liefert Identität, separate Freigabe und Quellenstatus, sofern registriert. |

**Signale.** Jedes Sample enthält `sessionId`, `channelKey`, `channelEpoch`, `rxSeq`, `dbcHash`, Signal-ID, Rohwert, physikalischen Wert, Einheit, Choice, Qualitätsstatus, Messzeit und Zeitdomäne. `rxSeq` referenziert die Core-Frame-Sequenz für Trace, Plot und Beleg. Treiberzähler und Samplecounter des BMS bleiben eigene Felder. Status wie `FRESH`, `STALE`, `INVALID`, `UNBOUND`, `UNSUPPORTED` und `GAP` sind von booleschem `false` bzw. numerischer Null getrennt. Runner-Schritte verwenden frische, kohärente Samples mit `rxSeq > startCursor` in der erwarteten Epoche. Eine vom Lauf benötigte Datenlücke, ein DBC-Wechsel oder ein Reset führt zum dokumentierten Abbruch. Mehrteilige Samples wie Zellseiten folgen den Kohärenzregeln in [06](06-bms-master-panel-vertrag.md#3-bms-datenvertrag).

**Betriebsarten.** `live` verwendet den gebundenen Adapter und ein validiertes autorisiertes Profil. `replay` bleibt eine lesende Quelle, der Runner bietet dort keine schreibenden Aktionen an. `demo` hat eine eigene isolierte Session mit virtuellem BMS und virtuellen Messquellen. Ein ausgewähltes BMS-Prüfprofil kann dort zu Testzwecken simuliert werden. Der Core routet jeden Demo-Stimulus ausschließlich an den Simulator und markiert alle Messwerte und Ergebnisse als simuliert. Ein realer Classical-DICV3 erfüllt die CAN-FD-/BRS-Bindung des BMS-Live-Profils nicht.

**Gemeinsamer Servicepfad.** Für einen realen Prüflauf sperrt der Core konkurrierendes generisches TX auf dessen reservierten Service-Ressourcen. Der Broker serialisiert zyklische und einzelne Aufträge. Jeder Auftrag erhält seine Alive- und separate Transaktionssequenz aus demselben Zustandsautomaten. Eindeutige Backend-Annahme bestätigt den Zählerfortschritt. Die Zuordnung umfasst Kanalepoche, `attemptId`, erwarteten Servicebefehl, Transaktionssequenz und Antwortcursor. Eine Antwort muss in dieser Epoche matchen und nach dem Cursor liegen. Bei unklarer Zustellung endet die Transaktion mit expliziter Evidenz und ohne blinde Wiederholung. Run-Stop, Ablauf der Lease und Stop All haben eine definierte Reihenfolge aus [06](06-bms-master-panel-vertrag.md#generatoren-session-und-stop). Für reale BMS-Prüfungen wird die benötigte Antwort-, Timing- und Messsemantik pro Firmwareprofil bestätigt.

### API-Beispiele

Die folgenden Payloads sind Vertragsbeispiele. `bench:can0`, `e7` und `g3` bezeichnen einen geöffneten und armierten Beispielkanal. `db-example-r1` steht für eine zuvor importierte DBC-Revision.

**Simulierter BMS-Prüflauf**

~~~json
{"id":"p1","op":"panels.open","args":{"panelId":"ekart.ress-packcontroller.bms-master","panelRevision":1,"mode":"demo","profileId":"PCB_LV"}}
{"id":"p1","ok":true,"result":{"panelInstanceId":"p8","panelRevision":1,"mode":"demo","diagnostics":[]}}
{"id":"p2","op":"checks.start","args":{"panelInstanceId":"p8","panelRevision":1,"checkId":"baseline.lv","parameters":{},"clientKey":"demo-baseline-01"}}
{"id":"p2","ok":true,"result":{"runId":"b17","state":"preflight","mode":"demo"}}
~~~

Im Beispiel registriert der Core den BMS-Simulator und dessen Referenzbindungen vorab. GUI und Headless-Client senden dieselben Aufträge.

**Einzelner Rohframe**

~~~json
{"id":"r1","op":"tx.send","args":{"channelKey":"bench:can0","channelEpoch":"e7","armedGeneration":"g3","clientKey":"raw-01","frame":{"id":291,"idFormat":"standard","frameFormat":"classical","dlc":3,"dataHex":"01 02 FF"}}}
{"id":"r1","ok":true,"result":{"attemptId":"a41","status":"queued"}}
~~~

**DBC-Sinus als laufender Sender**

~~~json
{"id":"r2","op":"senders.create","args":{"channelKey":"bench:can0","periodMs":20,"frame":{"dbcRevision":"db-example-r1","message":"BenchStimulus","signals":{"Trim":0}},"generators":[{"target":{"signal":"Demand"},"type":"sine","offset":25,"amplitude":10,"frequencyHz":0.5,"phaseCycles":0}]}}
{"id":"r2","ok":true,"result":{"senderId":"s17","revision":1}}
{"id":"r3","op":"senders.start","args":{"senderId":"s17","expectedRevision":1,"channelEpoch":"e7","armedGeneration":"g3","clientKey":"start-17"}}
{"id":"r3","ok":true,"result":{"runId":"run42","state":"running","configRevision":1}}
~~~

In der Beispieldatei ist `Demand` in Prozent und `Trim` dimensionslos. Der erste Slot verlangt 25 %, bei aktiver Zeit 0,5 s verlangt der Sinus 35 %. Anzeige und Stream identifizieren ihn als `run42`.

**Rohbyte-Zähler**

~~~json
{"id":"r4","op":"senders.create","args":{"channelKey":"bench:can0","periodMs":20,"frame":{"id":801,"idFormat":"standard","frameFormat":"classical","dlc":3,"dataHex":"A5 00 5A"},"generators":[{"target":{"startBit":8,"bitLength":8,"order":"lsb0Linear","signed":false},"type":"counter","initial":254,"step":1,"min":0,"max":255,"tick":"accepted","overflow":"wrap"}]}}
~~~

Start wie oben. Empfangene Folge bei erfolgreichen Writes: `A5 FE 5A`, `A5 FF 5A`, `A5 00 5A`. Wird der zweite Versuch eindeutig abgelehnt, verwendet der nächste reguläre Slot wieder FF. Für die Zeitvariante `"tick":"time","tickMs":100` schaltet der Zähler alle 100 ms aktiver Zeit.

~~~json
{"id":"r5","ok":false,"error":{"code":"StaleEpoch","message":"Kanal hat sich neu verbunden","details":{"expected":"e7","current":"e8"},"retryable":false}}
~~~
