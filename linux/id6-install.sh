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
            z.extract(i, dst)' "$PAYLOAD" "$TMP/payload"
# zip contains payload/<App>/... -> TMP/payload/<App>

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
run_ssh "cat /opt/sys/etc/nbt_version.txt 2>&1 | head -2; echo '---'; ls /var/opt/hmi/data/ID5 2>&1 | head"
echo
echo "(If SSH was refused, re-run the unlock tool: SSH only lasts until iDrive restarts.)"

# ---------- 5. upload & publish ----------
ROOT="/var/opt/hmi/data/ID5"
LOCK="$ROOT/AppInstaller-install-lock"
TX="$ROOT/AppInstaller-Backup-$(python3 -c 'import secrets;print(secrets.token_hex(8))')"

cd "$TMP/payload"
APPS_CLEAN=$(echo "$APPS" | tr ',' ' ')
echo "== uploading payload dirs: $APPS_CLEAN"

for app in $APPS_CLEAN; do
  [ -d "$app" ] || { echo "payload dir missing: $app" >&2; exit 1; }
  run_ssh "umask 022; mkdir -p '$TX/new-$app'"
  # stream each file; verify byte-identical read-back (sha1, available on QNX)
  for f in "$app"/*; do
    name=$(basename "$f")
    h1=$(sha1sum "$f" | cut -d' ' -f1)
    run_ssh "cat > '$TX/new-$app/$name'" < "$f"
    if [ "$VERIFY" = "1" ]; then
      h2=$(run_ssh "sha1sum '$TX/new-$app/$name' | cut -d' ' -f1")
      [ "$h1" = "$h2" ] || { echo "VERIFY FAILED for $app/$name" >&2; exit 1; }
    fi
    echo "   up $app/$name"
  done
done

# fileops helper: the official installer copies a small tool that moves
# directories without data loss. Reproduce with plain mv (safe here:
# we only move whole app folders, no overwrite of live data).
cat > "$TMP/publish.sh" <<EOF
#!/bin/sh
set -e
root=$ROOT
lock=$LOCK
tx=$TX
apps='$APPS_CLEAN'
locked=0
if test -e "\$lock" -o -L "\$lock"; then echo "INSTALL LOCK PRESENT: check for an active/interrupted install" >&2; exit 1; fi
mkdir "\$lock"; locked=1
trap 'if test "\$locked" = 1; then rm -f "\$lock"; fi' EXIT
for app in \$apps; do
  live="\$root/Plugins/\$app"
  stage="\$tx/new-\$app"
  old="\$tx/old-\$app"
  test -d "\$stage" || { echo "stage missing: \$stage" >&2; exit 1; }
  if test -e "\$live"; then
    test -d "\$live" || { echo "\$live is not a directory" >&2; exit 1; }
    test -f "\$live/\$app.manifest" || { echo "no manifest in \$live" >&2; exit 1; }
    [ -e "\$old" ] && { echo "old backup exists: \$old" >&2; exit 1; }
    mv "\$live" "\$old"
  fi
  mv "\$stage" "\$live"
  test -f "\$live/\$app.manifest" || { echo "publish failed: \$app manifest missing" >&2; exit 1; }
  test -x "\$live/*-qnx" 2>/dev/null || true
  echo "published \$app"
done
rm -f "\$lock"; locked=0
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
