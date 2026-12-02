"""Qt timeline with original sample timestamps and source frame references."""
from collections import deque
from bisect import bisect_right
from math import hypot, isfinite
from time import monotonic_ns

from PySide6.QtCore import QPointF, QRectF, Qt, QTimer, Signal
from PySide6.QtGui import QColor, QPainter, QPainterPath, QPen
from PySide6.QtWidgets import QInputDialog, QMenu, QWidget

PALETTE = ("#56b9ff", "#b698ff", "#43ddc0", "#ffbd59")
SECOND = 1_000_000_000


def frame_ref(frame):
    return frame["sessionId"], str(frame["seq"])


class Plot(QWidget):
    picked = Signal(object)
    follow_changed = Signal(bool)

    def __init__(self, names=(), window=10, *, step=False, parent=None):
        super().__init__(parent)
        self.setMinimumHeight(155)
        self.setMouseTracking(True)
        self.setToolTip("Mausrad zoomt · Ziehen verschiebt · Klick wählt Messpunkt · Rechtsklick formatiert")
        self.series = {name: deque(maxlen=8192) for name in names}
        self.span = int(window * SECOND)
        self.edge = 0
        self.last_clock = 0
        self.received_at = monotonic_ns()
        self.follow = True
        self.step = step
        self.marker = None
        self.marker_ref = None
        self.drag_origin = None
        self.dragged = False
        self.hits = []
        self.y_limits = None
        self.reference_line = None
        self.over_budget = 0
        self.stable_since = monotonic_ns()
        self.timer = QTimer(self)
        self.timer.setTimerType(Qt.TimerType.PreciseTimer)
        self.timer.setInterval(34)
        self.timer.timeout.connect(self.update)

    def showEvent(self, event):
        super().showEvent(event)
        if self.follow and self.series:
            self.timer.start()

    def hideEvent(self, event):
        self.timer.stop()
        super().hideEvent(event)

    def set_source(self, name):
        self.series = {name: deque(maxlen=8192)}
        self.marker = self.marker_ref = None
        self.update()
        if self.follow and self.isVisible():
            self.timer.start()

    def clear(self):
        self.series.clear()
        self.marker = self.marker_ref = None
        self.timer.stop()
        self.update()

    def now(self, clock):
        if clock > self.last_clock:
            self.last_clock = clock
            self.received_at = monotonic_ns()

    def append(self, name, stamp, value, ref):
        if name not in self.series:
            return
        if not isinstance(value, (int, float)) or not isfinite(value):
            value = None
        points = self.series[name]
        if points and ref is not None and points[-1][2] == ref:
            return
        if points and stamp < points[-1][0]:
            ordered = list(points)
            index = bisect_right([item[0] for item in ordered], stamp)
            ordered.insert(index, (stamp, value, ref))
            self.series[name] = deque(ordered, maxlen=points.maxlen)
        else:
            points.append((stamp, value, ref))
        if not self.follow and self.isVisible():
            self.update()

    def gap(self, stamp):
        for name in self.series:
            self.append(name, stamp, None, None)

    def set_follow(self, follow):
        if self.follow and not follow:
            self.edge = self.right()
        self.follow = follow
        self.follow_changed.emit(follow)
        if follow and self.isVisible() and self.series:
            self.timer.start()
        else:
            self.timer.stop()
        self.update()

    def right(self):
        if not self.follow:
            return self.edge
        return self.last_clock + min(250_000_000, monotonic_ns() - self.received_at)

    def select(self, stamp, ref=None):
        self.marker, self.marker_ref = stamp, ref
        self.update()

    def go_to_cursor(self):
        if self.marker is not None:
            self.set_follow(False)
            self.edge = self.marker + self.span // 2
            self.update()

    def area(self):
        return QRectF(62, 24, max(1, self.width() - 81), max(1, self.height() - 55))

    @staticmethod
    def compact(points, left, right, width):
        # Keep gap boundaries and exact extrema in each screen pixel.
        groups = {}
        output = []

        def flush():
            for rows in groups.values():
                chosen = {rows[0], rows[-1], min(rows, key=lambda row: row[1]), max(rows, key=lambda row: row[1])}
                output.extend(sorted(chosen, key=lambda row: row[3]))
            groups.clear()

        for index, (stamp, value, ref) in enumerate(points):
            if not left <= stamp <= right:
                continue
            if value is None:
                flush()
                output.append((stamp, None, None, index))
                continue
            pixel = int((stamp - left) * width / (right - left))
            groups.setdefault(pixel, []).append((stamp, value, ref, index))
        flush()
        return output

    def paintEvent(self, event):
        start = monotonic_ns()
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        painter.fillRect(self.rect(), QColor("#121d2c"))
        axis = self.area()
        right = self.right()
        left = right - self.span
        visible = {key: self.compact(rows, left, right, int(axis.width())) for key, rows in self.series.items()}
        ys = [value for rows in visible.values() for _, value, _, _ in rows if value is not None]
        lo, hi = self.y_limits or ((min(ys), max(ys)) if ys else (0, 1))
        if hi <= lo:
            lo, hi = lo - 0.5, hi + 0.5

        def y_of(value):
            return axis.bottom() - (value - lo) / (hi - lo) * axis.height()

        def x_of(stamp):
            return axis.left() + (stamp - left) / self.span * axis.width()

        for index in range(5):
            y = axis.top() + axis.height() * index / 4
            x = axis.left() + axis.width() * index / 4
            painter.setPen(QColor("#26364d"))
            painter.drawLine(QPointF(axis.left(), y), QPointF(axis.right(), y))
            painter.drawLine(QPointF(x, axis.top()), QPointF(x, axis.bottom()))
            painter.setPen(QColor("#9eb0c7"))
            painter.drawText(QRectF(2, y - 10, 54, 20), Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter,
                             f"{hi - (hi - lo) * index / 4:.5g}")
            t = (left + self.span * index / 4) / SECOND
            painter.drawText(QRectF(x - 30, axis.bottom() + 5, 60, 17), Qt.AlignmentFlag.AlignCenter, f"{t:.3f}s")

        painter.save()
        painter.setClipRect(axis.adjusted(-2, -2, 2, 2))
        if self.reference_line is not None:
            pen = QPen(QColor("#ffbd59"), 1, Qt.PenStyle.DashLine)
            painter.setPen(pen)
            y = y_of(self.reference_line)
            painter.drawLine(QPointF(axis.left(), y), QPointF(axis.right(), y))
        self.hits = []
        for i, (name, points) in enumerate(visible.items()):
            color = QColor(PALETTE[i % len(PALETTE)])
            painter.setPen(QPen(color, 1.5))
            path = QPainterPath()
            prior = None
            for stamp, value, ref, _ in points:
                if value is None:
                    prior = None
                    continue
                x, y = x_of(stamp), y_of(value)
                if prior is None:
                    path.moveTo(x, y)
                else:
                    if self.step:
                        path.lineTo(x, prior)
                    path.lineTo(x, y)
                prior = y
                if lo <= value <= hi:
                    self.hits.append((x, y, stamp, ref, name, value))
                    if ref == self.marker_ref and ref is not None:
                        painter.drawEllipse(QPointF(x, y), 5, 5)
            painter.drawPath(path)
            if len(points) < 70:
                for x, y, _, _, series, _ in self.hits:
                    if series == name:
                        painter.drawEllipse(QPointF(x, y), 2, 2)
        if self.marker is not None and left <= self.marker <= right:
            painter.setPen(QPen(QColor("#eaf0fa"), 1, Qt.PenStyle.DashLine))
            x = x_of(self.marker)
            painter.drawLine(QPointF(x, axis.top()), QPointF(x, axis.bottom()))
        painter.restore()
        selected = next((sample for sample in self.hits if sample[3] == self.marker_ref and self.marker_ref), None)
        painter.setPen(QColor("#aabbd1"))
        legend = "  ·  ".join(self.series) or "Signal oder Rohbyte auswählen"
        if selected:
            legend = f"{selected[4]} = {selected[5]:.6g}   |   {selected[2] / SECOND:.6f}s"
        painter.drawText(QRectF(11, 0, self.width() - 22, 23), Qt.AlignmentFlag.AlignVCenter, legend)
        painter.end()
        if self.timer.isActive():
            if monotonic_ns() - start > 12_000_000:
                self.stable_since = monotonic_ns()
                self.over_budget += 1
                if self.over_budget >= 2:
                    self.timer.setInterval(67 if self.timer.interval() == 34 else 100)
                    self.over_budget = 0
            else:
                self.over_budget = 0
                if monotonic_ns() - self.stable_since > 2 * SECOND and self.timer.interval() > 34:
                    self.stable_since = monotonic_ns()
                    self.timer.setInterval(34 if self.timer.interval() == 67 else 67)

    def wheelEvent(self, event):
        axis = self.area()
        fraction = min(1.0, max(0.0, (event.position().x() - axis.left()) / axis.width()))
        self.set_follow(False)
        previous = self.span
        self.span = int(min(300 * SECOND, max(10_000_000, self.span * 1.2 ** (-event.angleDelta().y() / 120))))
        self.edge += int((1 - fraction) * (self.span - previous))
        self.update()
        event.accept()

    def mousePressEvent(self, event):
        if event.button() == Qt.MouseButton.LeftButton:
            self.drag_origin = (event.position().x(), self.right())
            self.dragged = False

    def mouseMoveEvent(self, event):
        if self.drag_origin:
            origin, edge = self.drag_origin
            delta = event.position().x() - origin
            if self.dragged or abs(delta) >= 5:
                if not self.dragged:
                    self.set_follow(False)
                self.dragged = True
                self.edge = edge - int(delta / self.area().width() * self.span)
                self.update()

    def mouseReleaseEvent(self, event):
        if event.button() != Qt.MouseButton.LeftButton or self.drag_origin is None:
            return
        self.drag_origin = None
        if self.dragged:
            return
        x, y = event.position().x(), event.position().y()
        hit = min(self.hits, key=lambda h: hypot(h[0] - x, h[1] - y), default=None)
        if hit and hypot(hit[0] - x, hit[1] - y) < 10:
            self.select(hit[2], hit[3])
            self.picked.emit(hit[3])
        elif self.area().contains(QPointF(x, y)):
            self.select(self.right() - int((self.area().right() - x) / self.area().width() * self.span))

    def contextMenuEvent(self, event):
        menu = QMenu(self)
        menu.addAction("Zu Live", lambda: self.set_follow(True))
        menu.addAction("Zu Cursor", self.go_to_cursor).setEnabled(self.marker is not None)
        menu.addAction("Y-Achse automatisch", self.auto_axis)
        menu.addAction("Y-Achse einstellen", self.edit_axis)
        menu.addAction("Referenzlinie einstellen", self.edit_reference)
        menu.addAction("Referenzlinie entfernen", self.clear_reference)
        menu.exec(event.globalPos())

    def auto_axis(self):
        self.y_limits = None
        self.update()

    def edit_axis(self):
        minimum, ok = QInputDialog.getDouble(self, "Y-Achse", "Minimum", (self.y_limits or (0, 1))[0], -1e12, 1e12, 5)
        if ok:
            maximum, accepted = QInputDialog.getDouble(self, "Y-Achse", "Maximum", (self.y_limits or (0, 1))[1], -1e12, 1e12, 5)
            if accepted and maximum > minimum:
                self.y_limits = minimum, maximum
                self.update()

    def edit_reference(self):
        value, ok = QInputDialog.getDouble(self, "Referenzlinie", "Wert", self.reference_line or 0, -1e12, 1e12, 5)
        if ok:
            self.reference_line = value
            self.update()

    def clear_reference(self):
        self.reference_line = None
        self.update()
