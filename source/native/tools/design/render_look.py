"""Pictures of a look's own pages with believable values, as the car's drawing program draws its screen files.

  python tools/design/render_look.py <output folder> <Look> [<Look> ...] [nom]
  -> <output folder>/<Look>[_noM].png: Shift, Boost / Temps, Launch (2560x960)
Needs the host programs (make build/dash-screen build/mshift-screen) and the values the apps send, written by the host
tests given a file name: build/test-dash-MTemps build/show_MTemps.bin, build/test-dash-MBoost build/show_MBoost.bin,
build/test-mlaunch build/show_MLaunch.bin. One render at a time (a lock folder): the programs use fixed ports."""
import os
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from PIL import Image

NATIVE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(NATIVE / "tests"))
import test_mapps_screen as t  # noqa: E402
import test_mshift_screen as ts  # noqa: E402


def sent(app):
    raw = (NATIVE / "build" / f"show_{app}.bin").read_bytes()
    w, at, models, texts = struct.unpack(f"<{len(raw) // 4}I", raw), 4, {}, {}
    for _ in range(w[3]):
        if w[at + 1] == 0:
            models[w[at]] = w[at + 2]; at += 3
        else:
            n = w[at + 2]; texts[w[at]] = raw[(at + 3) * 4:(at + 3) * 4 + n].decode("latin-1"); at += 3 + (n + 3) // 4
    return models, texts


def frame(app, pack, rpm=5260, kph=117, gear=3):
    d = tempfile.mkdtemp(prefix="look_"); env = dict(os.environ, SCREEN_FAKE_DIR=d)
    send = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    if app == "MShift":
        proc = subprocess.Popen([str(t.SHIFT), "--pack", str(pack)], env=env)
    else:
        proc = subprocess.Popen([str(t.DASH), "--app", app, "--pack", str(pack), "--port", str(t.CONTROL[app]), "--status", str(t.STATUS[app] + 20), "--surface", str(t.SURFACE[app]), "--demo-history"], env=env)   # a still: the look's history graphs drawn full
        models, texts = sent(app)
    time.sleep(0.6); end = time.monotonic() + 0.9
    while time.monotonic() < end:
        if app == "MShift":
            send.sendto(struct.pack("<Qii", 1, rpm, kph), ("127.0.0.1", ts.FRAME_PORT))
            send.sendto(f"show 10 0 1 {gear} 0".encode(), ("127.0.0.1", t.CONTROL[app]))
        else:
            send.sendto(t.packet(1, 1, models, texts), ("127.0.0.1", t.CONTROL[app]))
        time.sleep(0.05)
    time.sleep(0.2)
    im = Image.open(Path(d) / "frame.ppm").convert("RGB")
    send.sendto(b"quit" if app == "MShift" else t.packet(3, 0), ("127.0.0.1", t.CONTROL[app]))
    try:
        proc.wait(5)
    except Exception:
        proc.kill()
    return im


if __name__ == "__main__":
    out, nom = Path(sys.argv[1]), "-noM" if "nom" in sys.argv else ""
    lock = Path(tempfile.gettempdir()) / "id6_render_look.lock"
    for _ in range(600):
        try:
            lock.mkdir(); break
        except FileExistsError:
            if time.time() - lock.stat().st_mtime > 180:
                lock.rmdir()
            time.sleep(1)
    try:
        for look in [a for a in sys.argv[2:] if a != "nom"]:
            sheet = Image.new("RGB", (2560, 960))
            for k, app in enumerate(["MShift", "MBoost", "MTemps", "MLaunch"]):
                pak = NATIVE / "plugin" / "looks" / app / (look + nom) / f"{app}_screen.pak"
                if pak.is_file():
                    sheet.paste(frame(app, pak), ((k % 2) * 1280, (k // 2) * 480))
            sheet.save(out / f"{look}{nom.replace('-', '_')}.png"); print(out / f"{look}{nom.replace('-', '_')}.png")
    finally:
        lock.rmdir()
