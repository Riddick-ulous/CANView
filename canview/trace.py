from collections import OrderedDict, deque

from PySide6.QtCore import QAbstractTableModel, QModelIndex, Qt
from PySide6.QtGui import QColor, QFont
from PySide6.QtWidgets import QAbstractItemView, QHeaderView, QTableView

from .plot import SECOND, frame_ref

HEADERS = ("Zeit [s]", "Δ [ms]", "Kanal", "RX/TX", "ID · Format", "DLC", "Payload [hex]", "Status")


def stamp(frame):
    return int(frame["stamp"]["measurementNs"])


def trace_key(frame):
    return tuple(frame.get(k) for k in ("channelKey", "channelEpoch", "direction", "idFormat", "frameFormat", "id", "kind"))


class TraceModel(QAbstractTableModel):
    def __init__(self, *, latest=False):
        super().__init__()
        self.latest = latest
        self.history = deque(maxlen=8192)
        self.last = OrderedDict()
        self.rows = []
        self.prior = {}
        self.filter = lambda frame: True
        self.dirty = False
        self.paused = False
        self.force_ref = None

    def append(self, frames):
        for frame in frames:
            if frame.get("gap"):
                self.history.append(frame)
                self.prior.clear()
                continue
            key = trace_key(frame)
            previous = self.prior.get(key)
            frame = dict(frame, interval=stamp(frame) - previous if previous is not None else None)
            self.prior[key] = stamp(frame)
            self.history.append(frame)
            count = self.last.get(key, {}).get("count", 0) + 1
            self.last[key] = dict(frame, count=count)
            self.last.move_to_end(key)
            if len(self.last) > 2048:
                discarded, _ = self.last.popitem(last=False)
                self.prior.pop(discarded, None)
        self.dirty |= bool(frames)

    def update_rows(self, *, force=False):
        if not force and (self.paused or not self.dirty):
            return
        source = self.last.values() if self.latest else self.history
        self.beginResetModel()
        self.rows = [f for f in source if f.get("gap") or self.filter(f) or (self.force_ref and frame_ref(f) == self.force_ref)]
        if not self.latest:
            previous = {}
            for frame in self.rows:
                if frame.get("gap"):
                    previous.clear()
                    continue
                key = frame["channelKey"], frame["channelEpoch"], frame["stamp"].get("clockDomain")
                now = stamp(frame)
                frame["visibleDelta"] = now - previous[key] if key in previous else None
                previous[key] = now
        self.endResetModel()
        self.dirty = False

    def rowCount(self, parent=QModelIndex()):
        return 0 if parent.isValid() else len(self.rows)

    def columnCount(self, parent=QModelIndex()):
        return len(HEADERS)

    def headerData(self, section, orientation, role):
        if orientation == Qt.Orientation.Horizontal and role == Qt.ItemDataRole.DisplayRole:
            return HEADERS[section]

    def data(self, index, role):
        if not index.isValid():
            return None
        frame = self.rows[index.row()]
        column = index.column()
        if frame.get("gap"):
            if role == Qt.ItemDataRole.ForegroundRole:
                return QColor("#ffbd59")
            if role == Qt.ItemDataRole.DisplayRole:
                return {0: f"{frame['time'] / SECOND:.6f}", 2: frame.get("channel", ""), 4: "Datenlücke",
                        7: frame["gap"]}.get(column)
            return None
        if role == Qt.ItemDataRole.UserRole:
            return frame_ref(frame)
        if role == Qt.ItemDataRole.ForegroundRole and column == 3:
            return QColor("#56b9ff" if frame["direction"] == "rx" else "#43ddc0")
        if role == Qt.ItemDataRole.FontRole and column in (4, 6):
            return QFont("Consolas", 9)
        if role == Qt.ItemDataRole.ToolTipRole:
            return frame["stamp"].get("clockDomain", "") + " · " + frame["stamp"].get("origin", "Demo")
        if role != Qt.ItemDataRole.DisplayRole:
            return None
        interval = frame.get("interval") if self.latest else frame.get("visibleDelta")
        quality = frame.get("decode", {}).get("quality", "—")
        if frame.get("attemptId"):
            quality = f'{frame.get("txStatus", "controllerAccepted")} · {quality}'
        if "count" in frame:
            quality = f"{frame['count']} × · {quality}"
        return (
            f"{stamp(frame) / SECOND:.6f}", "—" if interval is None or interval < 0 else f"{interval / 1e6:.3f}",
            frame["channelKey"], frame["direction"].upper(), f"{frame['id']:03X} · {'FD' if frame['frameFormat'] == 'canFd' else 'CC'}",
            frame["dlc"], frame["dataHex"], quality,
        )[column]

    def row_for(self, ref):
        for index, frame in enumerate(self.rows):
            if not frame.get("gap") and frame_ref(frame) == ref:
                return index
        return None


def table_view(model):
    table = QTableView()
    table.setModel(model)
    table.setSelectionBehavior(QAbstractItemView.SelectionBehavior.SelectRows)
    table.setSelectionMode(QAbstractItemView.SelectionMode.SingleSelection)
    table.setAlternatingRowColors(True)
    table.verticalHeader().hide()
    table.verticalHeader().setDefaultSectionSize(24)
    table.horizontalHeader().setSectionResizeMode(QHeaderView.ResizeMode.Interactive)
    for index, width in enumerate((94, 70, 125, 60, 94, 44, 150, 100)):
        table.setColumnWidth(index, width)
    table.horizontalHeader().setStretchLastSection(True)
    return table


def parse_filter(text):
    predicates = []
    for term in text.split():
        name, sep, value = term.partition("=")
        if not sep or not value:
            raise ValueError("Format Feld=Wert, z. B. id=321 dir=rx")
        name, value = name.lower(), value.lower()
        if name == "id":
            field, sep, mask = value.partition("/")
            target = int(field, 16)
            bits = int(mask, 16) if sep else 0x1FFFFFFF
            if (target | bits) > 0x1FFFFFFF or target < 0 or bits < 0:
                raise ValueError("CAN-ID oder Maske außerhalb des Bereichs")
            predicates.append(lambda f, t=target, b=bits: f["id"] & b == t & b)
        elif name == "byte":
            index, _, val = value.partition(":")
            expected, _, mask = val.partition("/")
            ix, number, bits = int(index), int(expected, 16), int(mask, 16) if mask else 0xFF
            if ix < 0 or ix >= 64 or not 0 <= number <= 255 or not 0 <= bits <= 255:
                raise ValueError("Bytefilter erwartet Index:Wert[/Maske]")
            def byte_matches(frame, i=ix, n=number, b=bits):
                raw = bytes.fromhex(frame["dataHex"])
                return i < len(raw) and raw[i] & b == n & b
            predicates.append(byte_matches)
        elif name in ("dir", "channel", "fmt", "kind", "idfmt", "dbc", "quality"):
            key = {"dir": "direction", "channel": "channelKey", "fmt": "frameFormat", "kind": "kind", "idfmt": "idFormat"}.get(name)
            if key:
                predicates.append(lambda f, k=key, v=value: str(f.get(k, "")).lower() == v)
            else:
                key = "message" if name == "dbc" else "quality"
                predicates.append(lambda f, k=key, v=value: v in f.get("decode", {}).get(k, "").lower())
        else:
            raise ValueError("Unbekanntes Filterfeld " + name)
    return lambda frame: all(test(frame) for test in predicates)
