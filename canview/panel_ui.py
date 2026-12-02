"""Declarative BMS panel renderer backed by the isolated Core demo."""
import json

from PySide6.QtCore import Qt, QTimer
from PySide6.QtWidgets import (
    QFrame, QGridLayout, QHBoxLayout, QLabel, QMessageBox, QPushButton, QScrollArea,
    QTabWidget, QTableWidget, QTableWidgetItem, QVBoxLayout, QWidget,
)

from .client import panel_demo, start_check
from .plot import Plot, frame_ref
from .trace import TraceModel, table_view

QUALITY = {"UNBOUND": "Unbekannt", "INVALID": "Ungültig", "STALE": "Veraltet",
           "GAP": "Datenlücke", "INCOHERENT": "Inkohärente Seiten"}
ACCENT = {"FRESH": "#21d99a", "UNBOUND": "#8f9eb7", "STALE": "#ffbd59",
          "GAP": "#ffbd59", "INVALID": "#ff6673"}


def sample_text(sample):
    state = sample.get("quality", "UNBOUND")
    if state != "FRESH":
        return QUALITY.get(state, state)
    if sample.get("choice"):
        return sample["choice"]
    value = sample.get("value")
    if value == 0 and not sample.get("unit"):
        return "Aus (0)"
    if isinstance(value, (int, float)):
        return f"{value:.5g} {sample.get('unit', '')}".strip()
    return str(value)


def table(headers):
    item = QTableWidget(0, len(headers))
    item.setHorizontalHeaderLabels(headers)
    item.setAlternatingRowColors(True)
    item.verticalHeader().hide()
    item.verticalHeader().setDefaultSectionSize(24)
    item.horizontalHeader().setStretchLastSection(True)
    item.setMinimumHeight(115)
    item.setEditTriggers(QTableWidget.EditTrigger.NoEditTriggers)
    return item


def fill(widget, rows):
    widget.setUpdatesEnabled(False)
    widget.setRowCount(len(rows))
    for row, values in enumerate(rows):
        for col, value in enumerate(values):
            item = widget.item(row, col)
            if item is None:
                item = QTableWidgetItem()
                widget.setItem(row, col, item)
            text = str(value)
            if item.text() != text:
                item.setText(text)
    widget.setUpdatesEnabled(True)


class BmsPanel(QWidget):
    def __init__(self, document, submit, notify, stop_all, *, auto_prompt=False):
        super().__init__()
        self.doc = document
        self.submit = submit
        self.notify = notify
        self.auto_prompt = auto_prompt
        self.instance = None
        self.record = None
        self.signal_names = set()
        self.active_run = ""
        self.last_snapshot = None
        self.fetching = False
        self.tables = []
        self.plots = []
        self.buttons = {}
        self.policies = {}
        self.journal = []
        self.timeline = []
        self.results = {}
        self.latest_service = {}
        self.selection = None
        self.marker_stamp = None
        self.trace_model = TraceModel()
        self.trace = table_view(self.trace_model)
        self.trace.selectionModel().currentRowChanged.connect(self.trace_selected)
        self.title = QLabel("BMS-Master · isolierte Demo")
        self.title.setObjectName("PanelTitle")
        self.subtitle = QLabel("Virtuelles Fixture · PCB_LV")
        self.subtitle.setWordWrap(True)
        self.launch = QPushButton("Demo öffnen")
        self.launch.clicked.connect(self.open_demo)
        self.stop = QPushButton("Prüfung stoppen")
        self.stop.setEnabled(False)
        self.stop.clicked.connect(self.stop_run)
        global_stop = QPushButton("Stop All")
        global_stop.setObjectName("Stop")
        global_stop.clicked.connect(stop_all)
        top = QHBoxLayout()
        top.addWidget(self.title)
        top.addWidget(self.subtitle, 1)
        top.addWidget(self.launch)
        top.addWidget(self.stop)
        top.addWidget(global_stop)
        self.tabs = QTabWidget()
        self.tabs.currentChanged.connect(lambda _: self.update_data())
        root = QVBoxLayout(self)
        root.addLayout(top)
        root.addWidget(self.tabs)
        for tab in self.doc["tabs"]:
            self.create_tab(tab)
        self.timer = QTimer(self)
        self.timer.setInterval(250)
        self.timer.timeout.connect(self.request_snapshot)
        self.timer.start()

    def action_button(self, check, title):
        button = QPushButton(title)
        button.setEnabled(False)
        button.setToolTip("BMS-Demo öffnen")
        self.buttons.setdefault(check, []).append(button)
        button.clicked.connect(lambda checked=False, check=check: self.start(check))
        return button

    def create_tab(self, tab):
        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        content = QWidget()
        grid = QGridLayout(content)
        grid.setColumnStretch(0, 1)
        grid.setColumnStretch(1, 1)
        tiles = []
        for config in tab["widgets"]:
            kind = config["type"]
            self.signal_names.update(config.get("signals", ()))
            group = QFrame()
            group.setObjectName("Card")
            v = QVBoxLayout(group)
            title = QLabel(config["title"])
            title.setObjectName("CardTitle")
            v.addWidget(title)
            if kind == "button":
                v.addWidget(self.action_button(config["action"]["checkId"], config["title"]))
            elif kind == "conditionLight":
                value = QLabel("●  Unbekannt")
                v.addWidget(value)
                self.tables.append((tab["id"], kind, config, value))
            elif kind == "plot":
                plot = Plot(config["signals"], config.get("windowSeconds", 15),
                            step=config.get("interpolation") == "step")
                plot.picked.connect(self.jump_trace)
                follow = QPushButton("Zu Live")
                follow.clicked.connect(lambda checked=False, plot=plot: plot.set_follow(True))
                v.addWidget(plot)
                v.addWidget(follow, alignment=Qt.AlignmentFlag.AlignRight)
                self.plots.append(plot)
            elif kind == "trace":
                v.addWidget(self.trace)
            elif kind == "checkList":
                for check in self.doc["checkCatalog"]:
                    v.addWidget(self.action_button(check["id"], check["title"]))
            else:
                headers = {
                    "relayTable": ("Pfad", "Auftrag", "Antwort", "Switch", "Intended", "Actual", "Fixture"),
                    "analogTable": ("Kette", "Wert", "ADC", "Qualität", "Rohframe"),
                    "pagedMatrix": ("Zelle", "Spannung [V]", "Temperatur [°C]", "Sample"),
                    "serviceJournal": ("Versuch", "Befehl", "Alive", "Seq", "Ergebnis"),
                    "runTimeline": ("Lauf", "Prüfung", "Schritt", "Zustand", "Frist [ms]"),
                    "resultTable": ("Lauf", "Ergebnis", "Grund", "Belege"),
                }.get(kind, ("Signal", "Wert", "Roh", "Qualität", "Frame"))
                grid_table = table(headers)
                if kind in ("values", "states", "faultTable", "analogTable", "signalBrowser", "relayTable"):
                    grid_table.cellDoubleClicked.connect(lambda row, col, grid_table=grid_table: self.table_pick(grid_table, row, col))
                v.addWidget(grid_table)
                self.tables.append((tab["id"], kind, config, grid_table))
                if kind == "relayTable":
                    for row in config["rows"]:
                        for key in ("firmwareSwitch", "intended", "actual"):
                            if row.get(key):
                                self.signal_names.add(row[key])
                        v.addWidget(self.action_button(row["action"]["checkId"], row["label"] + " prüfen"))
                if kind == "analogTable":
                    for row in config["rows"]:
                        self.signal_names.update((row["value"], row["raw"]))
            tiles.append((kind, group))
        line, column = 0, 0
        for kind, group in tiles:
            wide = kind in ("plot", "trace", "relayTable", "analogTable", "checkList", "signalBrowser", "pagedMatrix")
            if wide and column:
                column = 0
                line += 1
            grid.addWidget(group, line, column, 1, 2 if wide else 1)
            column += 2 if wide else 1
            if column == 2:
                column = 0
                line += 1
        grid.setRowStretch(line + 1, 1)
        scroll.setWidget(content)
        self.tabs.addTab(scroll, tab["title"])

    def open_demo(self):
        self.launch.setEnabled(False)
        def opened(instance):
            self.instance = instance
            self.launch.setText("Demo aktiv")
            self.fetching = False
            self.request_snapshot()
            self.submit(lambda c: c.call("checks.list", panelInstanceId=instance["panelInstanceId"]), self.apply_policies)
        self.submit(panel_demo, opened, lambda: self.launch.setEnabled(True))

    def apply_policies(self, data):
        self.policies = {row["checkId"]: row for row in data["checks"]}
        self.update_buttons()

    def update_buttons(self):
        for check, buttons in self.buttons.items():
            row = self.policies.get(check, {})
            for button in buttons:
                button.setEnabled(row.get("enabled", False) and not self.active_run)
                button.setText(row.get("title", check) + (" · geplant" if row.get("planned") else ""))
                reasons = {"Planned": "Geplant", "NoDemoHandler": "Für diese Prüfung fehlt ein Demo-Handler",
                           "ProfileMismatch": "Profil ungeeignet"}
                button.setToolTip(reasons.get(row.get("reason"), "Demo-Prüfung starten"))
        self.stop.setEnabled(bool(self.active_run))

    def start(self, check):
        if self.instance:
            self.submit(lambda c: start_check(c, self.instance, check), self.apply_run)

    def stop_run(self):
        run = self.active_run
        if run:
            self.submit(lambda c: c.call("checks.stop", runId=run), self.apply_run)

    def apply_run(self, state):
        self.record = state
        if state["state"] == "finished":
            self.active_run = ""
            self.results[state["runId"]] = state
        else:
            self.active_run = state["runId"]
        self.update_buttons()
        if state["state"] != "waitingOperator" or state["runId"] in getattr(self, "prompted", set()):
            return
        if not hasattr(self, "prompted"):
            self.prompted = set()
        self.prompted.add(state["runId"])
        if self.auto_prompt:
            self.respond(state, True)
            return
        dialog = QMessageBox(QMessageBox.Icon.Question, "LV-Baseline · Demo",
                             state["prompt"]["message"], QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No, self)
        dialog.finished.connect(lambda choice: self.respond(state, choice == QMessageBox.StandardButton.Yes.value))
        dialog.open()
        self.prompt_dialog = dialog

    def respond(self, state, accepted):
        self.submit(lambda c: c.call("checks.respond", runId=state["runId"], promptId=state["prompt"]["promptId"],
                                     expectedStepRevision=state["stepRevision"], value=accepted, evidenceRef="desktop-demo",
                                     clientKey=f"desktop-{state['runId']}"), self.apply_run)

    def request_snapshot(self):
        if self.instance is None or self.fetching:
            return
        self.fetching = True
        instance = self.instance["panelInstanceId"]
        self.submit(lambda c: c.call("signals.snapshot", panelInstanceId=instance, signals=sorted(self.signal_names)),
                    self.snapshot, lambda: setattr(self, "fetching", False))

    def snapshot(self, snapshot):
        self.fetching = False
        self.last_snapshot = snapshot
        self.active_run = snapshot["activeRun"]
        self.update_buttons()
        self.update_data()

    def update_data(self):
        if not self.last_snapshot:
            return
        data = self.last_snapshot
        sources = {s["signalId"]: s for s in data["samples"]}
        selected_tab = self.doc["tabs"][self.tabs.currentIndex()]["id"]
        clock = int(data["timeNs"])
        latest = max((int(source.get("measurementNs", 0)) for source in sources.values()), default=0)
        self.subtitle.setText(f'DEMO · DUT virtuell · PCB_LV · CAN FD/BRS 1/4 Mbit/s · DBC {self.instance["dbcHash"][:9]} · '
                              f'Datenalter {(clock-latest)/1e6:.0f} ms · '
                              f'Service-TX {"aktiv" if data["fixtureArmed"] else "gesperrt"} · '
                              f'Fixture {"frei" if data["fixtureArmed"] else "gesperrt"} · Lauf {self.active_run or "—"}')

        def items(names):
            result = []
            for name in names:
                sample = sources.get(name, {})
                result.append((name, sample_text(sample), sample.get("raw", "—"),
                               QUALITY.get(sample.get("quality"), "Aktuell"), sample.get("rxSeq", "—")))
            return result
        for tab, kind, config, widget in self.tables:
            if tab != selected_tab:
                continue
            if kind == "conditionLight":
                key = config["signals"][0]
                sample = sources.get(key, {})
                quality = sample.get("quality", "UNBOUND")
                color = ACCENT.get(quality, "#8f9eb7")
                text = sample_text(sample)
                if quality == "FRESH":
                    status = config["onMatch"] if sample.get("value") == config["equals"] else config["otherwise"]
                    color = {"fault": "#ff6673", "good": "#21d99a"}.get(status, "#ffbd59")
                    text = f'{text} · {"OK" if status == "good" else "Fehler"} · {(clock-int(sample["measurementNs"]))/1e6:.0f} ms'
                widget.setText("●  " + text)
                widget.setStyleSheet(f"color:{color};font-weight:600;")
            elif kind == "relayTable":
                rows = []
                widget.refs = []
                for row in config["rows"]:
                    actual = sources.get(row.get("actual"), {})
                    evidence = self.latest_service.get(row["id"], {})
                    widget.refs.append(actual.get("rxSeq"))
                    rows.append((row["label"], evidence.get("mask", "—"), evidence.get("status", "—"),
                                 sample_text(sources.get(row.get("firmwareSwitch"), {})),
                                 sample_text(sources.get(row.get("intended"), {})), sample_text(actual),
                                 "Demo" if row["id"] == "air_n" else "Unbekannt"))
                fill(widget, rows)
            elif kind == "analogTable":
                rows = []
                widget.refs = []
                for row in config["rows"]:
                    s = sources.get(row["value"], {})
                    widget.refs.append(s.get("rxSeq"))
                    rows.append((row["label"], sample_text(s), sources.get(row["raw"], {}).get("raw", "—"),
                                 QUALITY.get(s.get("quality"), "Aktuell"), s.get("rxSeq", "—")))
                fill(widget, rows)
            elif kind == "pagedMatrix":
                matrix = data["matrix"]
                fill(widget, [(entry["cell"], f'{entry["voltage"]:.3f}', f'{entry["temperature"]:.1f}',
                               entry["sampleCounter"]) for entry in matrix] or
                     [(QUALITY.get(data["matrixQuality"], data["matrixQuality"]), "", "", "")])
            elif kind == "serviceJournal":
                fill(widget, [(x["attemptId"], x["command"], x["alive"], x["sequence"], x["status"]) for x in self.journal[-40:]])
            elif kind == "runTimeline":
                fill(widget, [(r["runId"], r["checkId"], r["step"], r["state"], int(r["deadlineNs"]) // 1_000_000)
                              for r in self.timeline[-30:]])
            elif kind == "resultTable":
                fill(widget, [(r["runId"], r["result"], r["cleanup"].get("reason", ""), len(r["evidence"]))
                              for r in self.results.values()])
            else:
                rows = items(sources if kind == "signalBrowser" else config.get("signals", ()))
                widget.refs = [row[-1] for row in rows]
                fill(widget, rows)

    def table_pick(self, widget, row, _column):
        refs = getattr(widget, "refs", ())
        if self.instance and row < len(refs) and refs[row] and refs[row] != "—":
            self.jump_trace((self.instance["sessionId"], refs[row]))

    def jump_trace(self, ref):
        self.trace_model.update_rows()
        row = self.trace_model.row_for(ref)
        if row is None:
            self.notify("BMS-Rohframe liegt außerhalb der Historie")
            return
        self.tabs.setCurrentIndex(self.tabs.count() - 1)
        self.trace.selectRow(row)
        self.trace.scrollTo(self.trace_model.index(row, 0))

    def trace_selected(self, current, previous):
        if not current.isValid():
            return
        frame = self.trace_model.rows[current.row()]
        if not frame.get("gap"):
            self.selection = frame_ref(frame)
            self.marker_stamp = int(frame["stamp"]["measurementNs"])
            for plot in self.plots:
                plot.select(self.marker_stamp, self.selection)

    def events(self, events, now):
        frames = []
        for event in events:
            kind, data = event["type"], event["data"]
            if kind == "BmsFrame":
                frames.append(data)
            elif kind == "SignalBatch":
                for sample in data["samples"]:
                    ref = sample["sessionId"], sample["rxSeq"]
                    for plot in self.plots:
                        plot.append(sample["signalId"], int(sample["measurementNs"]), sample["value"], ref)
            elif kind == "CheckState":
                self.timeline.append(data)
                self.timeline = self.timeline[-100:]
                if self.instance:
                    if data.get("panelInstanceId") == self.instance["panelInstanceId"]:
                        self.apply_run(data)
                    elif data["state"] == "finished":
                        self.results[data["runId"]] = data
            elif kind == "ServiceEvidence":
                self.journal.append(data)
                self.journal = self.journal[-100:]
                if data["command"] == 8:
                    self.latest_service["air_n"] = data
            elif kind == "Gap" and data.get("channelKey") == "demo:bms-main":
                for plot in self.plots:
                    plot.gap(int(event["timeNs"]))
        self.trace_model.append(frames)
        if self.trace.isVisible():
            self.trace_model.update_rows()
            if self.selection is None:
                self.trace.scrollToBottom()
            else:
                row = self.trace_model.row_for(self.selection)
                if row is not None:
                    self.trace.selectRow(row)
        for plot in self.plots:
            plot.now(now)

    def reset_history(self):
        self.trace_model.history.clear()
        self.trace_model.prior.clear()
        self.trace_model.update_rows(force=True)
        self.selection = None
        self.marker_stamp = None
        self.timeline.clear()
        self.journal.clear()
        self.latest_service.clear()
        self.results.clear()
        self.active_run = ""
        self.update_buttons()
        for plot in self.plots:
            for samples in plot.series.values():
                samples.clear()
            plot.select(None)
