# 01 · Anforderungen

Entwurf zur Architekturfreigabe · 30. November 2026  
[Architektur](02-architektur.md) · [Schnittstellen](03-schnittstellen.md) · [Oberfläche](04-oberflaeche.md) · [Validierung und Roadmap](05-validierung-und-roadmap.md)

## Ziel und Nutzerabläufe

Ein eigenständiges Windows-Werkzeug für Entwicklung, Prüfstand und Inbetriebnahme eigener Steuergeräte. Die erste Anwendung entsteht mit virtuellem DICV3. Der DICV3 ist der erste reale Adapter und läuft zum Start mit Classical CAN. Der bestehende TX-/RX-Pfad wurde laut Nutzer gegen Vector-Hardware geprüft. Beim ersten Hardwaretest dient der PCAN als externer Buspartner.

| Ablauf | Ergebnis |
| --- | --- |
| Steuergerät anschließen, Kanal und Bitrate auswählen, DBC zuweisen | CAN-Verkehr erscheint als Rohtrace und als dekodierte Signale. Unbekannte IDs und Dekodierfehler bleiben sichtbar. |
| Auffälligen Frame auswählen und Signal oder Rohfeld ins Layout ziehen | Der Zeitplot zeigt den Verlauf, die Einzelwertanzeige den Zeitbezug des ausgewählten Werts. Messspitzen bleiben in Übersichten sichtbar. |
| Rohframe oder DBC-Nachricht definieren, Vorschau prüfen, einmalig oder zyklisch senden | Der Sender zeigt den vorbereiteten Payload, den Treiberstatus und die beobachtbare Evidenz für eine Übertragung. |
| Einen Stimulus per Skript laden, starten, in der GUI beobachten und stoppen | GUI und Skript sehen dieselbe Lauf-ID, Konfigurationsrevision und denselben Zustand. Der Core ist ohne GUI startbar. |
| Adapter abziehen oder Bus-off auslösen, Ursache beseitigen und erneut verbinden | Die Sitzung zeigt den Fehler und Datenlücken. Der Benutzer gibt Sendeläufe bewusst erneut frei. |
| Layout wieder öffnen oder Messung zu einem Fehler weitergeben | Gespeicherte Quellen sind eindeutig. Aufzeichnung und Offline-Auswertung folgen als eigener Meilenstein. |
| BMS-Master-Panel öffnen, Zustände prüfen und geführten Test starten | Zustandsleuchten, Werte, Kurven und Prüfschritte verwenden dieselbe Signalquelle. Ein Button oder Headless-Client startet dieselbe registrierte Aktion und erhält Ergebnis und Messbelege. |

## Bestätigte Nutzeranforderungen

**Muss** und **Soll** bezeichnen die vorgeschlagene Lieferpriorität innerhalb des angeforderten Funktionsumfangs. Prüfbedingungen und Test-IDs stehen in [05](05-validierung-und-roadmap.md). Der Auftrag in diesem Schritt umfasst die fünf Dokumente.

| ID | Priorität | Anforderung und Akzeptanzkriterium |
| --- | --- | --- |
| REQ-01 | Muss | Erst virtuellen DICV3, im Hardware-Schritt den realen DICV3 entdecken. Einen Classical-CAN-Kanal mit freigegebenem Bitratenprofil verbinden und Fähigkeiten anzeigen. Der externe PCAN-Prüfpartner wird unabhängig von der CAN-View-Anwendung bedient. |
| REQ-02 | Muss | Chronologische Trace mit Zeit, Δ, Kanal, Richtung, Standard-/Extended-ID, DLC, Payload und Status. Letztwertansicht mit Anzahl, Zeit und beobachtetem Intervall je Schlüssel. Ein Referenzdatensatz belegt Reihenfolge, Filter, Statistik und Erhalt unveränderter Rohbytes. |
| REQ-03 | Muss | Anzeige anhalten, zurückscrollen und zum Live-Ende springen. Während 10 s Anzeigepause laufen RX, API, Sender und eine gestartete Aufzeichnung weiter. Eine alte, aus dem Ring gefallene Auswahl wird als abgelaufen angezeigt. |
| REQ-04 | Muss | DBC-Import, Revisionen und eindeutige Bindung je Kanal, ID und Format. Kollidierende Definitionen erfordern eine Auswahl. Unbekannte IDs, ungültige DLC und Dekodierfehler behalten sichtbaren Rohpayload und Fehlergrund. |
| REQ-05 | Muss | DBC-Encoding und Decoding bilden Intel/Motorola, signed/unsigned, Faktor/Offset, Einheiten, Wertebeschreibungen, Multiplexing und Grenzfälle ab. Erwartete Bytes und Signalwerte müssen gegen feste, unabhängig hergeleitete Vektoren stimmen. |
| REQ-06 | Muss | Einzel- und zyklisches Senden in Roh- und DBC-Form über GUI und API. Beide erzeugen bei gleicher Konfiguration dieselben Bytes und Fehlercodes. Trace und Status geben Auftrag, Treiberannahme, gegebenenfalls Bestätigung oder Echo und unabhängige Beobachtung gemäß ihrer Evidenz wieder. |
| REQ-07 | Muss | Konstante, Sinus, Rechteck, Rampe sowie Zähler je Treiberannahme oder nach Zeit auf DBC-Signalen und Rohbytes/Bitfeldern. Feste Uhr und Fehlersequenz ergeben reproduzierbare Werte. Überlappungen werden nach einer dokumentierten Regel diagnostiziert. |
| REQ-08 | Muss | Echtzeitnahes 1-ms-TX im lokalen ECU-Scheduler für ein qualifiziertes Classical-Busprofil. Am unabhängigen Beobachter genau ein Frame je Sollslot, in Reihenfolge, ohne Nachholen und ohne Abstand über 2 ms je Sender. Ein fehlender Slot ist auch bei genau 2 ms ein Fehler. Frist-/Queuefehler, Bus-off, Stopp und Transportverlust sichtbar machen. |
| REQ-09 | Muss | Versionierte lokale API mit Fähigkeiten, Frame- und Statusstream, Einzel-TX, Senderkonfiguration, Start, Pause, Änderung und Stop. Eine Sitzung ist per Skript ohne gestartete GUI bedienbar. |
| REQ-10 | Muss | Gemeinsamer Gerätevertrag für Discovery, Zeitstempel, Zustände, RX und TX. Der Trockenlauf prüft über ein virtuelles DICV3-Backend ein deterministisches Gegenüber, Bridge-Handshake, Version, Besitz, Stop, Reset, Reconnect und Rückstau. |
| REQ-11 | Muss | Trace, Inspektor, Signalbrowser, Sender und Widgets im Cluster-Manager-Stil. Aus Trace oder Browser lassen sich DBC-Signale und Rohfelder auf Plot oder Einzelwert legen. Ein gespeichertes Layout lädt Quellen, Achsen und Panels reproduzierbar. |
| REQ-12 | Muss | RX-Verluste und Transportgrenzen sichtbar machen. Der erste Hardware-Roundtrip prüft vollständige RX-/TX-Ereignisse bei geringer Last. 60 % Classical-CAN-Buslast sind ein separates Referenzprofil. SWD wird nur bis zum nachgewiesenen Profil freigegeben. Für höhere Last bzw. CAN FD bei hoher Last einen geeigneten schnelleren Link separat qualifizieren. |
| REQ-13 | Soll | Rohaufzeichnung mit DBC-Zuordnung und Zeiten sowie Offline-Trace, Plot und CSV-Export. Eine wieder geöffnete Aufzeichnung liefert dieselben Rohdaten, Lücken und versionierten Dekodierungen. |
| REQ-14 | Muss/Soll | Muss: eigenes DICV3-Bridge-Image mit Classical-CAN-RX/TX und lokalem Slot-Scheduler. Soll: weitere eigene Targets mit CAN FD/BRS, ECU-Tap im Produktiv-Image, parallele Kanäle und Replay. |
| REQ-15 | Muss, gestuft | Erste Stufe: versioniertes DICV3-Profil aus bestehendem STM32CubeIDE-/HAL-Projekt erstellen, getrenntes Bridge-Image bauen, über SWD bewusst flashen und verifizieren. Danach per Handshake mit erwartetem Profil in der Anwendung erkennen. Konfiguration weiterer MCU-/Pin-/Taktprofile aus der App folgt nach dem ersten Ende-zu-Ende-Nachweis. |
| REQ-16 | Muss | Gekoppelter Zeitcursor zwischen Trace und Plot. Ein Klick auf eine Plotspitze wählt den exakten Ursprungsframe. Die Auswahl eines Trace-Frames setzt den Zeitmarker in allen vergleichbaren gekoppelten Plots. Lücken, abgelaufene Historie, verborgene Treffer und inkompatible Zeitdomänen bleiben sichtbar. |
| REQ-17 | Muss, gestuft | Versionierte Projektpanels importieren und an logische Kanäle und DBCs binden. Werte, Enum-Zustände, Condition Lights, Plots, Fachtabellen und Buttons aus der [BMS-Referenz](06-bms-master-panel-vertrag.md) rendern. Fehlende, alte oder ungültige Daten sichtbar machen. Der Trockenlauf lädt alle acht Ansichten aus der Referenz-JSON. |
| REQ-18 | Muss, gestuft | Prüfaktionen per Button oder Headless-API mit demselben Runner ausführen. Ressourcen, Fristen, neue Signaldaten, korrelierte Antworten, Bedienereingaben, Stop und Belege werden pro Run nachvollziehbar. Im Trockenlauf mindestens einen vollständig simulierten Anwenderlauf samt Abbruch abnehmen. Reale schreibende BMS-Aktionen benötigen passendes Target, Profil und Fixture-Freigabe. |

## Arbeitsannahmen

| ID | Reversible Annahme | Bestätigung |
| --- | --- | --- |
| A-01 | Windows 11 x64 als Referenz. Ein belegter Classical-Kanal, initial 1 Mbit/s laut DICV3-Projekt. STD-Datenframes als integrierter Erstnachweis. Extended, RTR, Listen-only und Error-Details separat im bxCAN-Bridge-Pfad qualifizieren. | Firmwarestand, Board und gemessene Bitrate mit Vector bestätigen. |
| A-02 | DICV3 mit STM32F072RB, HSE 16 MHz, bxCAN auf PA11/PA12. SWD ist am PCB dokumentiert. Laufzeitkommunikation über SWD ist eine zu messende Arbeitshypothese. | Boardrevision, Probe, Live-Speicherzugriff, kein Reset/Halt beim Attach, bidirektionales Budget und Ende-zu-Ende-Verluste prüfen. |
| A-03 | Lokaler Core pro Benutzer. 1-ms-TX mit maximal 2 ms Abstand und vollständiger Slotfolge ist ein eigener Timingnachweis. 60 % Last sind ein Referenzprofil für RX-/Transportqualifikation. | Reale Stimulus-IDs, Arbitrierung, Frames, Hintergrundverkehr und Messprofil festlegen. |
| A-04 | Eigenes DICV3-Bridge-Image besitzt den CAN-Controller exklusiv und lässt normale Display-/ADC-/LED-Anwendung außerhalb des Bridge-Starts. Bestehende Anwendung kann nach dem Versuch wieder geflasht werden. | Normalen Build und dessen Rückweg vor dem ersten Bridge-Flash belegen. |

## Architekturentscheidungen zur Freigabe

| Entscheidung | Vorschlag |
| --- | --- |
| E-01 | C++20-Core für Transport, RX, DBC, TX-Pläne und Messzeit. PySide6 im eigenen GUI-Prozess, Named Pipe für GUI/Skripte. DICV3-Bridge über einen von der Adapterlogik getrennten Gerätetransport. |
| E-02 | Monotoner Geräte-Timer für Sollslots, eindeutige bxCAN-Annahme für den Zähler, abgelaufene Slots nicht nachholen. |
| E-03 | Rohdaten und DBC-Revisionen bleiben nachvollziehbar. Trace und Plot behalten begrenzte Historien. Erfassung, Plots und API-Clients haben jeweils sichtbare Lücken- bzw. Überlastmeldungen. |
| E-04 | Zuerst lauffähige Windows-App mit virtuellem DICV3. Danach Hardware-Roundtrip DICV3 ↔ PCAN mit Programmer am DICV3. PCAN ist externes Prüfmittel. Vector oder vergleichbare unabhängige Hardware bleibt Referenz für Timing. CAN FD folgt auf einem eigenen qualifizierten Target. |
| E-05 | Projektpanel als deklaratives Paket. C++-Core besitzt Signalqualität, Action-Registry, Prüfstatus und Ressourcen. PySide6 und Headless-Clients verwenden dieselbe Named-Pipe-API. DICV3 bleibt das erste reale Classical-Target, ein isoliertes BMS-Simulationsprofil ist die Referenz für Panel und Prüfläufe. |

## MVP und offene Fragen

Der virtuelle RX-/TX-Roundtrip bleibt der erste lauffähige Stand. Im weiteren M1 folgt die BMS-Panel-Simulation nach REQ-17/18 als zweiter Abnahmefall. Der DICV3-Hardware-Roundtrip in M2 bleibt Classical CAN. Reale BMS-Freigabe folgt auf einem passenden CAN-FD-Target und mit bestätigtem BMS-/Fixture-Profil. Der Funktionsumfang und die Prüfprogramme stehen im [BMS-Master-Panel-Vertrag](06-bms-master-panel-vertrag.md).

Die PC-seitige Implementierung beginnt nach Freigabe dieser Dokumentation und nutzt zunächst Fake, virtuelle Gegenseite und DBC-/Rohfixtures. DICV3-Board, Firmwarestand, Probe und PCAN-Buspartner werden vor dem zweiten Schritt abgeglichen. Der erste HIL-Nachweis zeigt beide Richtungen im Tool mit korrekter Herkunft: RX vom PCAN und lokales TX mit Controller-Evidenz, das die PCAN-Gegenseite tatsächlich empfängt. [Ablauf und Abnahmepunkte](05-validierung-und-roadmap.md#dicv3-hardwareabnahme)
