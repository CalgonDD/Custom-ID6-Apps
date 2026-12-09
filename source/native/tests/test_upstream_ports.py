"""Our loopback ports must not be ones upstream iDriveDeck (v0.7.20) uses, so both sets of apps can run on one car.
42861 is the exception: the diagnostic lease, the same protocol on both sides, shared on purpose so their gateway
turns are ordered across both (src/diagnostic_lease.h)."""
import pathlib, re, sys

UPSTREAM = {42860, 42862, 42863, 42864, 42865, 42866, 42871, 42872, 42873, 42874, 42875, 42876, 42877, 42878,
            42879, 42910, 42911, 42912, 42913, 42914, 56311}
SHARED = {42861}
SRC = pathlib.Path(__file__).resolve().parent.parent / "src"
# Airplay's 42879/42880 are set inside the separately built AirPlay receiver (not in this tree): not checked here.
SKIP = {"airplay_app.cpp"}

ports = {}
for path in sorted(SRC.rglob("*")):
    if path.suffix not in {".h", ".c", ".cpp"} or path.name in SKIP:
        continue
    text = re.sub(r"/\*.*?\*/|//[^\n]*", "", path.read_text(errors="ignore"), flags=re.S)
    for m in re.finditer(r"\b(\w*PORT\w*)\s*=\s*(\d{4,5})u?\b|#define\s+(\w*PORT\w*)\s+(\d{4,5})\b|"
                         r"\b(k\w*Port)\s*=\s*(\d{4,5})u?\b", text):
        name = m.group(1) or m.group(3) or m.group(5)
        value = int(m.group(2) or m.group(4) or m.group(6))
        ports.setdefault(value, set()).add(f"{path.name}:{name}")

bad = {p: n for p, n in ports.items() if p in UPSTREAM and p not in SHARED}
assert ports, "no ports found"
for p, n in sorted(bad.items()):
    print(f"port {p} ({', '.join(sorted(n))}) is also used by upstream iDriveDeck")

# iDrive list order (applicationWeight): none of ours may tie with an upstream app (or the order between the two
# would be undefined). Upstream uses 206-219 and 240-252; the Doom fork 220-223.
UPSTREAM_WEIGHTS = set(range(206, 220)) | set(range(240, 253))
weights = {}
for xml in sorted((SRC.parent / "plugin").glob("*.xml")):
    m = re.search(r'<pluginApp\b[^>]*\bapplicationWeight="(\d+)"', xml.read_text(errors="ignore"))
    if m:
        weights[xml.stem] = int(m.group(1))
tied = {a: w for a, w in weights.items() if w in UPSTREAM_WEIGHTS}
for a, w in sorted(tied.items()):
    print(f"{a} list weight {w} is also an upstream iDriveDeck app's")
assert weights, "no weights found"
print(f"upstream ports: {'FAILED' if bad or tied else 'ok'} ({len(ports)} ports, {len(weights)} weights checked)")
sys.exit(1 if bad or tied else 0)
