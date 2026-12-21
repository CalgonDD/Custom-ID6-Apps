#!/bin/bash
#
# ID6-Apps installer for Linux (replaces the Windows installer over ENET/Wi-Fi).
#
# What this does:
#   1. Verifies the car over ENET (port 6801) and enables temporary SSH
#      (the installer itself needs SSH enabled first, by the Bavarian SSH
#      client or another unlock tool that supports your firmware).
#   2. Uploads the chosen app payload from ID6-App-Files.zip to the head
#      unit and publishes it exactly the way the official installer does
#      (backup, lock, swap of MApps vs the five, verify, unlock).
#   3. Restarts iDrive.
#
# Prereqs:
#   - bash, curl, python3, ssh (sshpass optional but makes it smoother)
#   - a Linux laptop with an Ethernet port (or USB-Ethernet adapter)
#   - a BMW ENET cable (OBD-II <-> RJ45) OR the car's ENET over Wi-Fi
#   - the car's head unit is the NBT Evo ID6 with supported firmware
#     (source/installer-profiles.json)
#   - ignition ON, iDrive started, car parked
#   - root SSH password from the unlock tool (see below)
#
# Usage:
#   ./id6-install.sh --apps MShift,MBoost,MTemps,MLaunch,MStrobe \
#       [--head 169.254.199.119] [--rootpw '...'] \
#       [--payload id6-app-files.zip] [--screen 1280x480] \
#       [--restart] [--no-verify]
#
# How to get the root SSH password on Linux (no Windows needed):
#   The Bavarian tool has a web app: https://ssh.bavarian-aa.uk
#   Open it on a phone or on this laptop (any browser), connect to the car
#   over the ENET cable, and it will enable SSH and hand you the root
#   password. (The Android installer APK from the release page does the
#   same thing on a phone. There is no Windows-free desktop unlock tool,
#   which is why this script pairs with the phone/browser unlock step.)
#
# Notes:
#   - The head unit's SSH is QNX: only very old algorithms work
#     (ssh-rsa host keys, 3des/aes cbc, hmac-sha1). OpenSSH >= 9.x
#     disables some of them by default; this script passes them explicitly.
#   - If your distro's ssh rejects ssh-rsa host keys ("server host key
#     verification failed"), add   HostKeyAlgorithms +ssh-rsa
#   and   PubkeyAcceptedAlgorithms +ssh-rsa to your config or env.

set -euo pipefail

# ---------- defaults / args ----------
HEAD="169.254.199.119"
ROOTPW=""
PAYLOAD=""
APPS=""
SCREEN="1280x480"
RESTART=0
VERIFY=1

while [ $# -gt 0 ]; do
  case "$1" in
    --head)    HEAD="$2"; shift 2 ;;
    --rootpw)  ROOTPW="$2"; shift 2 ;;
    --payload) PAYLOAD="$2"; shift 2 ;;
    --apps)    APPS="$2"; shift 2 ;;
    --screen)  SCREEN="$2"; shift 2 ;;
    --restart) RESTART=1; shift ;;
    --no-verify) VERIFY=0; shift ;;
    --force)   FORCE=1; shift ;;
    -h|--help) grep -n '^#' "$0" | sed -n '1,150p' | cut -d: -f2-; exit 0 ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done

[ -n "$APPS" ]    || { echo "need --apps"      >&2; exit 2; }
[ -n "$PAYLOAD" ] || { echo "need --payload"    >&2; exit 2; }

# MApps exclusion: the official installer refuses to mix MApps with any of
# its five constituent apps in one run (MApps contains MShift, MBoost,
# MTemps, MLaunch, MStrobe; installing both sets would duplicate them in
# iDrive). Pick one side only:
#   --apps MApps
#   --apps MShift,MBoost,MTemps,MLaunch,MStrobe
# Settings are shared between the two, so a later swap keeps them.
FIVE="MShift MBoost MTemps MLaunch MStrobe"
has_mapps=0; has_five=0
for a in $(echo "$APPS" | tr ',' ' '); do
  if [ "$a" = "MApps" ]; then has_mapps=1; fi
  case " MShift MBoost MTemps MLaunch MStrobe " in
    *" $a "*) has_five=1 ;;
  esac
done
if [ "$has_mapps" = "1" ] && [ "$has_five" = "1" ]; then
  echo "ERROR: MApps and its constituent apps cannot be installed together." >&2
  echo "MApps contains MShift, MBoost, MTemps, MLaunch and MStrobe." >&2
  echo "Install MApps alone, or the five alone (matching the official installer's rule)." >&2
  exit 2
fi

SSH_OPTS="-o StrictHostKeyChecking=accept-new -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR \
  -o PubkeyAcceptedAlgorithms=+ssh-rsa -o HostKeyAlgorithms=+ssh-rsa"

# ---------- 0. local checks ----------
for c in curl python3 ssh; do command -v "$c" >/dev/null || { echo "missing: $c" >&2; exit 1; }; done
[ -f "$PAYLOAD" ] || { echo "payload not found: $PAYLOAD" >&2; exit 1; }

# ---------- 1. check the car's ENET gateway ----------
echo "== ENET check: gateway $HEAD:6801"
if timeout 3 curl -s -o /dev/null "http://$HEAD:6801/"; then
  echo "   gateway reachable."
else
  echo "WARNING: $HEAD:6801 not reachable. Check ENET cable/Wi-Fi, ignition, iDrive."
  echo "If the gateway IP differs, pass --head <ip>."
fi

# ---------- 2. payload ----------
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
echo "== extracting payload"
python3 -c 'import sys, zipfile, os
src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)
with zipfile.ZipFile(src) as z:
    for i in z.infolist():
        if i.filename.startswith("payload/"):
            z.extract(i, dst)' "$PAYLOAD" "$TMP/extract"
# The release zip's entries start with "payload/", so extract() yields
# <extract>/payload/<App>. Resolve either layout so the upload loop below
# can simply cd into the directory that holds the <App> folders:
if [ -d "$TMP/extract/payload/$(echo "$APPS" | cut -d, -f1)" ]; then
  PAYLOAD_DIR="$TMP/extract/payload"
else
  PAYLOAD_DIR="$TMP/extract"
fi

# Verify every extracted file against the release's signed file list
# (SHA256SUMS.json, which is itself covered by the release's .sig).
# This protects against a damaged or tampered download.
echo "== verifying payload against SHA256SUMS.json"
# The release ships SHA256SUMS.json (itself covered by the release's .sig);
# checking every payload file against it protects against a damaged or
# tampered download.
RELEASE_TAG=""
# Auto-detect the release tag: the SHA256SUMS.json is downloaded per
# release; try the payload zip's version metadata if present, else use
# the latest known release (bump this when a new release ships).
EMBEDDED_TAG=$(python3 - "$PAYLOAD" 2>/dev/null <<'PY2'
import sys, zipfile, json
try:
    with zipfile.ZipFile(sys.argv[1]) as z:
        for n in z.namelist():
            if n.split("/")[-1] == "ID6-App-Files.json":
                d = json.loads(z.read(n))
                for k in ("release", "tag", "version"):
                    v = d.get(k, "")
                    if isinstance(v, str) and v:
                        print(v)
                        sys.exit(0)
except Exception:
    pass
PY2
)
[ -n "$EMBEDDED_TAG" ] && RELEASE_TAG="$EMBEDDED_TAG"
[ -z "$RELEASE_TAG" ] && RELEASE_TAG="v2.0.1"
SHA_URL="https://github.com/CalgonDD/Custom-ID6-Apps/releases/download/${RELEASE_TAG}/SHA256SUMS.json"
SHA_JSON=$(curl -sL "$SHA_URL" 2>/dev/null || true)
if [ -z "$SHA_JSON" ]; then
  echo "WARNING: could not download $SHA_URL"
  echo "Re-run with a network connection to get the full guarantee,"
  echo "or pass --force to continue without the check."
  if [ "${FORCE:-0}" != "1" ]; then
    exit 1
  fi
else
  BAD=$(python3 - "$SHA_JSON" "$PAYLOAD_DIR" <<'PYV'
import sys, json, os, hashlib
sha = json.loads(sys.argv[1])
root = sys.argv[2]
bad = 0
prefix = ""
# SHA256SUMS.json keys are repo-relative ("payload/..."); the extracted
# tree may live in <root>/payload/<App> or flat. Probe to pick.
probe = "payload/Airplay/Airplay.manifest"
if os.path.exists(os.path.join(root, probe)):
    prefix = ""
elif os.path.exists(os.path.join(root, "payload", probe)):
    prefix = "payload/"
for rel, expected in sha.items():
    if not rel.startswith("payload/"):
        continue
    # key "payload/X" maps to <root>/X when the tree is flat, or
    # <root>/payload/X when it is nested (both layouts can occur)
    path = os.path.join(root, rel[len("payload/"):])
    if not os.path.exists(path):
        alt = os.path.join(root, rel)
        if os.path.exists(alt):
            path = alt
        else:
            print(f"MISSING  {rel}", file=sys.stderr)
            bad += 1
            continue
    if not os.path.exists(path):
        print(f"MISSING  {rel}", file=sys.stderr)
        bad += 1
        continue
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    if h.hexdigest() != expected:
        print(f"MISMATCH {rel}", file=sys.stderr)
        bad += 1
print(bad)
PYV
) || BAD=999
  if [ "$BAD" != "0" ]; then
    cat "$TMP/verify-stderr.txt" >&2
    echo "ERROR: payload verification failed ($BAD file(s))." >&2
    echo "Re-download ID6-App-Files.zip and try again." >&2
    exit 1
  fi
  echo "All payload files match SHA256SUMS.json."
fi

# ---------- 3. root password ----------
# Default: the community root password (commonly shared for these units).
# Override with --rootpw if your unlock tool gives a different one.
if [ -z "$ROOTPW" ]; then
  ROOTPW='ts&SK412'
  echo "Using default root password (override with --rootpw)."
  if ! command -v sshpass >/dev/null; then
    echo "(sshpass not installed; ssh will prompt per command. 'sudo apt install sshpass' for smoother runs)"
  fi
fi

run_ssh() { # run_ssh <remote-command> [stdin-file]
  if command -v sshpass >/dev/null; then
    if [ -n "${3:-}" ]; then
      sshpass -p "$ROOTPW" ssh $SSH_OPTS root@"$HEAD" "$1" < "$3"
    else
      sshpass -p "$ROOTPW" ssh $SSH_OPTS root@"$HEAD" "$1"
    fi
  else
    if [ -n "${3:-}" ]; then ssh $SSH_OPTS root@"$HEAD" "$1" < "$3"; else ssh $SSH_OPTS root@"$HEAD" "$1"; fi
  fi
}

# ---------- 4. preflight over SSH ----------
echo "== SSH preflight"
run_ssh "cat /opt/sys/etc/nbt_version.txt 2>&1 | sed -n '1,2p'; echo '---'; ls /var/opt/hmi/data/ID5 2>&1 | sed -n '1,10p'"
echo
echo "(If SSH was refused, re-run the unlock tool: SSH only lasts until iDrive restarts.)"

# ---------- 4b. firmware gate (matches the official installer's rule) ----------
# The official installer reads /opt/sys/etc/nbt_version.txt and refuses
# firmwares not in source/installer-profiles.json. Do the same: if the
# car's version is not in the supported list, abort before touching anything.
# (Wider screens, e.g. G12/F13 1440x540, are also covered: those cars run
# a different firmware than the 1280x480 default, and their XML layouts
# are rescaled by the official installer — this script ships the 1280x480
# payload, so refuse anything not on the tested list.)
PROFILES_JSON=$(curl -sL https://raw.githubusercontent.com/CalgonDD/Custom-ID6-Apps/main/source/installer-profiles.json 2>/dev/null || true)
if [ -z "$PROFILES_JSON" ]; then
  echo "WARNING: could not download installer-profiles.json; skipping the firmware gate."
  echo "The official installer refuses unknown firmware. Check your version manually against"
  echo "https://github.com/CalgonDD/Custom-ID6-Apps/blob/main/source/installer-profiles.json"
  echo "and re-run with --force to continue."
  if [ "${FORCE:-0}" != "1" ]; then
    echo "(pass --force to override this check at your own risk)"
    exit 1
  fi
else
  FW=$(run_ssh "cat /opt/sys/etc/nbt_version.txt 2>/dev/null | sed -n '1p'" | tr -d '\r' | tr -d '\n' | tr -d '[:space:]')
  if [ -z "$FW" ]; then
    echo "ERROR: could not read the head unit's firmware version (/opt/sys/etc/nbt_version.txt)." >&2
    echo "Cannot verify compatibility; aborting." >&2
    exit 1
  fi
  # installer-profiles.json is a dict: firmware -> {app, core, ...}
  SUPPORTED=$(echo "$PROFILES_JSON" | python3 -c '
import sys, json
d = json.load(sys.stdin)
for fw in d:
    print(fw)
' 2>/dev/null)
  if ! echo "$SUPPORTED" | grep -qxF "$FW"; then
    echo "ERROR: firmware '$FW' is not in installer-profiles.json." >&2
    echo "The official installer would refuse to install. Stopping." >&2
    echo "Supported versions:" >&2
    echo "$SUPPORTED" | sed 's/^/  /' >&2
    exit 1
  fi
  echo "Firmware $FW is supported."
fi

# ---------- 5. upload & publish ----------
ROOT="/var/opt/hmi/data/ID5"
LOCK="$ROOT/AppInstaller-install-lock"
TX="$ROOT/AppInstaller-Backup-$(python3 -c 'import secrets;print(secrets.token_hex(8))')"

cd "$PAYLOAD_DIR"
APPS_CLEAN=$(echo "$APPS" | tr ',' ' ')
echo "== uploading payload dirs: $APPS_CLEAN"

for app in $APPS_CLEAN; do
  [ -d "$app" ] || { echo "payload dir missing: $app" >&2; exit 1; }
  run_ssh "umask 022; mkdir -p '$TX/new-$app'"
  # stream each file; verify byte-identical read-back
  # (use cksum — POSIX, present on QNX — rather than sha1sum, which
  # the head unit's shell may not have)
  for f in "$app"/*; do
    name=$(basename "$f")
    h1=$(cksum "$f" | cut -d' ' -f1-2)
    run_ssh "cat > '$TX/new-$app/$name'" < "$f"
    if [ "$VERIFY" = "1" ]; then
      h2=$(run_ssh "cksum '$TX/new-$app/$name'" | cut -d' ' -f1-2)
      [ "$h1" = "$h2" ] || { echo "VERIFY FAILED for $app/$name" >&2; exit 1; }
    fi
    # The worker binary and its -qnx extras must be executable on the
    # head unit, or iDrive loads the plugin but the app page stays empty
    # or hangs (QNX does not run non-executable files).
    case "$name" in
      *-qnx) run_ssh "chmod 755 '$TX/new-$app/$name'" ;;
    esac
    echo "   up $app/$name"
  done
done

# fileops helper: the official installer copies a small tool that moves
# directories without data loss. Reproduce with plain mv (safe here:
# we only move whole app folders, no overwrite of live data).
#
# Also enforces the official installer's displacement rules:
#   - MApps and its five (MShift, MBoost, MTemps, MLaunch, MStrobe) are
#     never live together: whatever set is installed but not selected is
#     moved aside into this transaction's backup folder.
#   - BM3 and MGFlasher are mutually exclusive: the non-selected one is
#     moved aside the same way.
# (Both sets share their settings files, so a later swap keeps them.)
cat > "$TMP/publish.sh" <<EOF
#!/bin/sh
set -e
root=$ROOT
lock=$LOCK
tx=$TX
apps='$APPS_CLEAN'
mapps='$([ $(echo "$APPS_CLEAN" | tr ' ' '\n' | grep -cx MApps) -eq 1 ] && echo 1 || echo 0)'
bm3sel='$([ $(echo "$APPS_CLEAN" | tr ' ' '\n' | grep -cx BM3) -eq 1 ] && echo 1 || echo 0)'
mgfsel='$([ $(echo "$APPS_CLEAN" | tr ' ' '\n' | grep -cx MGFlasher) -eq 1 ] && echo 1 || echo 0)'
FIVELIST='MShift MBoost MTemps MLaunch MStrobe'
locked=0
fail() { echo "\$1" >&2; exit 1; }
if test -e "\$lock" -o -L "\$lock"; then echo "INSTALL LOCK PRESENT: check for an active/interrupted install" >&2; exit 1; fi
mkdir "\$lock"; locked=1
trap 'if test "\$locked" = 1; then rm -rf "\$lock" 2>/dev/null || echo "WARNING: install lock could not be removed (rm -rf "\$lock" by hand, or clear it with the official installer); iDrive may refuse the next install until it is." >&2; fi' EXIT
for app in \$apps; do
  live="\$root/Plugins/\$app"
  stage="\$tx/new-\$app"
  old="\$tx/old-\$app"
  test -d "\$stage" || fail "stage missing: \$stage"
  if test -e "\$live"; then
    test -d "\$live" || fail "\$live is not a directory"
    test -f "\$live/\$app.manifest" || fail "no manifest in \$live"
    [ -e "\$old" ] && fail "old backup exists: \$old"
    mv "\$live" "\$old" || fail "could not back up \$app"
  fi
  mv "\$stage" "\$live" || fail "could not publish \$app"
  test -f "\$live/\$app.manifest" || fail "published \$app is missing its manifest"
  echo "published \$app"
done
# Displacement: move the conflicting installed set aside (backup kept).
if test "\$mapps" = 1; then
  for app in \$FIVELIST; do
    live="\$root/Plugins/\$app"; old="\$tx/old-\$app"
    if test -e "\$live"; then
      test -d "\$live" || fail "\$live is not a directory (MApps displacement)"
      [ -e "\$old" ] && fail "old backup exists: \$old"
      mv "\$live" "\$old" || fail "could not displace \$app for MApps"
      echo "displaced \$app (MApps selected)"
    fi
  done
fi
for app in \$FIVELIST; do
  if test -e "\$root/Plugins/\$app" && [ "\$mapps" = 0 ]; then
    : # one of the five is selected: MApps displacement
    live="\$root/Plugins/MApps"; old="\$tx/old-MApps"
    if test -e "\$live"; then
      test -d "\$live" || fail "\$live is not a directory (five-apps displacement)"
      [ -e "\$old" ] && fail "old backup exists: \$old"
      mv "\$live" "\$old" || fail "could not displace MApps"
      echo "displaced MApps (\$app selected)"
      break
    fi
  fi
done
if test "\$bm3sel" = 1 && test -e "\$root/Plugins/MGFlasher"; then
  live="\$root/Plugins/MGFlasher"; old="\$tx/old-MGFlasher"
  test -d "\$live" || fail "\$live is not a directory"
  [ -e "\$old" ] && fail "old backup exists: \$old"
  mv "\$live" "\$old" || fail "could not displace MGFlasher for BM3"
  echo "displaced MGFlasher (BM3 selected)"
fi
if test "\$mgfsel" = 1 && test -e "\$root/Plugins/BM3"; then
  live="\$root/Plugins/BM3"; old="\$tx/old-BM3"
  test -d "\$live" || fail "\$live is not a directory"
  [ -e "\$old" ] && fail "old backup exists: \$old"
  mv "\$live" "\$old" || fail "could not displace BM3 for MGFlasher"
  echo "displaced BM3 (MGFlasher selected)"
fi
rm -rf "\$lock"; locked=0
echo "DONE: $APPS_CLEAN"
EOF

echo "== publishing"
run_ssh "cat > '$TX/publish.sh'" < "$TMP/publish.sh"
run_ssh "sh '$TX/publish.sh'"

# ---------- 6. verify ----------
if [ "$VERIFY" = "1" ]; then
  echo "== verify"
  for app in $APPS_CLEAN; do
    run_ssh "test -f '$ROOT/Plugins/$app/$app.manifest' && echo 'OK $app'"
  done
fi

# ---------- 7. restart iDrive ----------
if [ "$RESTART" = "1" ]; then
  echo "== restarting iDrive"
  run_ssh "LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib:/lib/graphics/omap5430 \
    GRAPHICS_ROOT=/lib/graphics/omap5430 \
    /opt/car/bin/OnOffDSICommander appreset >/dev/null 2>&1 </dev/null; echo restart-rc=\$?"
fi

echo
echo "== done."
echo "Apps live under: $ROOT/Plugins/"
echo "If you did NOT pass --restart: hold the iDrive knob for ~30 s (parked) to restart iDrive,"
echo "then open the apps from My Vehicle."
echo "Backups are kept in: $TX  (old-<App> folders)."
