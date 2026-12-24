"""Runs the design export in a hidden browser (tools/design/serve.py must be running).

  python tools/design/headless.py <port> <App> <Look> [nom] [top=5000]
Needs a Chromium (CHROME env, or Playwright's download). Exit 1 with the page's log when the export failed."""
import glob
import os
import re
import subprocess
import sys
import tempfile

port, app, look, *rest = sys.argv[1:]
chrome = os.environ.get("CHROME") or sorted(glob.glob(os.path.expandvars(r"%LOCALAPPDATA%\ms-playwright\chromium-*\chrome-win\chrome.exe")))[-1]
url = f"http://127.0.0.1:{port}/tool/export.html?app={app}&look={look}" + ("&nom=1" if "nom" in rest else "") + "".join("&" + r for r in rest if r.startswith("top="))
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as own:   # its own profile: several exports can run at once
    dom = subprocess.run([chrome, "--headless=new", "--disable-gpu", "--no-first-run", f"--user-data-dir={own}",
                          "--virtual-time-budget=600000", "--dump-dom", url],
                         capture_output=True, text=True, encoding="utf8", errors="replace", timeout=900).stdout
log = re.search(r'<pre id="log">(.*?)</pre>', dom, re.S)
ok = "<title>Design export done</title>" in dom
print(f"{app} {look} {' '.join(rest)}: " + (log.group(1).strip().splitlines()[-1] if log else "no page") if ok else (log.group(1) if log else dom[:2000]))
sys.exit(0 if ok else 1)
