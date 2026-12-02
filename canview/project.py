"""Versioned project files keep view configuration alongside the Core snapshot."""
import json
import os
from pathlib import Path
import tempfile


def save(path, core, view):
    path = Path(path)
    body = {"kind": "CANViewProject", "schemaVersion": 1, "core": core, "view": view}
    with tempfile.NamedTemporaryFile(mode="w", dir=path.parent, encoding="utf-8", delete=False) as handle:
        temp = handle.name
        try:
            json.dump(body, handle, ensure_ascii=False, allow_nan=False, indent=2)
            handle.write("\n")
        except Exception:
            handle.close()
            os.unlink(temp)
            raise
    try:
        os.replace(temp, path)
    except OSError:
        os.unlink(temp)
        raise


def read(path):
    path = Path(path)
    if path.stat().st_size > 2_000_000:
        raise ValueError("Projektdatei überschreitet 2 MB")
    data = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or data.get("kind") != "CANViewProject" or data.get("schemaVersion") != 1:
        raise ValueError("Unbekanntes CANView-Projektformat")
    if not isinstance(data.get("core"), dict) or not isinstance(data.get("view"), dict):
        raise ValueError("CANView-Projekt fehlt Core- oder Layoutdaten")
    return data


def plot_config(plot):
    return {"spanNs": plot.span, "axis": plot.y_limits, "reference": plot.reference_line}


def restore_plot(plot, config):
    if not isinstance(config, dict):
        return
    span = config.get("spanNs")
    if isinstance(span, int) and 10_000_000 <= span <= 300_000_000_000:
        plot.span = span
    limits = config.get("axis")
    if isinstance(limits, list) and len(limits) == 2 and all(isinstance(x, (int, float)) for x in limits) and -1e12 <= limits[0] < limits[1] <= 1e12:
        plot.y_limits = tuple(limits)
    elif limits is None:
        plot.y_limits = None
    reference = config.get("reference")
    if reference is None or isinstance(reference, (int, float)) and -1e12 <= reference <= 1e12:
        plot.reference_line = reference
    plot.set_follow(True)
