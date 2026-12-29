"""Serves a design kit and this export tool to a browser, and saves what the export posts back.

  python tools/design/serve.py <design source folder> <output folder> [port]

  GET  /design/<file>   the design's own files (kit.js, pages*.js, pictures)
  GET  /tool/<file>     this folder (export.html, export.js, apps/<App>.js)
  POST /out/<name>      saved as <output folder>/<name>
Open http://127.0.0.1:<port>/tool/export.html?app=MTemps (add &nom=1 for the version without M branding).
Then run tools/make_design_pack.py on the output folder."""
import http.server
import re
import sys
from pathlib import Path

DESIGN, OUT = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
TOOL = Path(__file__).resolve().parent
PORT = int(sys.argv[3]) if len(sys.argv) > 3 else 8790
TYPES = {".js": "text/javascript", ".html": "text/html", ".png": "image/png", ".svg": "image/svg+xml", ".json": "application/json"}


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        path = self.path.split("?")[0]
        root, _, rest = path.lstrip("/").partition("/")
        base = {"design": DESIGN, "tool": TOOL}.get(root)
        file = (base / rest).resolve() if base else None
        if not file or base not in file.parents or not file.is_file():
            self.send_error(404, f"not found: {path}")
            return
        self.send_response(200)
        self.send_header("Content-Type", TYPES.get(file.suffix, "application/octet-stream"))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(file.read_bytes())

    def do_POST(self):
        name = re.sub(r"[^\w.\-]+", "_", self.path.split("/out/", 1)[-1])[:120]
        size = int(self.headers.get("content-length", 0))
        if not self.path.startswith("/out/") or not name or size > 50_000_000:
            self.send_error(400, f"bad save: {self.path} ({size} bytes)")
            return
        top = re.search(r"[?&]top=(\d{4})\b", self.headers.get("Referer", ""))   # MShift rev range: its own folder
        out = OUT / f"top{top.group(1)}" if top else OUT
        out.mkdir(parents=True, exist_ok=True)
        (out / name).write_bytes(self.rfile.read(size))
        self.send_response(200)
        self.end_headers()

    def log_message(self, *args):
        pass


print(f"design {DESIGN}\noutput {OUT}\nhttp://127.0.0.1:{PORT}/tool/export.html?app=MTemps", flush=True)
http.server.ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
