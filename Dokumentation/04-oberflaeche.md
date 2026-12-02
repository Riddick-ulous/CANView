# 04 · Arbeitsoberfläche und Stil

Entwurf · [Anforderungen](01-anforderungen.md) · [Architektur](02-architektur.md) · [Schnittstellen](03-schnittstellen.md) · [Validierung](05-validierung-und-roadmap.md)

## Startanordnung

Ein Werkzeugfenster mit durchgehendem Verbindungs- und Sendestatus. Die Trace ist der Einstieg beim ersten Öffnen. Layoutvorschlag für 1920 × 1080 bei 100 % Skalierung, mit Splittern und einklappbaren Docks für kleinere Fenster.

| Lage | Bereich | Inhalt und Aktion |
| --- | --- | --- |
| Oben, fest | Sitzungsleiste | Projekt, Adapter/Kanal, Busprofil und Bitrate, Modus, Verbinden/Trennen, DBC-Bindung. Listen-only und unbekannte Capabilities direkt kennzeichnen. „STM32-Dongle bereitstellen“ als Projektaktion. |
| Direkt darunter | Statuszeile | Busstatus, RX-Rate und Verluste, Aufnahme ab M3, Live-Follow, Anzahl aktiver Sender. Gut sichtbarer, immer erreichbarer **Stop All** mit ausstehendem bzw. bestätigtem Status. |
| Links, ca. 240 px | Signalbrowser | Kanal → DBC-Revision → Nachricht → Signal. Suche nach Name, ID, Einheit. Separater Einstieg für beobachtete Roh-IDs, einzelne Bytes und benutzerdefinierte Bitfelder. |
| Mitte, primär | Trace | Tabs „Chronologisch“ und „Letzter Frame“. Filterleiste, virtuelle Tabelle, Sprung ans Live-Ende. Trace bleibt groß genug für Zeit, ID, DLC und Payload. |
| Rechts, ca. 320 px | Frame-/Signalinspektor | Header mit Zeitstempelherkunft, Kanal, Format, Status und DBC-Revision. Rohbytes, Bitzuordnung und Signaltabelle mit Name, Wert, Einheit, Choice und Qualität. Bei schmalem Dock übereinander. |
| Unten, teilbar | Analysefläche und Sender | Leerer Plotbereich mit Aktion „Signal hinzufügen“, bei erstem Drop automatisch Plot. Rechter Tab „Sender“ mit Entwürfen, Vorschau, aktiven Läufen und Problemen. Beide Bereiche lassen sich nebeneinander oder als Tabs anordnen. |

Leiste und Stop-Zustand bleiben sichtbar, auch wenn Analyse und Sender abgedockt sind. Keine Anzeigevorgabe aktiviert eine physische TX-Freigabe. Tastaturzugang zu Kanalwahl, Suche, Inspektor, Live-Ende und Sender. Zoom-/Pan-Hilfe im Plotkontextmenü.

## Aus dem Cluster Manager übernommene Regeln

Lokale Quellen sind `E:/Privat/Git/ClusterManager/cluster_manager/gui.py` (u. a. Style ab Z. 27, Live-Option Z. 127) und `cluster_manager/visuals.py` (Statusfarben ab Z. 16, `TrendChart` ab Z. 92, 33-ms-Timer Z. 109). Analoge Navigation, Zustandslesbarkeit, Tabellen und kleine Charts prägen das eigene Layout.

| Beobachtung | Regel fürs CAN-Werkzeug |
| --- | --- |
| Kompaktes Segoe UI, helles Schriftbild auf dunkelblauer Fläche | Segoe UI als Systemfont, Fensterfarbe `#101824`, Haupttext `#e8eff9`, Felder `#182537`, feine Trennlinien um `#334159`. Zahlen gut ausrichten, Hexbytes in einer Windows-Monospace-Schrift. Schrift-/Zeilenhöhe gemäß DPI, Statusetiketten in lesbarer Größe. |
| Dunkle Tabs mit schmalem blauem Fokusakzent | Aktiver Tab mit `#56b9ff`-Akzent. Deutliche Tastaturfokusmarkierung und hervorgehobene Auswahl, Rohwerte bleiben kopierbar. |
| Status- und Metrikkacheln mit kleinen Akzentflächen | Kleine Statusfelder mit Text und Icon. Blau aktiv, grün online, gelb Warnung, rot Fehler/Bus-off, grau unbekannt/veraltet. Zustände zusätzlich mit Klartext unterscheiden. Plotserien können Blau, Violett und Türkis verwenden, mit Legenden und Strichvarianten. |
| TrendChart mit Timer nur bei sichtbarer Bewegung und Achsenkontextmenü | Ruhiger Plot mit dezentem Gitter, editierbaren Y-Grenzen, optionaler Referenzlinie und Stop der Animation bei unsichtbarem Panel. X-Position jedes Punkts folgt seiner Messzeit. Die Animation bewegt nur das sichtbare Zeitfenster. |

## Ablauf in der Trace

- **Verbinden.** Im Trockenlauf „DICV3 (virtuell)“ wählen. Im Hardwaretest „DICV3 · CAN 0 · Classical · 1 Mbit/s“ mit tatsächlichem Probe-/Transportstatus. Simulation, Funktionsabnahme und qualifiziertes Durchsatzprofil sichtbar unterscheiden. Einen Überschritt des geprüften Profils als Warnung melden. Nachgewiesene Lücken erhalten separate Marker.
- **Filtern.** Kanal, Richtung, ID oder Maske, Standard/Extended, Classical/FD, Frameart, DBC-Name, Decode- und Busstatus sowie optional Bytewert und -maske. Filter wirken standardmäßig nur in der Ansicht. Ein ungültiger Ausdruck wird inline erklärt und die letzte gültige Ansicht bleibt aktiv.
- **Chronologisch.** Spalten `Zeit`, `Δ`, `Kanal`, `Richtung`, `ID/Format`, `DLC`, `Bytes`, `Status`. Monotone Zeitbasis/Zeitdomäne im Spaltenkopf oder Tooltip sowie optional UTC. TX-Zeilen zeigen Auftrag/Treiberstatus, mit Evidenzdetails im Inspektor. Status und Lücken können auch bei Datenfiltern erkennbar bleiben.
- **Letzter Frame.** Pro Schlüssel aus [03](03-schnittstellen.md#kanonische-datensätze) letzter Payload, Zahl seit Epoch-Beginn und Zeit. Angewählte Zyklusdarstellung: letztes gültiges Intervall sowie optional Median der letzten 16 positiven, lückenfreien Intervalle. Beispiel „RX · 200 Frames · zuletzt 10,004 s · 20,0 ms“. Solange Vergleichsdaten fehlen, erscheint „—“. RX-Echo- und TX-Zähler bleiben wie im Schnittstellenvertrag definiert.
- **Inspektion.** Zeile wählen und per stabiler Sequenz fixieren. Rohbytes und dekodierte Felder zusammen anzeigen, über den Signalhover zu den zugehörigen Bits. Unbekannte IDs, kollidierende DBCs, ungültige DLC und inaktive Mux-Zweige bekommen eindeutige Zustände. Alte DBC-Revision im Inspektor anbieten, Bindungen nur im Projekteditor ändern.
- **Historie.** Live-Follow folgt beim ersten Verbinden dem Ende. Manuelles Scrollen vom Ende schaltet diese Ansicht auf „Historie“ und hält den Sichtanker. Anzeige-Pause hält ihren sichtbaren Snapshot inkl. Letztwertansicht. Erfassung, Sender, API und aktive Aufzeichnung laufen weiter. „Zu Live“ löst Freeze und springt ans aktuelle Ende. Abgelaufene Auswahl bzw. Seiten nach Ring-Verdrängung mit Zeitbereich und Hinweis anzeigen.

## Plot und Einzelwert

1. Ein dekodiertes Signal aus Inspektor/Browser ziehen. Beim Drop einer ganzen Nachricht öffnet sich die Auswahlliste der Signale. Aus der Trace kann ein Rohbyte oder ein Bitfeld mit Startbit, Länge, Bitreihenfolge und Signedness gewählt werden. Tastatur-/Menüaktion „Zu Widget hinzufügen“ bietet dieselben Optionen.
2. Auf Leerfläche „Zeitplot“ oder „Einzelwert“ wählen. Drop auf Plot ergänzt eine Serie, Drop auf Einzelwert ersetzt nach sichtbarer Bestätigung die Quelle. Mehrere Einheiten erfordern eine beschriftete zweite Achse oder einen separaten Plot. Quelle referenziert Kanal, ID/Format, optional Richtung (Standard RX), Rohfeld oder DBC-Hash/Nachricht/Signal und gegebenenfalls Mux-Zweig.
3. Der Plot bietet Zeitfenster, Cursor mit echtem Zeitstempel, Serie, Einheit, Autoskalierung oder feste Y-Achse, Referenzlinie, Zoom am Mausanker und Pan. Manuelles Zoomen/Pannen wechselt zu „Historie“. „Zu Live“ dockt an die aktuelle Zeit an, die gewählte Fensterbreite bleibt. Keine Verbindungslinie über Drop-Gaps, Mux-Inaktivität oder Reconnect. Diskrete Daten als Stufen, Analogwerte als verbundene Messpunkte. Mux-Lücke und echte Verlustlücke sind unterscheidbar.
4. Der Einzelwert zeigt numerischen Wert, Einheit, optional Choice, Alter und Qualität. Einstellbare Stale-Grenze, z. B. 1 s als Startwert. Bei ungültigem Sample/Disconnect Warnzustand und gegebenenfalls ausdrücklich als zuletzt gültig markierter Wert. Im gemeinsamen Analyse-Freeze zeigt er den zuletzt gültigen Wert bis zum fixierten Zeitanker.
5. Projekt speichert versioniert Layout, Panelgrößen, Widgets, Achsen, Quellen, DBC-Hashes, Senderdefinitionen und statische Kanalbindungen. Temporäre Laufzustände, Freigaben und Messhistorie werden beim Öffnen neu aufgebaut. Fehlende Quellen führen zu einem sichtbaren ungebundenen Widget mit Reparaturaktion. Vorschlag: atomarer Projektsave und separate, explizite Layout-Rücksetzung.

### Gekoppelter Zeitcursor zwischen Trace und Plot

- **Trace → Plot.** Auswahl eines Frames setzt einen festen Marker in allen gekoppelten Plots mit vergleichbarer Messzeit. Das Sample desselben Frames wird hervorgehoben, wenn die Serie es enthält. Andere Serien zeigen ihren Wert am Cursor gemäß der gewählten Darstellungsart und Güte. Ein Cursor außerhalb des Fensters bietet „Zu Cursor“. Manuelles Navigieren löst Live-Follow für die betreffende Ansicht.
- **Plot → Trace.** Klick auf einen Messpunkt oder ein sichtbares Min-/Max-Extrem wählt dessen exakten Rohframe über `sessionId + seq` sowie Kanalepoche. Plot-Decimation behält die Quellreferenzen der dargestellten Extrema. Bei überlagerten Punkten zeigt die Auswahl den Treffer mit Serie und Zeit, weitere Kandidaten bleiben erreichbar. Ein Klick in einen leeren Zeitraum setzt einen Zeitmarker; ein Frame wird nur bei Treffer ausgewählt.
- **Filter und Lücken.** Ein ausgefilterter Frame erhält „Treffer durch Filter verborgen“ mit Aktion zum einmaligen Anzeigen. Abgelaufene Rohhistorie oder unbekannte Zeitabbildung werden angezeigt. Der Cursor springt in diesen Fällen nicht ersatzweise auf einen anderen Frame. Pausierte Ansichten aktualisieren ihre Auswahl innerhalb des fixierten Snapshots. Rückkehr zu Live löst den Navigationsanker. Die Kopplung pro Plot wird mit dem Layout gespeichert.

## Senderablauf

Kanal und Rohmodus/DBC wählen. In der Vorschau erscheinen ID/Format, Periode, effektive physikalische Werte, kodierte Bytes und die pro Generator beschriebenen Bits. Generatoren über Ziele hinzufügen, Startphase und Grenzverhalten anzeigen. GUI markiert Überschneidungen und deaktiviert Start bis ein gültiger Entwurf vorliegt, Core validiert dieselbe Konfiguration erneut. „Einmal senden“, „Armieren“ und „Start“ sind getrennte Aktionen. Aktive Zeilen enthalten Lauf-ID, Zustand, Sollperiode, Geräteplanung, bxCAN-Annahmen, verpasste Slots, Fehler und Zählertyp. 1-ms-Sender zeigen das freigegebene Timingprofil bzw. den Grund für die fehlende Freigabe. „Am Bus beobachtet“ braucht die in [03](03-schnittstellen.md#tx-evidenz-und-echo) definierte Evidenz. Aus Skripten gestartete Läufe lassen sich über dieselben Bedienelemente inspizieren, pausieren und stoppen. Änderungsdialog zeigt wirksame Revision und Aktivierungsgrenze. Nach Reconnect zeigt die Zeile „Erneute Freigabe erforderlich“.

## Projektpanels am Beispiel BMS Master

Im Projektbereich gibt es „Panel importieren“. Der Dialog zeigt Kanal-/DBC-Aliase, vorgesehene Betriebsart und je Widget bzw. Aktion die aufgelöste Bindung. Der Nutzer ordnet `bms-main` einem Kanal und `pack-controller` einer DBC-Revision zu. Demo kann unabhängig vom verbundenen DICV3 mit einem isolierten virtuellen BMS geöffnet werden. Replay und Demo sind in der Sitzungsleiste dauerhaft sichtbar.

| Ansicht | Inhalt und Aktion |
| --- | --- |
| Übersicht | BMS-Zustände, Werte, Trend und Condition Lights mit konfigurierter Polarität. Jede Leuchte zeigt Zustandstext, Messalter und Qualität. `Aus`, `unbekannt`, `stale` und `ungültig` sind eindeutig unterscheidbar. |
| I/O und Schütze / Analog | Auftrag, Serviceantwort, Firmware-Rückmeldung und unabhängige Messquelle in getrennten Spalten. Analogwert, Referenz, Sollband, Zeitplot und Rohframe-Verweis. Buttons rufen registrierte Tests mit sichtbaren Sperrgründen auf. |
| Safety und Faults / TLE-Stack | Fault-Tabelle und Statusleuchten sowie Zell-/NTC-Matrix mit markierten fehlenden Seiten. Die Auswahl eines Werts führt über dieselbe Zeit- und Frame-Referenz zur Trace. |
| Service / Prüfläufe | Servicejournal und Laufansicht mit Schritten, Frist, Bedienerprompts und Ergebnissen. „Prüfung stoppen“ adressiert den aktiven Lauf, „Stop All“ den Core. Auftrag, Abbruch, ausstehende Bestätigung und belegte Messung bleiben getrennt. |
| Signale und Trace | DBC-Signale, Raw/Physical/Enum/Quality und Rohframes. Dekodierte Werte lassen sich in einer Panelkopie als Wert, LED oder Plot binden. |

Der Header zeigt DUT und Boardrevision, Kanal, Bitrate, DBC-Bindung, Datenalter, TX-/Fixture-Status und den aktiven Run. Buttons verwenden dieselbe Aktion wie der Headless-Client. Die GUI zeigt bei gesperrten Aktionen die konkrete fehlende Voraussetzung. Die Referenz für Widgetparameter, Ansichten und Prüfschritte ist der [BMS-Master-Panel-Vertrag](06-bms-master-panel-vertrag.md).

## STM32-Dongle bereitstellen

1. **Target und Board.** Initial das feste DICV3-Boardprofil auswählen. Die Vorschau zeigt STM32F072, HSE, bxCAN-Pins, Classical-Bittiming, Probe und den Laufzeitpfad. Weitere editierbare MCU-/Pin-/Taktprofile folgen nach dem ersten Ende-zu-Ende-Nachweis.
2. **Projekt erzeugen und bauen.** Toolchain und Vorlage anzeigen. Der Job erzeugt ein neues Vorlageprojekt und ein prüfbares Artefakt mit Build-Protokoll. Das Profil lässt sich speichern und für ein weiteres Board öffnen.
3. **Flashen und testen.** Physische Probe und Ziel anzeigen. Die Aktion „Flashen und verifizieren“ zeigt Firmware, Boardprofil und den betroffenen Flashbereich zur Bestätigung. Erfolgreicher Verify allein zeigt „Flash verifiziert“. Nach Neustart und passendem Bridge-Handshake folgt „DICV3 verfügbar“ mit Gerätekennung und Classical-Capabilities. Das Gerät ist in der gemeinsamen Auswahl verfügbar und startet ohne TX-Freigabe. Bei Fehler kann der Nutzer Diagnose oder Protokoll öffnen.

## Renderbudget und Verluste

- Start mit 20 Hz für Trace/Status-Batches und maximal 30 Hz für sichtbare Plots bei Bewegung. Anpassung an gemessene Renderzeit. Zwei aufeinanderfolgende Plot-Frames über 12 ms senken zuerst die Aktualisierung auf 15 Hz und reduzieren Geometrie, bei anhaltender Last auf 10 Hz. Nach 2 s stabil unter Budget stufenweise erholen. Keine ungesehenen Widgets animieren. Qt-Modell liest sichtbare Zeilen aus einem gepufferten Index, filtert in begrenzten Arbeitspaketen und erhält Auswahl per Sequenz.
- Begrenzte Raw-Historie nach [02](02-architektur.md#fristen-puffer-und-stop). Startbudget für geplottete Historien 250.000 Punkte insgesamt innerhalb der Raw-Zeitspanne, mit synchronisierten Lückenmetadaten und separatem Eviction-Zähler. Pixelbasiertes Downsampling für analoge Kurven: je sichtbarer X-Spalte erster, letzter, minimaler und maximaler Punkt in lokaler Zeitreihenfolge. Für diskrete Signale Übergänge/Extrema berücksichtigen und bei nicht darstellbaren Mehrfachwechseln Dichte markieren. Cursor liest bei vorhandener Historie aus präzisen Samples.
- Render- und View-Kürzung bedeutet weniger visuelle Aktualisierungen oder aggregierte Punkte. Ring-Verdrängung ist abgelaufene Historie. Echter RX-Verlust wird an Treiber-/Adapter-Overrun bzw. im unabhängigen Referenzstream belegt. Analyse-, API- und Recorder-Gaps zeigen ihren jeweils eigenen Scope. Im Status sind beispielsweise „Plot 15 Hz“, „API-Lücke 128“ und „Treiber-Overrun · Anzahl unbekannt“ unterscheidbar.
- Unabhängig von der Transportfreigabe verarbeitet der Core alle gelieferten Frames. Die GUI lädt passende Batches und visualisiert bei 30 Hz rund 33 Perioden eines 1-ms-Signals je Bild. Kurze Spitzen bleiben über die Extrema im sichtbaren Fenster auffindbar. Beim Hineinzoomen sind Einzelwerte und ihre ursprünglichen Adapterzeitstempel innerhalb der Historie zugänglich.
