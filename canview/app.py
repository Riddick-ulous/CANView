"""CANView Windows desktop. All adapter and check actions go through v1."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager, suppress
import json
from queue import Empty, Full, Queue
from threading import Event, Thread
from time import monotonic_ns
from uuid import uuid4

from PySide6.QtCore import QByteArray, Qt, QObject, QSettings, QTimer, Signal
from PySide6.QtGui import QFont, QKeySequence, QShortcut
from PySide6.QtWidgets import (
    QApplication, QComboBox, QFileDialog, QFormLayout, QHBoxLayout, QLabel, QLineEdit, QMainWindow,
    QMenu, QPlainTextEdit, QPushButton, QSplitter, QTabWidget, QTreeWidget, QTreeWidgetItem,
    QVBoxLayout, QWidget,
)

from .client import Client, PANEL, ROOT, core, permit
from . import project
from .panel_ui import BmsPanel, fill, table
from .plot import Plot, SECOND, frame_ref
from .trace import TraceModel, parse_filter, stamp, table_view

STYLE = """
QMainWindow, QWidget { background:#101824; color:#e8eff9; font-size:12px; }
QFrame#Card { background:#152133; border:1px solid #334159; border-radius:5px; }
QLabel { background:transparent; }
QLabel#Brand { color:#56b9ff; font-size:21px; font-weight:700; padding-right:13px; }
QLabel#PanelTitle, QLabel#CardTitle { color:#bcd3ec; font-size:13px; font-weight:700; }
QLabel#Muted { color:#9eb0c7; }
QLabel#Status { background:#152336; color:#aabbd1; border:1px solid #334159; border-radius:4px; padding:6px; }
QPushButton, QLineEdit, QComboBox, QPlainTextEdit, QTreeWidget, QTableView, QTableWidget {
    background:#182537; border:1px solid #334159; border-radius:4px; color:#e8eff9;
    selection-background-color:#294b6b; alternate-background-color:#152031;
}
QPushButton { padding:5px 10px; }
QPushButton:hover { border-color:#56b9ff; background:#213752; }
QPushButton:disabled { color:#8392a8; background:#131e2c; border-color:#26364b; }
QPushButton#Stop { background:#43202c; border-color:#a14d62; color:#ffe2e7; font-weight:700; }
QPushButton#Primary { background:#163b54; border-color:#3a7bae; color:#d5eeff; font-weight:600; }
QPushButton:focus, QComboBox:focus, QLineEdit:focus, QTableView:focus { border-color:#56b9ff; }
QLineEdit, QComboBox { padding:5px; }
QHeaderView::section { background:#202f43; color:#b8c8dd; border:0; border-right:1px solid #334159; padding:5px; }
QTableView { gridline-color:#2b3a51; }
QTabBar::tab { background:#152133; color:#b8c8dd; padding:7px 12px; border-bottom:2px solid #26364d; }
QTabBar::tab:selected { background:#1c2b40; color:#f2f7ff; border-bottom:2px solid #56b9ff; }
QTabWidget::pane { border:1px solid #334159; }
QSplitter::handle { background:#334159; }
QScrollArea { border:0; }
"""


def button(text, callback, *, name=None):
    item = QPushButton(text)
    if name:
        item.setObjectName(name)
    item.clicked.connect(callback)
    return item


class Tasks(QObject):
    finished = Signal(object, object, object, object)

    def __init__(self, client, notify):
        super().__init__()
        self.client = client
        self.notify = notify
        self.pool = ThreadPoolExecutor(max_workers=1, thread_name_prefix="canview-control")
        self.finished.connect(self.done)

    def submit(self, func, complete=None, failed=None):
        def work():
            try:
                result = func(self.client)
            except Exception as error:
                self.finished.emit(complete, failed, None, error)
            else:
                self.finished.emit(complete, failed, result, None)
        self.pool.submit(work)

    def done(self, complete, failed, result, error):
        if error is not None:
            self.notify(str(error))
            if failed:
                failed()
        elif complete:
            complete(result)

    def close(self):
        self.pool.shutdown(wait=True, cancel_futures=True)


class MainWindow(QMainWindow):
    def __init__(self, client, *, smoke=False):
        super().__init__()
        self.setWindowTitle("CANView · Simulation")
        self.resize(1450, 900)
        self.setMinimumSize(820, 630)
        self.smoke = smoke
        self.settings = QSettings("CANView", "Desktop")
        self.client = client
        self.tasks = Tasks(client, self.notify)
        self.queue = Queue(maxsize=128)
        self.dropped = Event()
        self.stopping = Event()
        self.state = {}
        self.dbc = {}
        self.filter = None
        self.selection = None
        self.live = True
        self.frozen = False
        self.active_runs = {}
        self.attempts = {}
        self.gaps = 0
        self.clock = 0
        self.project_cursor = 0
        self.rx_total = 0
        self.rate_window = monotonic_ns(), 0
        self.rx_rate = 0.0
        self.source = None
        self.last_sample = None
        self.observed_ids = set()
        self.model = TraceModel()
        self.latest = TraceModel(latest=True)

        self.workspace = QTabWidget()
        self.workspace.addTab(self.make_workspace(), "CAN-Analyse")
        self.bms = BmsPanel(json.loads(PANEL.read_text(encoding="utf-8")), self.tasks.submit,
                            self.notify, self.stop_all, auto_prompt=smoke)
        self.workspace.addTab(self.bms, "BMS-Master · Demo")
        self.workspace.addTab(self.make_deployment(), "Dongle bereitstellen")
        container = QWidget()
        layout = QVBoxLayout(container)
        layout.setContentsMargins(10, 9, 10, 9)
        layout.setSpacing(7)
        layout.addLayout(self.make_top())
        self.session = QLabel()
        self.session.setObjectName("Status")
        layout.addWidget(self.session)
        layout.addWidget(self.workspace, 1)
        self.setCentralWidget(container)
        self.statusBar().showMessage("DICV3-Simulation bereit")
        QShortcut(QKeySequence("Ctrl+L"), self, self.go_live)
        QShortcut(QKeySequence("Ctrl+F"), self, self.filter_box.setFocus)
        QShortcut(QKeySequence("Ctrl+Shift+X"), self, self.stop_all)
        if not smoke:
            geometry = self.settings.value("geometry")
            if geometry:
                self.restoreGeometry(geometry)
            for key, splitter in (("analysis", self.analysis), ("detail", self.detail), ("vertical", self.vertical)):
                value = self.settings.value(key)
                if value:
                    splitter.restoreState(value)

        self.reader = Thread(target=self.read_stream, daemon=True, name="canview-stream")
        self.reader.start()
        self.timer = QTimer(self)
        self.timer.setInterval(50)
        self.timer.timeout.connect(self.consume)
        self.timer.start()
        self.tasks.submit(lambda c: c.call("channels.list"), self.discovered)
        self.tasks.submit(lambda c: c.call("channels.status"), self.apply_state)
        self.tasks.submit(lambda c: c.call("dbc.list"), self.apply_databases)
        if self.smoke:
            self.smoke_stage = 0
            self.smoke_deadline = monotonic_ns() + 10 * SECOND
            self.smoke_timer = QTimer(self)
            self.smoke_timer.setInterval(120)
            self.smoke_timer.timeout.connect(self.smoke_step)
            self.smoke_timer.start()

    def make_top(self):
        layout = QHBoxLayout()
        logo = QLabel("CANView")
        logo.setObjectName("Brand")
        layout.addWidget(logo)
        project_button = QPushButton("Projekt")
        menu = QMenu(project_button)
        menu.addAction("Projekt öffnen …", self.open_project)
        menu.addAction("Projekt speichern …", self.save_project)
        project_button.setMenu(menu)
        layout.addWidget(project_button)
        self.adapters = QComboBox()
        self.adapters.setAccessibleName("Gerät und Kanal")
        layout.addWidget(self.adapters, 1)
        self.connect_button = button("Verbinden", self.toggle_channel, name="Primary")
        self.arm_button = button("TX armieren", self.arm)
        self.arm_button.setEnabled(False)
        self.peer_button = button("Peer · 0x321", self.peer)
        self.peer_button.setEnabled(False)
        self.stop_button = button("Stop All", self.stop_all, name="Stop")
        for item in (self.connect_button, self.arm_button, self.peer_button,
                     button("DBC importieren", self.import_dbc), self.stop_button):
            layout.addWidget(item)
        return layout

    def make_workspace(self):
        self.browser = QTreeWidget()
        self.browser.setHeaderLabel("Signalbrowser")
        self.browser.itemDoubleClicked.connect(self.from_browser)
        self.browser_search = QLineEdit()
        self.browser_search.setPlaceholderText("Nachricht, ID oder Signal")
        self.browser_search.textChanged.connect(self.rebuild_browser)
        self.signal_pane = QWidget()
        source_layout = QVBoxLayout(self.signal_pane)
        source_layout.setContentsMargins(0, 0, 0, 0)
        source_layout.addWidget(self.browser_search)
        source_layout.addWidget(self.browser)

        self.trace_tabs = QTabWidget()
        self.trace = table_view(self.model)
        self.last_trace = table_view(self.latest)
        for label, view in (("Chronologisch", self.trace), ("Letzter Frame", self.last_trace)):
            self.trace_tabs.addTab(view, label)
            view.selectionModel().currentRowChanged.connect(
                lambda current, previous, view=view: self.trace_selected(view, current))
        self.trace.verticalScrollBar().sliderMoved.connect(self.trace_scrubbed)
        self.filter_box = QLineEdit()
        self.filter_box.setPlaceholderText("id=321 dir=rx · Feldeingabe und Enter")
        self.filter_box.returnPressed.connect(self.apply_filter)
        self.freeze_button = button("Anzeige pausieren", self.freeze)
        self.live_button = button("Zu Live", self.go_live, name="Primary")
        bar = QHBoxLayout()
        bar.addWidget(self.filter_box, 1)
        bar.addWidget(self.freeze_button)
        bar.addWidget(self.live_button)
        pane = QWidget()
        trace_layout = QVBoxLayout(pane)
        trace_layout.setContentsMargins(0, 0, 0, 0)
        trace_layout.addLayout(bar)
        trace_layout.addWidget(self.trace_tabs)

        self.inspector_label = QLabel("Frame für die Roh-/Signalinspektion auswählen")
        self.inspector_label.setWordWrap(True)
        self.inspector_label.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        self.inspector = table(("Signal", "Phys.", "Roh", "Einheit", "Choice", "Qualität"))
        self.inspector.cellDoubleClicked.connect(self.from_inspector)
        self.raw_label = QLabel("—")
        self.raw_label.setFont(QFont("Consolas", 11))
        self.raw_label.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        inspector_layout = QVBoxLayout()
        inspector_layout.addWidget(self.inspector_label)
        inspector_layout.addWidget(self.raw_label)
        inspector_layout.addWidget(button("Rohbyte oder Bitfeld plotten", self.raw_plot))
        inspector_layout.addWidget(self.inspector, 1)
        inspector = QWidget()
        inspector.setLayout(inspector_layout)

        self.detail = QSplitter()
        self.detail.addWidget(self.signal_pane)
        self.detail.addWidget(pane)
        self.detail.addWidget(inspector)
        self.detail.setSizes([225, 870, 340])
        self.detail.setStretchFactor(1, 1)

        self.plot = Plot()
        self.plot.picked.connect(self.jump_trace)
        self.plot.follow_changed.connect(lambda _: self.update_status())
        self.value = QLabel("Einzelwert · —")
        plot_bar = QHBoxLayout()
        plot_bar.addWidget(self.value, 1)
        plot_bar.addWidget(button("Zu Cursor", self.plot.go_to_cursor))
        plot_bar.addWidget(button("Zu Live", lambda: self.plot.set_follow(True)))
        plot_layout = QVBoxLayout()
        plot_layout.setContentsMargins(0, 0, 0, 0)
        plot_layout.addLayout(plot_bar)
        plot_layout.addWidget(self.plot, 1)
        chart = QWidget()
        chart.setLayout(plot_layout)
        self.analysis = QSplitter()
        self.analysis.addWidget(chart)
        self.analysis.addWidget(self.make_sender())
        self.analysis.setSizes([820, 530])
        self.analysis.setStretchFactor(0, 1)
        self.vertical = QSplitter(Qt.Orientation.Vertical)
        self.vertical.addWidget(self.detail)
        self.vertical.addWidget(self.analysis)
        self.vertical.setSizes([490, 260])
        return self.vertical

    def make_sender(self):
        self.tx_mode = QComboBox()
        self.tx_mode.addItems(("Rohframe", "DBC-Signale"))
        self.tx_id = QLineEdit("322")
        self.tx_data = QLineEdit("A1 B2 C3")
        self.tx_message = QLineEdit()
        self.tx_message.setPlaceholderText("Nachrichtenname")
        self.tx_signals = QLineEdit("{}")
        self.period = QLineEdit("100")
        self.gens = QPlainTextEdit("[]")
        self.gens.setPlaceholderText("Generatorliste im v1-Format")
        self.gens.setMaximumHeight(58)
        self.run_select = QComboBox()
        self.run_select.setAccessibleName("Virtueller Senderlauf")
        self.tx_send_button = button("Einmal senden", self.send_once, name="Primary")
        self.tx_send_button.setEnabled(False)
        self.tx_start_button = button("Zyklisch starten", self.start_sender)
        self.tx_start_button.setEnabled(False)
        bar = QHBoxLayout()
        for item in (self.tx_send_button, self.tx_start_button,
                     button("Vorschau", self.preview_sender)):
            bar.addWidget(item)
        controls = QHBoxLayout()
        controls.addWidget(self.run_select, 1)
        for name, op in (("Pause", "pause"), ("Fortsetzen", "resume"), ("Stopp", "stop")):
            controls.addWidget(button(name, lambda checked=False, op=op: self.run_op(op)))
        form = QFormLayout()
        form.addRow("Sender · virtuell", self.tx_mode)
        raw = QHBoxLayout()
        raw.addWidget(self.tx_id, 1)
        raw.addWidget(self.tx_data, 3)
        form.addRow("ID / Bytes", raw)
        db = QHBoxLayout()
        db.addWidget(self.tx_message, 1)
        db.addWidget(self.tx_signals, 2)
        form.addRow("DBC / Werte", db)
        form.addRow("Periode [ms]", self.period)
        form.addRow("Generatoren", self.gens)
        form.addRow(bar)
        form.addRow(controls)
        self.sender_status = QLabel("1-ms-Sollslots · virtuelle Gerätezeit")
        self.sender_status.setWordWrap(True)
        form.addRow(self.sender_status)
        panel = QWidget()
        panel.setLayout(form)
        self.tx_mode.currentIndexChanged.connect(self.tx_mode_changed)
        self.tx_mode_changed(0)
        return panel

    def tx_mode_changed(self, index):
        for item in (self.tx_id, self.tx_data):
            item.setEnabled(index == 0)
        for item in (self.tx_message, self.tx_signals):
            item.setEnabled(index == 1)

    def make_deployment(self):
        panel = QWidget()
        layout = QVBoxLayout(panel)
        title = QLabel("DICV3 · Deployment-Simulation")
        title.setObjectName("PanelTitle")
        layout.addWidget(title)
        layout.addWidget(QLabel("STM32F072RB · HSE 16 MHz · bxCAN PA11/PA12 · 1 Mbit/s · SWD"))
        for action, label in (("validate", "Profil prüfen"), ("build", "Build simulieren"),
                              ("flash", "Flash simulieren"), ("verify", "Verify simulieren")):
            layout.addWidget(button(label, lambda checked=False, action=action: self.tasks.submit(
                lambda c: c.call("deployment.simulate", action=action),
                lambda r: self.notify(f'{r["profile"]} · {r["action"]} · simuliert'))))
        layout.addStretch()
        return panel

    def notify(self, message):
        self.statusBar().showMessage(message, 7000)

    def discovered(self, result):
        self.adapters.clear()
        for device in result["channels"]:
            self.adapters.addItem("DICV3 (virtuell) · CAN 0 · Classical · 1 Mbit/s", device["channelKey"])

    def update_status(self):
        if not hasattr(self, "session"):
            return
        status = self.state.get("state", "available")
        text = {"available": "Verfügbar", "online": "Online", "faulted": "Bus-off"}.get(status, status)
        self.session.setText(
            f'●  SIMULATION   ·   {text}   ·   Epoche {self.state.get("channelEpoch", "—")}   ·   '
            f'TX {"armiert" if self.state.get("armed") else "gesperrt"}   ·   RX {self.rx_rate:.0f}/s   ·   '
            f'Lücken {self.gaps}   ·   Trace {"Live" if self.live else "Historie"}   ·   '
            f'Plot {"Live" if self.plot.follow else "Historie"}   ·   '
            f'Sender {sum(r["state"] == "running" for r in self.active_runs.values())}')
        self.session.setStyleSheet("color:" + {"online": "#83e3c2", "faulted": "#ff8e97"}.get(status, "#aabbd1") + ";")

    def apply_state(self, result):
        if self.state and (int(result["channelEpoch"]), int(result["armedGeneration"])) < (
                int(self.state["channelEpoch"]), int(self.state["armedGeneration"])):
            return
        self.state = result
        online = result["state"] == "online"
        armed = result["armed"]
        self.connect_button.setText("Trennen" if online else "Verbinden")
        self.peer_button.setEnabled(online)
        self.arm_button.setEnabled(online and not armed)
        self.tx_send_button.setEnabled(armed)
        self.tx_start_button.setEnabled(armed)
        self.update_status()

    def toggle_channel(self):
        if self.state.get("state") == "online":
            args = permit(self.state)
            self.tasks.submit(lambda c: c.call("channels.close", **args), self.apply_state)
        else:
            self.tasks.submit(lambda c: c.call("channels.open", channelKey=self.adapters.currentData()), self.apply_state)

    def arm(self):
        if self.state:
            args = permit(self.state)
            self.tasks.submit(lambda c: c.call("channels.arm", **args), self.apply_state)

    def peer(self):
        self.tasks.submit(lambda c: c.call("sim.peerSend", fragmentBytes=7))

    def stop_all(self):
        self.stop_button.setText("Stop All …")
        def done(state):
            self.stop_button.setText("Stop All")
            self.apply_state(state)
            self.notify("Stop All bestätigt · TX gesperrt")
        self.tasks.submit(lambda c: c.call("senders.stopAll"), done, lambda: self.stop_button.setText("Stop All"))

    def read_stream(self):
        try:
            with Client(name=self.client.name) as stream:
                for batch in stream.batches():
                    if self.stopping.is_set():
                        return
                    try:
                        self.queue.put_nowait(batch)
                    except Full:
                        self.dropped.set()
        except (OSError, EOFError, ValueError):
            if not self.stopping.is_set():
                self.dropped.set()

    def consume(self):
        frames, panel = [], []
        if self.dropped.is_set():
            self.dropped.clear()
            self.mark_gap(frames, self.clock, "GUI · Stream-Rückstau", "")
        for _ in range(24):
            try:
                batch = self.queue.get_nowait()
            except Empty:
                break
            self.clock = max(self.clock, int(batch["nowNs"]))
            for event in batch["events"]:
                if int(event["cursor"]) <= self.project_cursor:
                    continue
                kind, data = event["type"], event["data"]
                if kind == "Frame":
                    frames.append(data)
                    self.feed_plot(data)
                    self.rx_total += data["direction"] == "rx"
                elif kind in ("ChannelOpened", "ChannelClosed", "BusStateChanged", "TxArmed", "StopAll"):
                    self.apply_state(data)
                    if kind in ("ChannelOpened", "ChannelClosed", "BusStateChanged"):
                        self.plot.gap(int(event["timeNs"]))
                elif kind == "TxDisarmed":
                    self.tasks.submit(lambda c: c.call("channels.status"), self.apply_state)
                elif kind == "Gap" and data.get("channelKey") != "demo:bms-main":
                    self.mark_gap(frames, int(event["timeNs"]),
                                  f'{data["layer"]} · {data["reason"]}', data.get("channelKey", ""))
                elif kind == "TxEvidence":
                    attempt = self.attempts.setdefault(data["attemptId"], [])
                    attempt.append(data)
                    if not data.get("runId"):
                        self.sender_status.setText(f'{data["attemptId"]} · {data["status"]} · virtuell')
                elif kind == "RunState":
                    self.update_run(data)
                elif kind == "SlotGap":
                    self.sender_status.setText(f'{data["runId"]} · Slot {data["fromSlot"]}–{data["toSlot"]} · {data["reason"]}')
                elif kind == "BindingChanged":
                    self.plot.gap(int(event["timeNs"]))
                    self.tasks.submit(lambda c: c.call("dbc.list"), self.apply_databases)
                panel.append(event)
        self.bms.events(panel, self.clock)
        if frames:
            for frame in frames:
                evidence = self.attempts.get(frame.get("attemptId"))
                if evidence:
                    frame["txStatus"] = evidence[-1]["status"]
            self.model.append(frames)
            self.latest.append(frames)
            ids = {frame["id"] for frame in frames if "id" in frame}
            if ids - self.observed_ids:
                self.observed_ids.update(ids)
                self.rebuild_browser()
            self.refresh_trace()
        self.plot.now(self.clock)
        old_time, old_count = self.rate_window
        elapsed = monotonic_ns() - old_time
        if elapsed > SECOND:
            self.rx_rate = (self.rx_total - old_count) * SECOND / elapsed
            self.rate_window = monotonic_ns(), self.rx_total
        if self.last_sample:
            value, unit, latest = self.last_sample
            self.value.setText(f'Einzelwert · {value:.6g} {unit} · {(self.plot.right()-latest)/1e6:.0f} ms')
        if len(self.attempts) > 8192:
            excess = list(self.attempts)[:len(self.attempts) - 8192]
            for attempt in excess:
                self.attempts.pop(attempt)
        self.update_status()

    def mark_gap(self, frames, t, label, channel):
        self.gaps += 1
        self.plot.gap(t)
        frames.append({"gap": label, "time": t, "channel": channel})

    def trace_scrubbed(self, value):
        self.live = value >= self.trace.verticalScrollBar().maximum()
        self.update_status()

    def apply_filter(self):
        try:
            rule = parse_filter(self.filter_box.text())
        except ValueError as error:
            self.filter_box.setStyleSheet("border-color:#ff6673")
            self.notify(str(error))
            return
        self.filter_box.setStyleSheet("")
        for model in (self.model, self.latest):
            model.filter = rule
            model.force_ref = None
        self.refresh_trace(force=True)

    def refresh_trace(self, *, force=False):
        if self.frozen and not force:
            return
        top = self.trace.indexAt(self.trace.viewport().rect().topLeft())
        anchor = self.model.data(top, Qt.ItemDataRole.UserRole) if top.isValid() and not self.live else None
        self.model.update_rows(force=force)
        self.latest.update_rows(force=force)
        for view, model in ((self.trace, self.model), (self.last_trace, self.latest)):
            row = model.row_for(self.selection) if self.selection else None
            if row is not None:
                view.selectRow(row)
            if self.live:
                view.scrollToBottom()
        if anchor:
            row = self.model.row_for(anchor)
            if row is not None:
                self.trace.scrollTo(self.model.index(row, 0), self.trace.ScrollHint.PositionAtTop)

    def freeze(self):
        self.frozen = not self.frozen
        self.live = not self.frozen
        self.freeze_button.setText("Anzeige fortsetzen" if self.frozen else "Anzeige pausieren")
        if not self.frozen:
            self.refresh_trace(force=True)
        self.update_status()

    def go_live(self):
        if self.frozen:
            self.freeze()
        self.live = True
        self.model.force_ref = None
        self.plot.set_follow(True)
        self.refresh_trace(force=True)

    def trace_selected(self, view, current):
        if not current.isValid():
            return
        frame = view.model().rows[current.row()]
        if frame.get("gap"):
            self.inspector_label.setText(frame["gap"])
            self.raw_label.setText("—")
            fill(self.inspector, [])
            return
        self.selection = frame_ref(frame)
        self.selected_frame = frame
        self.plot.select(stamp(frame), self.selection)
        decoded = frame.get("decode", {})
        evidence = self.attempts.get(frame.get("attemptId"), ())
        states = " → ".join(item["status"] for item in evidence)
        self.inspector_label.setText(
            f'{frame["direction"].upper()} · 0x{frame["id"]:03X} · {stamp(frame)/SECOND:.6f}s · Seq {frame["seq"]}\n'
            f'{frame["stamp"]["clockDomain"]} · Epoche {frame["channelEpoch"]} · Bindung {frame["bindingRevision"]}\n'
            f'{decoded.get("message", "")} · {decoded.get("quality", "—")}' + ("\n" + states if states else ""))
        self.raw_label.setText(frame["dataHex"])
        fill(self.inspector, [(name, value["value"], value["raw"], value["unit"], value.get("choice", "—"), value["quality"])
                              for name, value in decoded.get("signals", {}).items()])

    def jump_trace(self, ref):
        row = self.model.row_for(ref)
        if row is None:
            if not any(not f.get("gap") and frame_ref(f) == ref for f in self.model.history):
                self.notify("Rohframe außerhalb der Historie")
                return
            self.model.force_ref = ref
            self.model.update_rows(force=True)
            row = self.model.row_for(ref)
            self.notify("Ein vom Filter ausgeblendeter Rohframe wird angezeigt")
        self.live = False
        self.trace_tabs.setCurrentIndex(0)
        self.trace.selectRow(row)
        self.trace.scrollTo(self.model.index(row, 0))
        self.update_status()

    def import_dbc(self):
        name, _ = QFileDialog.getOpenFileName(self, "DBC importieren", str(ROOT), "CAN Database (*.dbc)")
        if not name:
            return
        from pathlib import Path
        path = Path(name)
        try:
            data = path.read_bytes().hex()
        except OSError as error:
            self.notify(str(error))
            return
        def do_import(c):
            imported = c.call("dbc.import", name=path.name, dataHex=data, encoding="cp1252")
            binding = c.call("dbc.list")
            c.call("dbc.bind", expectedRevision=binding["bindingRevision"], hashes=[imported["sha256"]])
            return c.call("dbc.list")
        self.tasks.submit(do_import, self.apply_databases)

    def save_project(self):
        name, _ = QFileDialog.getSaveFileName(self, "Projekt speichern", "", "CANView (*.canview.json)")
        if not name:
            return
        view = {
            "splitters": {role: splitter.saveState().toBase64().data().decode("ascii")
                          for role, splitter in self.project_splitters()},
            "source": self.source,
            "filter": self.filter_box.text(),
            "analysisPlot": project.plot_config(self.plot),
            "tab": self.workspace.currentIndex(),
            "bms": {"open": bool(self.bms.instance), "tab": self.bms.tabs.currentIndex(),
                    "plots": [project.plot_config(plot) for plot in self.bms.plots]},
            "draft": {"mode": self.tx_mode.currentIndex(), "id": self.tx_id.text(), "data": self.tx_data.text(),
                      "message": self.tx_message.text(), "signals": self.tx_signals.text(),
                      "period": self.period.text(), "generators": self.gens.toPlainText()},
        }
        def capture(c):
            project.save(name, c.call("project.snapshot"), view)
        self.tasks.submit(capture, lambda _: self.notify("Projekt gespeichert"))

    def open_project(self):
        name, _ = QFileDialog.getOpenFileName(self, "Projekt öffnen", "", "CANView (*.canview.json)")
        if not name:
            return
        def load(c):
            data = project.read(name)
            result = c.call("project.restore", project=data["core"])
            return data["view"], result, c.call("dbc.list")
        self.tasks.submit(load, self.restore_project)

    def project_splitters(self):
        return (("analysis", self.analysis), ("detail", self.detail), ("vertical", self.vertical))

    def restore_project(self, restored):
        view, result, database = restored
        self.project_cursor = int(result["cursor"])
        self.apply_state(result["channel"])
        self.selection = None
        self.selected_frame = None
        self.source = None
        self.last_sample = None
        self.active_runs.clear()
        self.run_select.clear()
        for model in (self.model, self.latest):
            model.history.clear()
            model.last.clear()
            model.prior.clear()
            model.force_ref = None
        self.plot.clear()
        self.bms.reset_history()
        self.inspector_label.setText("Frame für die Roh-/Signalinspektion auswählen")
        self.raw_label.setText("—")
        fill(self.inspector, [])
        self.value.setText("Einzelwert · —")
        self.observed_ids.clear()
        self.apply_databases(database)
        splitters = view.get("splitters")
        if isinstance(splitters, dict):
            for role, splitter in self.project_splitters():
                layout = splitters.get(role)
                if isinstance(layout, str) and len(layout) < 4096:
                    splitter.restoreState(QByteArray.fromBase64(layout.encode("ascii", errors="ignore")))
        source = view.get("source")
        if isinstance(source, list) and len(source) == 4:
            cid, field, revision, direction = source
            if isinstance(field, list) and len(field) == 2 and isinstance(field[0], list) and 1 <= len(field[0]) <= 64 and all(
                    isinstance(bit, int) and 0 <= bit < 64 for bit in field[0]):
                field = tuple(field[0]), bool(field[1])
            field_ok = isinstance(field, (str, tuple)) or isinstance(field, int) and 0 <= field < 8
            if isinstance(cid, int) and 0 <= cid <= 0x7FF and field_ok and direction in ("rx", "tx"):
                new_rev = result["bindingRemap"].get(revision) if isinstance(revision, str) else None
                if not isinstance(field, str) or new_rev is not None:
                    self.set_source((cid, field, new_rev, direction))
        project.restore_plot(self.plot, view.get("analysisPlot"))
        filter_text = view.get("filter")
        self.filter_box.setText(filter_text if isinstance(filter_text, str) else "")
        self.apply_filter()
        self.go_live()
        panel = view.get("bms")
        if isinstance(panel, dict):
            tab = panel.get("tab")
            if isinstance(tab, int) and 0 <= tab < self.bms.tabs.count():
                self.bms.tabs.setCurrentIndex(tab)
            if isinstance(panel.get("plots"), list):
                for plot, config in zip(self.bms.plots, panel["plots"]):
                    project.restore_plot(plot, config)
            if panel.get("open") is True and self.bms.instance is None:
                self.bms.open_demo()
        draft = view.get("draft")
        if isinstance(draft, dict):
            self.tx_mode.setCurrentIndex(1 if draft.get("mode") == 1 else 0)
            for field, edit in (("id", self.tx_id), ("data", self.tx_data), ("message", self.tx_message),
                                ("signals", self.tx_signals), ("period", self.period)):
                if isinstance(draft.get(field), str):
                    edit.setText(draft[field])
            if isinstance(draft.get("generators"), str):
                self.gens.setPlainText(draft["generators"])
        tab = view.get("tab")
        if isinstance(tab, int) and 0 <= tab < self.workspace.count():
            self.workspace.setCurrentIndex(tab)
        self.notify("Projekt geöffnet · TX gesperrt")

    def apply_databases(self, result):
        self.dbc = result
        self.rebuild_browser()

    def rebuild_browser(self, *_):
        self.browser.clear()
        text = self.browser_search.text().lower()
        revision = self.dbc.get("bindingRevision", "0")
        root = QTreeWidgetItem(self.browser, [f"DICV3 · Bindung {revision}"])
        for dbc in self.dbc.get("databases", []):
            branch = QTreeWidgetItem(root, [dbc["name"] + " · " + dbc["sha256"][:8]])
            for message in dbc["messages"]:
                match = text in f'{message["name"]} {message["id"]:03x}'.lower()
                signals = [s for s in message["signals"] if match or text in s.lower()]
                if not match and not signals:
                    continue
                msg = QTreeWidgetItem(branch, [f'0x{message["id"]:03X} · {message["name"]}'])
                for signal in signals:
                    item = QTreeWidgetItem(msg, [signal])
                    item.setData(0, Qt.ItemDataRole.UserRole, (message["id"], signal, revision))
            if branch.childCount() == 0:
                root.removeChild(branch)
        raw = QTreeWidgetItem(root, ["Beobachtete Roh-IDs"])
        for cid in sorted(self.observed_ids):
            if text in f"{cid:03x}":
                item = QTreeWidgetItem(raw, [f"0x{cid:03X} · Byte 0"])
                item.setData(0, Qt.ItemDataRole.UserRole, (cid, 0, None))
        self.browser.expandToDepth(1)

    def from_browser(self, item, _):
        source = item.data(0, Qt.ItemDataRole.UserRole)
        if source:
            self.set_source(tuple(source))

    def from_inspector(self, row, _):
        if not getattr(self, "selected_frame", None):
            return
        f = self.selected_frame
        self.set_source((f["id"], self.inspector.item(row, 0).text(), f["bindingRevision"], f["direction"]))

    def raw_plot(self):
        if not getattr(self, "selected_frame", None):
            return
        from PySide6.QtWidgets import QInputDialog
        frame = self.selected_frame
        spec, ok = QInputDialog.getText(self, "Rohfeld", "Startbit:Länge:Reihenfolge:Vorzeichen", text="0:8:lsb0Linear:unsigned")
        if not ok:
            return
        try:
            begin, width, order, sign = spec.split(":")
            begin, width = int(begin), int(width)
            if order not in ("lsb0Linear", "dbcMotorola") or sign not in ("signed", "unsigned") or not 1 <= width <= 64:
                raise ValueError()
            positions = []
            for _ in range(width):
                if not 0 <= begin < frame["dlc"] * 8:
                    raise ValueError()
                positions.append(begin)
                begin = (begin + 15 if begin % 8 == 0 else begin - 1) if order == "dbcMotorola" else begin + 1
            if order == "dbcMotorola":
                positions.reverse()
            self.set_source((frame["id"], (tuple(positions), sign == "signed"), None, frame["direction"]))
        except ValueError:
            self.notify("Ungültiges Rohfeld · 0:8:lsb0Linear:unsigned")

    def set_source(self, source):
        self.source = source if len(source) == 4 else (*source, "rx")
        field = f"Byte {source[1]}" if isinstance(source[1], int) else "Rohbitfeld" if isinstance(source[1], tuple) else source[1]
        self.series_name = f"0x{source[0]:03X} · {field}"
        self.last_sample = None
        self.plot.set_source(self.series_name)
        for frame in self.model.history:
            if frame.get("gap"):
                self.plot.gap(frame["time"])
            else:
                self.feed_plot(frame)
        if getattr(self, "selected_frame", None):
            self.plot.select(stamp(self.selected_frame), frame_ref(self.selected_frame))

    def feed_plot(self, frame):
        if not self.source or frame["id"] != self.source[0] or frame["direction"] != self.source[3]:
            return
        _, field, revision, _ = self.source
        point, unit = None, ""
        if isinstance(field, (int, tuple)):
            raw = bytes.fromhex(frame["dataHex"])
            if isinstance(field, int) and field < len(raw):
                point = raw[field]
            if isinstance(field, tuple) and max(field[0]) < len(raw) * 8:
                indices, signed = field
                point = sum((raw[index // 8] >> (index % 8) & 1) << i for i, index in enumerate(indices))
                if signed and point >> (len(indices)-1):
                    point -= 1 << len(indices)
        elif revision == frame["bindingRevision"]:
            signal = frame.get("decode", {}).get("signals", {}).get(field)
            if signal:
                point, unit = signal["value"], signal["unit"]
        t = stamp(frame)
        if point is not None:
            self.last_sample = point, unit, t
        self.plot.append(self.series_name, t, point, frame_ref(frame))

    def sender_frame(self):
        if self.tx_mode.currentIndex() == 1:
            return dict(message=self.tx_message.text(), signals=json.loads(self.tx_signals.text()),
                        dbcRevision=self.dbc.get("bindingRevision", "0"))
        data = bytes.fromhex(self.tx_data.text())
        return dict(id=int(self.tx_id.text(), 16), idFormat="standard", frameFormat="classical", dlc=len(data),
                    dataHex=data.hex(" ").upper())

    def send_once(self):
        try:
            frame = self.sender_frame()
        except ValueError as error:
            self.notify(str(error))
            return
        state = self.state
        self.tasks.submit(lambda c: c.send(state, frame), lambda r: self.notify(f'{r["attemptId"]} · Auftrag aufgenommen'))

    def sender_config(self):
        return dict(frame=self.sender_frame(), periodMs=int(self.period.text()), generators=json.loads(self.gens.toPlainText()),
                    latenessBudgetUs=0, channelKey=self.state.get("channelKey", "dicv3:can0"))

    def preview_sender(self):
        try:
            config = self.sender_config()
        except ValueError as error:
            self.notify(str(error))
            return
        self.tasks.submit(lambda c: c.call("senders.preview", **config),
                          lambda r: self.sender_status.setText(f'Vorschau · 0x{r["id"]:03X} · {r["dataHex"]}'))

    def start_sender(self):
        try:
            config = self.sender_config()
        except ValueError as error:
            self.notify(str(error))
            return
        state = self.state
        def run(c):
            draft = c.call("senders.create", **config)
            return c.call("senders.start", senderId=draft["senderId"], expectedRevision=draft["revision"],
                          **permit(state), clientKey=uuid4().hex)
        self.tasks.submit(run, self.update_run)

    def update_run(self, result):
        rid = result["runId"]
        self.active_runs[rid] = result
        row = self.run_select.findData(rid)
        active = self.run_select.currentData()
        label = f'{rid} · {result["state"]}'
        if row == -1:
            self.run_select.addItem(label, rid)
        else:
            self.run_select.setItemText(row, label)
        if active is None:
            self.run_select.setCurrentIndex(self.run_select.findData(rid))
        self.sender_status.setText(label)

    def run_op(self, op):
        run = self.run_select.currentData()
        state = self.state
        if run:
            self.tasks.submit(lambda c: c.call("senders." + op, runId=run, **permit(state)), self.update_run)

    def smoke_step(self):
        stage = self.smoke_stage
        if monotonic_ns() > self.smoke_deadline:
            print(f"GUI smoke timed out at stage {stage}", flush=True)
            QApplication.exit(1)
            return
        if stage == 0 and self.state:
            self.connect_button.click()
        elif stage == 1 and self.state.get("state") == "online":
            self.peer_button.click()
            self.arm_button.click()
        elif stage == 2 and self.state.get("armed"):
            self.tx_send_button.click()
        elif stage == 3 and len(self.model.rows) == 2:
            first, second = self.model.rows
            assert [(f["id"], f["dataHex"]) for f in (first, second)] == [(0x321, "11 22 33"), (0x322, "A1 B2 C3")]
            self.trace.selectRow(0)
            self.set_source((0x321, 0, None))
            assert self.plot.marker_ref == frame_ref(first)
            self.plot.set_follow(False)
            edge = self.plot.edge
            self.plot.now(self.clock + SECOND)
            assert self.plot.right() == edge
            self.plot.set_follow(True)
            self.plot.picked.emit(frame_ref(first))
            assert self.selection == frame_ref(first)
            self.stop_button.click()
            self.workspace.setCurrentIndex(1)
            self.bms.launch.click()
        elif stage == 4 and self.bms.policies.get("baseline.lv", {}).get("enabled") and self.bms.buttons["baseline.lv"][0].isEnabled():
            assert self.bms.tabs.count() == 8
            self.bms.buttons["baseline.lv"][0].click()
        elif stage == 5 and self.bms.results:
            assert any(r["result"] == "PASS" for r in self.bms.results.values())
            assert not self.state["armed"]
            self.bms.tabs.setCurrentIndex(1)
            self.bms.buttons["relay.air_n"][0].click()
        elif stage == 6 and self.bms.active_run:
            self.bms.stop.click()
        elif stage == 7 and any(r["result"] == "ABORTED" for r in self.bms.results.values()):
            print("GUI smoke PASS: RX/TX, trace/plot, Stop All, eight BMS tabs, LV baseline and relay abort via buttons", flush=True)
            self.close()
        else:
            return
        self.smoke_stage += 1

    def closeEvent(self, event):
        if not self.smoke:
            self.settings.setValue("geometry", self.saveGeometry())
            for key, view in (("analysis", self.analysis), ("detail", self.detail), ("vertical", self.vertical)):
                self.settings.setValue(key, view.saveState())
        self.timer.stop()
        self.bms.timer.stop()
        self.stopping.set()
        self.tasks.close()
        if self.bms.active_run and self.bms.record and self.bms.record["panelInstanceId"] == (self.bms.instance or {}).get("panelInstanceId"):
            with suppress(Exception):
                self.client.call("checks.stop", runId=self.bms.active_run, reason="DesktopClosed")
        super().closeEvent(event)


@contextmanager
def connection(instance, attach):
    if attach:
        with Client(instance) as client:
            yield client
    else:
        with core(instance) as client:
            yield client


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--instance", default="desktop")
    parser.add_argument("--attach", action="store_true", help="Connect to an existing Core session")
    parser.add_argument("--smoke", action="store_true", help="Run the virtual end-to-end UI test")
    args = parser.parse_args()
    app = QApplication([])
    app.setStyle("Fusion")
    app.setFont(QFont("Segoe UI", 9))
    app.setStyleSheet(STYLE)
    with connection(None if args.smoke and not args.attach else args.instance, args.attach) as client:
        window = MainWindow(client, smoke=args.smoke)
        window.show()
        return app.exec()


if __name__ == "__main__":
    raise SystemExit(main())
