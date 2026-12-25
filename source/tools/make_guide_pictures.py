"""The installer pictures of docs/WINDOWS_GUIDE.md and docs/PHONE_GUIDE.md, from the real page (web/) with example values.

python -B tools/make_guide_pictures.py [name ...]      e.g. win-add app-add; no name: all of them

Not made here: the Bavarian app, Windows, Android and GitHub pictures. Needs Pillow and Playwright's Chromium.
"""
import functools, glob, http.server, json, os, subprocess, sys, tempfile, threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from PIL import Image

SRC = Path(__file__).resolve().parent.parent
OUT = SRC.parent / "docs" / "screenshots"
VERSION, ZIP = "v2.1.1", "ID6-App-Installer-diagnostics-2026-12-24_14-05-10.zip"


def looks(app):   # install.go appLooks
    if app == "MHDLive":
        return ["Classic", "V2"]
    d = SRC / "payload" / "looks" / app
    more = sorted(p.name for p in d.iterdir() if p.is_dir() and p.name != "Current" and not p.name.endswith("-noM")) if d.is_dir() else []
    return ["Current"] + more if more else []


APPS = json.loads((SRC / "apps.json").read_text(encoding="utf-8"))
APPS = [{"Name": a["name"], "Display": a["display"]["en"], "Looks": looks(a["name"])} for a in (APPS["apps"] if isinstance(APPS, dict) else APPS)]
BOOT = {"Agreed": True, "Apps": APPS, "DiagSections": [], "Language": "en", "Theme": "dark", "AppLanguage": "en",
        "Head": "169.254.199.119", "Password": ""}
CAR = {"Ready": True, "Installed": [], "Version": "NBTevo_Y24073J", "Display": "1280 × 480", "Resolution": "1280x480",
       "Result": "", "FreeMB": 1430, "TotalMB": 3277}
FIVE = ["MBoost", "MShift", "MCodes", "MTemps", "MService"]

# Steps, as page script. The page's own buttons and events are used, so a picture can only show what the page does.
ev = lambda kind, data: f"__ipcEvent({json.dumps(kind)},{json.dumps(data)});"
click = lambda sel: f"document.querySelector({json.dumps(sel)}).click();"
FOUND = ev("inspect", CAR)
ONCAR = ev("inspect", dict(CAR, Installed=FIVE))
DUSK = "sameLookApps().forEach(a=>setLook(a.Name,'Dusk'));setSameLook('Dusk');renderRows();"
ADD = lambda *names: "".join(f"choose({json.dumps(n)},'install',true);" for n in names)
PICK = "[...document.querySelectorAll('#look-sheet-cards .look-card')].find(c=>c.innerText.trim()==='Dusk').click();"
INSTALL = click("#action-install")
CONFIRMED = "state.fingerprint='x';"   # as after a real check
GO = INSTALL + click(".before-sheet .btn-primary")   # MShift asks for its rev range first
DONE = FOUND + DUSK + ADD(*FIVE) + GO + ev("install", dict(CAR, OfferRestart=True))
FIND = 'el("field-detected").append(new Option("169.254.21.3 via 169.254.10.2"));el("field-gateway").value="169.254.21.3";' \
       'el("field-version").value="NBTevo_Y24073J";el("field-password").value="";document.querySelector(\'[value="1280x480"]\').checked=true;el("advanced").open=true;'
row = lambda name: f'.app-row[title^="{name[1:]}"]'   # the page shows the plain name: MBoost is Boost

# name: (steps, red boxes); "a|b" is one box around both. Windows (w) and phone (p) share the steps.
SHOTS = {
    "risk": ("", ["#action-risk-agree"]),
    "find-car": ("", ["#action-find"]),
    "finding": ("window.goFindCar=()=>{};" + click("#action-find"), []),
    "found": (FOUND, ["#car-state"]),
    "same-look": (FOUND, ["#same-look"]),
    "look-picked": (FOUND + click("#same-look-btn") + PICK, [".look-card.on", "#look-sheet-ok"]),
    "m-branding-off": (FOUND + DUSK, ["label[for=m-branding]"]),
    "language": (FOUND + DUSK + "el('field-app-language').value='de';" + ev("langdone", {"Language": "de"}),
                 ["label[for=field-app-language]"]),
    "add": (FOUND + DUSK, {"w": [row("MBoost") + " button", row("MShift") + " button"], "p": [row("MBoost"), row("MShift")]}),
    "some-cars": (FOUND + DUSK + ADD(*FIVE), ["#some-rows"]),
    "one-look": (FOUND + "openLookSheet('MBoost');", []),
    "added": (FOUND + DUSK + ADD(*FIVE), ["#action-install"]),
    "mstrobe": (FOUND + ADD("MStrobe") + INSTALL, ["#field-mstrobe-car", ".before-sheet .btn-primary"]),
    "mshift": (FOUND + DUSK + ADD(*FIVE) + INSTALL, ["#field-mshift-rev", ".before-sheet .btn-primary"]),
    "tune": (FOUND + ADD("MGFlasher") + INSTALL + click("#field-tune-confirm"),
             ["label:has(#field-tune-confirm)", ".before-sheet .btn-primary"]),
    "installing": (FOUND + DUSK + ADD(*FIVE) + GO + ev("progress", {"Text": "Copying " + ", ".join(FIVE) + "…"}), []),
    "done": (DONE, ["#action-restart-now"]),
    "restart-yes": (DONE + CONFIRMED + click("#action-restart-now"), ["#modal-confirm"]),
    "restarted": (DONE + ev("restartidrive", {"Result": ""}), []),
    "locked": (ev("inspect", {"Problem": "locked", "Vars": {}, "Result": "SSH is off."}), ["#tell-go"]),
    "experts": (FIND, ["#field-password", "#resolution-list"]),
    "diagnostics": (ONCAR + DUSK, ["#action-open-diag"]),
    "diagnostics-box": (ONCAR + DUSK + "openDiagnostics();", ["#action-diagnostics"]),
    "diagnostics-send": (ONCAR + DUSK + "openDiagnostics();" + ev("diagnostics", {"File": ZIP}),
                         {"w": ["#action-diag-mail"], "p": ["#action-diag-show"]}),
    "on-your-car": (ONCAR + DUSK, {"w": [row("MBoost") + " button:nth-of-type(1)", row("MCodes") + " button:nth-of-type(2)"], "p": [row("MCodes")]}),
    "update-all": (ONCAR + DUSK + click("#update-all"), ["#update-all", "#action-install"]),
    "remove-all": (ONCAR + DUSK, ["#action-uninstall-all"]),
    "remove-all-yes": (ONCAR + DUSK + CONFIRMED + click("#action-uninstall-all"), ["#modal-confirm"]),
    "updates": (ONCAR + DUSK, ["#action-apps-check"]),
    "update-installer": (ev("launchercheck", {"Latest": "v2.2.0", "SizeMB": 720, "Using": VERSION}), ["#action-launcher-update"]),
    "get-apps": (ev("appscheck", {"State": "available", "Latest": VERSION, "SizeMB": 720, "Using": ""}), ["#action-apps-download"]),
    "downloading": (ev("appsprogress", {"Percent": 45}), ["#apps-bar"]),
    "downloaded": (ev("appsdone", {"Version": VERSION}), ["#apps-bar"]),
    "car-app-sheet": (ONCAR + DUSK + "openCarAppSheet('MCodes');", [".sheet-backdrop:last-child .btn:nth-of-type(2)"]),
}
ONLY = {"w": {"update-installer"}, "p": {"get-apps", "downloading", "downloaded", "car-app-sheet"}}
SIZE = {"w": (1180, 740, 1.25), "p": (360, 720, 2)}
TALL = {"found", "same-look", "m-branding-off", "language", "add", "some-cars", "added", "diagnostics", "on-your-car",
        "update-all", "remove-all", "updates", "experts", "look-picked", "one-look"}   # Windows: a taller window shows it whole

FRAME = "<!doctype html><title>WAIT</title><style>body{margin:0;overflow:hidden}iframe{border:0;display:block;width:100vw;height:100vh}</style><iframe src=%s></iframe>"
STUB = """<script>
localStorage.clear();
%(native)s for (const n of ["SetLanguage","SetTheme","CheckApps","AppVersions","UseAppVersion","DoAction","FindCar","PullDiagnostics","ShowDiagnostics","ClearRemembered"]) window["go"+n]=async()=>"";
window.goBootstrap=async()=>(%(boot)s);
addEventListener("error",e=>{parent.document.title="FAILED "+e.message});
addEventListener("load",()=>setTimeout(()=>{ %(steps)s
  setTimeout(()=>{ const marks=%(marks)s, all=marks.map(s=>{const n=document.querySelector(s); if(!n||!n.getClientRects().length) parent.document.title="FAILED no "+s; return n});
    if (all[0]) all[0].scrollIntoView({block:"nearest"});
    if (all[0]&&%(phone)s&&all[0].closest("#step-apps")) all[0].scrollIntoView({block:"center"});
    for (const n of all.filter(Boolean)) { const r=n.getBoundingClientRect(), d=document.createElement("div");
      d.style.cssText=`position:fixed;z-index:99999;pointer-events:none;left:${r.left-6}px;top:${r.top-6}px;width:${r.width+12}px;height:${r.height+12}px;box-sizing:border-box;border:3px solid #ff3b30;border-radius:11px;box-shadow:0 0 0 1px #0008`;
      document.body.append(d); }
    if (!parent.document.title.startsWith("FAILED")) parent.document.title="SHOWN";
  },500); },700));
</script>"""


def make(kind, name, port, chrome, site):
    steps, marks = SHOTS[name]
    if isinstance(marks, dict):
        marks = marks[kind]
    w, h, scale = SIZE[kind]
    if kind == "w" and name in TALL:
        h = 900
    if kind == "p":
        h = {"experts": 1130, "done": 800}.get(name, h)
    boot = dict(BOOT, Agreed=name != "risk")
    stub = STUB % {"native": "window.ID6Native={};" if kind == "p" else "", "boot": json.dumps(boot), "steps": steps,
                   "marks": json.dumps(marks), "phone": "true" if kind == "p" else "false"}
    page = (SRC / "web" / "index.html").read_text(encoding="utf-8").replace("<script", stub + "<script", 1)
    site[f"/{kind}-{name}-page.html"] = page.encode()
    site[f"/{kind}-{name}.html"] = (FRAME % f"{kind}-{name}-page.html").encode()
    out = OUT / ("windows" if kind == "w" else "phone") / f"{'win' if kind == 'w' else 'app'}-{name}.png"
    url = f"http://127.0.0.1:{port}/{kind}-{name}.html"
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        args = [chrome, "--headless=old", "--disable-gpu", "--hide-scrollbars", f"--user-data-dir={tmp}", f"--window-size={w},{h}",
                f"--force-device-scale-factor={scale}", "--virtual-time-budget=6000"]
        dom = subprocess.run(args + ["--dump-dom", url], capture_output=True, timeout=60).stdout.decode("utf-8", "replace")
        title = dom.split("<title>")[1].split("</title>")[0]
        if title != "SHOWN":
            return f"{kind}-{name}: {title}"
        shot = os.path.join(tmp, "s.png")
        subprocess.run(args + [f"--screenshot={shot}", url], capture_output=True, timeout=60)
        Image.open(shot).convert("RGB").quantize(255, dither=Image.Dither.NONE).save(out, optimize=True)
    return ""


def main():
    want = sys.argv[1:]
    chrome = sorted(glob.glob(os.path.expandvars(r"%LOCALAPPDATA%\ms-playwright\chromium-*\chrome-win\chrome.exe")))[-1]
    site = {}

    class Handler(http.server.SimpleHTTPRequestHandler):
        def do_GET(self):
            if self.path not in site:
                return super().do_GET()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.end_headers()
            self.wfile.write(site[self.path])

        def log_message(self, *args):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Handler, directory=str(SRC / "web")))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    jobs = [(k, n) for k, prefix in (("w", "win-"), ("p", "app-")) for n in SHOTS
            if n not in ONLY["p" if k == "w" else "w"] and (not want or prefix + n in want)]
    with ThreadPoolExecutor(6) as pool:
        bad = [r for r in pool.map(lambda j: make(*j, server.server_port, chrome, site), jobs) if r]
    print(len(jobs), "pictures,", len(bad), "failed", *bad, sep="\n")
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
