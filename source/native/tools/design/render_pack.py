"""Shows a screen pack the way the car's screen program draws it (the PC build, build/dash-screen.exe), with
values sent as the app would, and saves the frame as a PNG. Used to check a look built by make_design_pack.py.

  python tools/design/render_pack.py <pack> <App> <out.png> '<json: {"models": {model: picture}, "texts": {model: text}}>'"""
import json
import os
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from PIL import Image

NATIVE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(NATIVE / "tests"))
from test_dash_screen import BINARY, PORTS, packet  # noqa: E402


def render(pack, app, out, models, texts):
    control, status, surface = PORTS.get(app, (42891, 42892, 1309))
    work = tempfile.mkdtemp(prefix="render_pack_")
    listen = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    listen.bind(("127.0.0.1", status))
    send = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    proc = subprocess.Popen([str(BINARY), "--app", app, "--pack", str(pack), "--port", str(control),
                             "--status", str(status), "--surface", str(surface)], env=dict(os.environ, SCREEN_FAKE_DIR=work))
    try:
        time.sleep(0.5)
        for _ in range(16):
            send.sendto(packet(1, 1, models, texts), ("127.0.0.1", control))
            time.sleep(0.05)
        time.sleep(0.3)
        frame = Path(work) / "frame.ppm"
        if not frame.is_file():
            raise SystemExit(f"the screen program drew nothing for {pack} (exit code {proc.poll()}); "
                             f"see {work} for its logs")
        Image.open(frame).convert("RGB").save(out)
    finally:
        send.sendto(packet(3, 0), ("127.0.0.1", control))
        try:
            proc.wait(5)
        except subprocess.TimeoutExpired:
            proc.kill()
        listen.close()
        send.close()


if __name__ == "__main__":
    pack, app, out, values = sys.argv[1:5]
    v = json.loads(values)
    render(Path(pack), app, out, {int(k): x for k, x in v.get("models", {}).items()},
           {int(k): x for k, x in v.get("texts", {}).items()})
    print(out)
