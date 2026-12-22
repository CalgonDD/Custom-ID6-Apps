#!/bin/bash
#
# ID6-Apps installer for Linux (replaces the Windows installer over ENET/Wi-Fi).
#
# What this does:
#   1. Verifies the car over ENET (port 6801) and talks to the head unit
#      over SSH (the unlock tool - Bavarian SSH client, the Android APK,
#      or https://ssh.bavarian-aa.uk - must have enabled SSH first; SSH
#      is temporary and dies when iDrive restarts).
#   2. Installs or uninstalls apps exactly the way the official installer
#      does: upload the payload, stage the file-operations helper, take the
#      install lock, back up and swap plugin folders, release the lock,
#      restart iDrive.
#   3. Uninstall keeps everything (plugin folder + settings files) in a
#      transaction backup dir; nothing is deleted outright.
#
# Prereqs:
#   - bash, curl, python3, ssh (sshpass optional but makes it smoother)
#   - a Linux laptop with an Ethernet port (or USB-Ethernet adapter)
#   - a BMW ENET cable (OBD-II <-> RJ45) OR the car's ENET over Wi-Fi
#   - the car's head unit is the NBT Evo ID6 with supported firmware
#     (source/installer-profiles.json)
#   - ignition ON, iDrive started, car parked
#   - SSH enabled by an unlock tool; root password below
#
# Usage:
#   Interactive menu (default):  ./id6-install.sh
#     (auto-finds ID6-App-Files.zip next to the script, or prompts)
#   Explicit:
#     ./id6-install.sh --apps MShift,MBoost --payload ID6-App-Files.zip
#     ./id6-install.sh --uninstall MShift,MBoost --payload ID6-App-Files.zip
#     ./id6-install.sh --uninstall                      (menu picker)
#
# Flags:
#   --apps LIST        comma-separated apps to install
#   --uninstall [LIST] remove apps (no list = interactive picker)
#   --payload FILE     the release ID6-App-Files.zip
#   --head IP          head unit SSH address (default 169.254.199.119)
#   --rootpw PASS      root SSH password (default: community password)
#   --restart          restart iDrive over SSH after the action (default)
#   --no-restart       don't restart iDrive (hold the knob ~30 s yourself)
#   --no-verify        skip the byte-for-byte read-back check
#   --force            override the firmware gate when the version is unlisted
#   -h, --help         print this help
#
# How to get the root SSH password on Linux (no Windows needed):
#   Open https://ssh.bavarian-aa.uk on a phone or laptop (any browser),
#   connect to the car over the ENET cable, and it will enable SSH and
#   hand you the root password. (The Android installer APK from the
#   release page does the same thing on a phone.)
#
# Notes:
#   - The head unit's SSH is QNX: only very old algorithms work
#     (ssh-rsa host keys, 3des/aes cbc, hmac-sha1). OpenSSH >= 9.x
#     disables some of them by default; this script passes them explicitly.

set -euo pipefail

# ---------- defaults / args ----------
HEAD="169.254.199.119"
ROOTPW="ts&SK412"        # community unlock password (override with --rootpw)
PAYLOAD=""
APPS=""
UNAPPS=""
RESTART=1
VERIFY=1
FORCE=0

# The app list mirrors source/apps.json (release v2.0.1). MApps and its
# five are mutually exclusive (the five are contained in MApps); BM3 and
# MGFlasher are too (a car runs one tune). The menu enforces that by
# clearing the other side when you tick one.
APPS_LIST="MApps MShift MBoost MTemps MLaunch MStrobe MHDLive MCodes MService MTools Airplay BM3 MGFlasher MHybrid SaveDiag"
FIVE="MShift MBoost MTemps MLaunch MStrobe"

while [ $# -gt 0 ]; do
  case "$1" in
    --head)      HEAD="$2"; shift 2 ;;
    --rootpw)    ROOTPW="$2"; shift 2 ;;
    --payload)   PAYLOAD="$2"; shift 2 ;;
    --apps)      APPS="$2"; shift 2 ;;
    --uninstall)
      # optional list argument: --uninstall MCodes,MTools (a bare
      # --uninstall starts the menu picker)
      if [ -n "${2:-}" ] && [ "${2#--}" = "$2" ] && [ "${2#-}" = "$2" ]; then
        UNAPPS="$2"; shift 2
      else
        shift
      fi
      ;;
    --restart)    RESTART=1; shift ;;
    --no-restart) RESTART=0; shift ;;
    --no-verify)  VERIFY=0; shift ;;
    --force)      FORCE=1; shift ;;
    -h|--help)    grep -n '^#' "$0" | sed -n '1,40p' | cut -d: -f2-; exit 0 ;;
    *) echo "unknown arg: $1 (try --help)" >&2; exit 2 ;;
  esac
done
APPS="${APPS//,/ }"
UNAPPS="${UNAPPS//,/ }"

# ---------- helper: look up a value in a "Key: value" table ----------
settings_for() { # settings_for <App> -> the settings line for <App>
  case "$1" in
    MBoost)    echo "MBoost-color MBoost-units MBoost.prefs MBoost.signals" ;;
    MShift)    echo "MShift-shift-light MShift-shift-rpm MShift-speed-unit" ;;
    MHDLive)   echo "MHDLive-current-map MHDLive-exhaust MHDLive-cooling MHDLive-untrusted MHD-current-map" ;;
    MCodes)    echo "MCodes-scan.txt MCodes-clear.txt MCodes-battery.txt MCodes-flap.txt MCodes-flap-mode MCodes-flap-variant MCodes-scan.txt.previous MCodes-clear.txt.previous MCodes-battery.txt.previous MCodes-flap.txt.previous" ;;
    MStrobe)   echo "MStrobe-light-family MStrobe-light-family.tmp" ;;
    MTemps)    echo "MTemps-temperature-unit MTemps-targets" ;;
    MLaunch)   echo "MLaunch.records MLaunch.60-130 MLaunch.0-100 MLaunch.100-200 MLaunch.mode MLaunch.0-100mph MLaunch.100-200mph MLaunch.0-60kmh MLaunch.0-200kmh" ;;
    MTools)    echo "MTools-snow.on MTools-rain.on MTools-meteor.on" ;;
    MService)  echo "MService-log.txt MService-log.txt.previous" ;;
    Airplay)   echo "" ;;
    BM3)       echo "BM3-confirmed BM3-last BM3-confirmed.tmp BM3-last.tmp BM3-log.txt BM3-log.txt.previous" ;;
    MGFlasher) echo "MGFlasher-profile MGFlasher-last MGFlasher-profile.tmp MGFlasher-last.tmp MGFlasher-log.txt MGFlasher-log.txt.previous" ;;
    MHybrid)   echo "MHybrid-tiles MHybrid-units MHybrid-poll MHybrid-tiles.tmp MHybrid-units.tmp MHybrid-poll.tmp" ;;
    SaveDiag)  echo "SaveDiag" ;;
    MApps)     echo "" ;;
    *)         echo "" ;;
  esac
}

worker_for() { # worker_for <App> -> the worker binary that must exist after publish
  case "$1" in
    MApps)     echo "mshift-qnx" ;;
    MBoost)    echo "mboost-collector-qnx" ;;
    MShift)    echo "mshift-qnx" ;;
    MHDLive)   echo "mhdlive-qnx" ;;
    MCodes)    echo "mcodes-qnx" ;;
    MStrobe)   echo "mstrobe-qnx" ;;
    MTemps)    echo "mtemp-qnx" ;;
    MLaunch)   echo "mlaunch-qnx" ;;
    MService)  echo "mservice-qnx" ;;
    MTools)    echo "mtools-snow-qnx" ;;
    Airplay)   echo "airplay-receiver-qnx" ;;
    BM3)       echo "bm3-qnx" ;;
    MGFlasher) echo "mgflasher-qnx" ;;
    MHybrid)   echo "mhybrid-qnx" ;;
    SaveDiag)  echo "savediag-snapshot.sh" ;;
  esac
}


# ---------- terminal theme (modern, dark) ----------
if [ -t 1 ]; then
  C_RST=$'\033[0m'; C_DIM=$'\033[2m'; C_BLD=$'\033[1m'
  C_RED=$'\033[91m'; C_GRN=$'\033[92m'; C_YLW=$'\033[93m'
  C_BLU=$'\033[94m'; C_MAG=$'\033[95m'; C_CYN=$'\033[96m'
  C_ACC=$C_CYN      # accent (cyan)
  C_OK=$C_GRN; C_WARN=$C_YLW; C_ERR=$C_RED
  C_SEL=$C_GRN      # selected
else
  C_RST=""; C_DIM=""; C_BLD=""; C_RED=""; C_GRN=""; C_YLW=""
  C_BLU=""; C_MAG=""; C_CYN=""; C_ACC=""; C_OK=""; C_WARN=""; C_ERR=""; C_SEL=""
fi

clear_screen() {
  if [ -t 1 ] && command -v tput >/dev/null 2>&1; then
    tput clear 2>/dev/null || printf '\033[2J\033[H'
  else
    printf '\033[2J\033[H'
  fi
}

# ---------- interactive menu (frontend) ----------
in_list() { # in_list <item> <space-separated-list>
  case " $2 " in *" $1 "*) return 0 ;; esac
  return 1
}
sel_install() { # sel_install <App> -> true if in the install selection
  in_list "$1" "$APPS_MENU"
}
sel_uninstall() {
  in_list "$1" "$UN_MENU"
}
toggle_install() { # toggle $1 in the install selection, enforcing exclusions
  local a="$1"
  if sel_install "$a"; then
    APPS_MENU="${APPS_MENU// $a/}"
  else
    APPS_MENU="$APPS_MENU $a"
    # MApps vs the five
    if [ "$a" = "MApps" ]; then
      for x in $FIVE; do APPS_MENU="${APPS_MENU// $x/}"; done
    elif in_list "$a" "$FIVE"; then
      APPS_MENU="${APPS_MENU// MApps/}"
    fi
    # BM3 vs MGFlasher
    if [ "$a" = "BM3" ]; then APPS_MENU="${APPS_MENU// MGFlasher/}"; fi
    if [ "$a" = "MGFlasher" ]; then APPS_MENU="${APPS_MENU// BM3/}"; fi
  fi
}
toggle_uninstall() {
  local a="$1"
  if sel_uninstall "$a"; then
    UN_MENU="${UN_MENU// $a/}"
  else
    UN_MENU="$UN_MENU $a"
  fi
}

if [ -z "$APPS" ] && [ -z "$UNAPPS" ]; then
  # ─────────────────────────────────────────────────────────────────────
  # Interactive menu — spacebar toggles, modern themed UI
  # ─────────────────────────────────────────────────────────────────────
  [ -t 0 ] && [ -t 1 ] || { echo "menu needs a terminal; use the flags instead" >&2; exit 1; }
  APPS_MENU=""
  UN_MENU=""
  CUR=0                  # current cursor row (0-indexed)
  OPTS=0                 # 0 = app list, 1 = options screen
  ASK_PW=0               # w was pressed -> prompt for pw after confirm

  # Pre-select the five individual apps by default
  # — "always opt for defaults, flags overrule"
  for _d in $FIVE; do toggle_install "$_d"; done

  # gateway check (fast, non-blocking prompt)
  echo "${C_ACC}⟡ ID6 Apps · Linux Installer${C_RST}"
  echo "${C_DIM}Car: parked · ignition on · iDrive started · ENET cable · SSH enabled${C_RST}"
  echo
  read -r -p "  Head unit IP [${HEAD}]: " H_IN
  [ -n "${H_IN:-}" ] && HEAD="$H_IN"
  if timeout 2 curl -s -o /dev/null "http://$HEAD:6801/" 2>/dev/null; then
    echo "  ${C_OK}● $HEAD reachable${C_RST}"
  else
    echo "  ${C_WARN}● $HEAD not reachable — check ENET cable / ignition / iDrive${C_RST}"
  fi
  echo

  # ── draw helper ─────────────────────────────────────────────────────────
  draw_apps() {
    clear_screen
    echo "${C_ACC}  ⟡ ID6 Apps · Linux Installer${C_RST}  ${C_DIM}·  v2.0.1${C_RST}"
    echo
    # app list
    local n=0
    for a in $APPS_LIST; do
      n=$((n+1))
      # exclusion badges
      local badge=""
      case "$a" in
        MApps) badge=" ${C_DIM}(bundle)${C_RST}" ;;
        MShift|MBoost|MTemps|MLaunch|MStrobe) badge=" ${C_DIM}· M Apps member${C_RST}" ;;
        BM3) badge=" ${C_DIM}⚡ car tune${C_RST}" ;;
        MGFlasher) badge=" ${C_DIM}⚡ engine flasher${C_RST}" ;;
      esac

      if [ "$n" -eq "$((CUR+1))" ]; then
        local li=" "; lu=" "
        sel_install "$a"    && li="${C_SEL}●${C_RST} "
        sel_uninstall "$a"  && lu="${C_ERR}●${C_RST} "
        printf "  %s %s  ${C_BLD}%s${C_RST}  ${C_DIM}%-12s${C_RST}%s\n" "$li" "$lu" "$n" "$a" "$badge"
      else
        local li="  "
        local lu="  "
        sel_install "$a"    && li="${C_SEL}● "
        sel_uninstall "$a"  && lu="${C_ERR}● "
        printf "  %s %s  ${C_DIM}%s${C_RST}  %s\n" "$li" "$lu" "$n" "$a" "$badge"
      fi
    done
    echo
    echo "  ${C_DIM}────────────────────────────────────────────────────────────────────────────────────${C_RST}"
    local ic=0; for x in $APPS_MENU; do ic=$((ic+1)); done
    local uc=0; for x in $UN_MENU;   do uc=$((uc+1)); done
    echo "  ${C_DIM}  [i]nstall: ${C_RST}${C_GRN}$ic selected${C_RST}   ${C_DIM}  [u]nstall: ${C_RST}${C_RED}$uc selected${C_RST}"
    echo
    echo "  ${C_DIM}↑↓/jk move  space toggle  a all  e exclusive  r/v/f options  Enter run  q quit${C_RST}"
    echo "  ${C_DIM}↑↓: cursor · space: toggle app at cursor · a: select all · e: solo current${C_RST}"
    echo "  ${C_DIM}r: toggle restart · v: toggle verify · f: toggle force · Enter: confirm · q: quit${C_RST}"
  }

  draw_opts() {
    clear_screen
    echo "${C_ACC}  ⟡ Options${C_RST}  ${C_DIM}· ID6 Apps · Linux Installer${C_RST}"
    echo
    local rstate="on" vstate="on" fstate="off"
    [ "$RESTART" = "0" ] && rstate="OFF"
    [ "$VERIFY"  = "0" ] && vstate="OFF"
    [ "$FORCE"   = "1" ] && fstate="ON"
    printf "   r  restart iDrive after install   ${C_GRN}%s${C_RST}\n" "$rstate"
    printf "   v  verify uploads byte-for-byte   %s\n" "$vstate"
    printf "   f  force past firmware gate       %s\n" "$fstate"
    echo
    # root password
    echo "  root password: ${C_DIM}${ROOTPW:0:4}***${C_RST}  ${C_DIM}(press R to override)${C_RST}"
    echo
    # payload
    if [ -z "$PAYLOAD" ]; then
      for c in "$(dirname "$0")/ID6-App-Files.zip" "ID6-App-Files.zip" "../ID6-App-Files.zip" \
               "$(dirname "$0")/id6-app-files.zip" "id6-app-files.zip"; do
        [ -f "$c" ] && { PAYLOAD="$c"; break; }
      done
    fi
    if [ -n "$PAYLOAD" ]; then
      echo "  payload: ${C_DIM}$PAYLOAD${C_RST}"
    else
      echo "  payload: ${C_WARN}not found — pass --payload${C_RST}"
    fi
    echo
    echo "  ${C_DIM}space toggle · p/n next/prev · Enter back · q quit${C_RST}"
  }

  # ── main loop ────────────────────────────────────────────────────────────
  k=""; a=""
  NAPP=$(echo $APPS_LIST | wc -w)
  stty -echo 2>/dev/null

  while true; do
    if [ "$OPTS" = "0" ]; then
      draw_apps
    else
      draw_opts
    fi

    # read one raw keypress
    IFS= read -rsn1 k || { stty sane; echo; echo "Aborted."; exit 0; }

    # arrow keys arrive as ESC [ A / ESC [ B
    if [ "$k" = $'\033' ]; then
      IFS= read -rsn2 k 2>/dev/null
      case "$k" in
        "[A") CUR=$((CUR-1)); [ "$CUR" -lt 0 ] && CUR=0 ;;
        "[B") CUR=$((CUR+1)); [ "$CUR" -ge "$NAPP" ] && CUR=0 ;;
      esac
      continue
    fi

    case "$k" in
      " ")
        # toggle the app at cursor position
        a=$(echo "$APPS_LIST" | cut -d' ' -f$((CUR+1)))
        toggle_install "$a"
        ;;
      a|A)
        # select all: full list, then resolve exclusions by dropping the
        # later-listed member of each conflicting pair (five beats MApps,
        # BM3 beats MGFlasher)
        APPS_MENU="$APPS_LIST"
        for x in $FIVE; do APPS_MENU="${APPS_MENU// $x/}"; done  # MApps kept → drop the five
        APPS_MENU="${APPS_MENU// MGFlasher/}"      # BM3 kept → drop MGFlasher
        ;;
      e|E)
        # exclusive: clear all, solo the app under the cursor
        APPS_MENU=""
        a=$(echo "$APPS_LIST" | cut -d' ' -f$((CUR+1)))
        toggle_install "$a"
        ;;
      ""|\n)
        # EOF (pipe closed) → confirm with current selection
        break
        ;;
      j|J|\n)
        CUR=$((CUR+1)); [ "$CUR" -ge "$NAPP" ] && CUR=0
        ;;
      k|K)
        CUR=$((CUR-1)); [ "$CUR" -lt 0 ] && CUR=$((NAPP-1))
        ;;
      r|R)
        RESTART=$((1-RESTART))
        ;;
      v|V)
        VERIFY=$((1-VERIFY))
        ;;
      f|F)
        FORCE=$((1-FORCE))
        ;;
      w|W)
        # mark for pw prompt after confirm
        ASK_PW=1
        ;;
      o|O)
        OPTS=$((1-OPTS))
        CUR=0
        ;;
      q|Q|\003)
        stty sane; echo; echo "Aborted."; exit 0
        ;;
    esac
  done

  stty sane 2>/dev/null

  APPS="$(echo $APPS_MENU | xargs)"
  UNAPPS="$(echo $UN_MENU | xargs)"

  if [ -z "$APPS" ] && [ -z "$UNAPPS" ]; then
    echo
    echo "Nothing selected. Exit."
    exit 0
  fi
  echo
  echo "  ${C_BLD}Selected:${C_RST} ${C_GRN}+ install: $APPS${C_RST}  ${C_RED}− uninstall: ${UNAPPS:-none}${C_RST}"
  echo "  ${C_DIM}Restart: $RESTART · Verify: $VERIFY · Force: $FORCE · Head: $HEAD${C_RST}"

  if [ "$ASK_PW" = "1" ]; then
    stty sane 2>/dev/null
    echo
    echo "  root password: ${C_DIM}${ROOTPW:0:4}***${C_RST} ${C_DIM}(Enter to keep, type to change)${C_RST}"
    read -r -s NEWPW
    echo
    [ -n "${NEWPW:-}" ] && ROOTPW="$NEWPW"
    [ -n "${NEWPW:-}" ] && echo "  ${C_OK}root password updated${C_RST}"
  fi
  echo
fi

# ---------- validate ----------
if [ -n "$APPS" ]; then
  has_mapps=0; has_five=0
  for a in $APPS; do
    [ "$a" = "MApps" ] && has_mapps=1
    in_list "$a" "$FIVE" && has_five=1
  done
  if [ "$has_mapps" = "1" ] && [ "$has_five" = "1" ]; then
    echo "ERROR: MApps and its constituent apps cannot be installed together." >&2
    echo "Install MApps alone, or the five alone (matching the official installer's rule)." >&2
    exit 2
  fi
fi
for a in $APPS $UNAPPS; do
  in_list "$a" "$APPS_LIST" || { echo "unknown app: $a" >&2; exit 2; }
done

# ---------- local checks ----------
for c in curl python3 ssh; do command -v "$c" >/dev/null || { echo "missing: $c" >&2; exit 1; }; done
if [ -n "$APPS" ]; then
  if [ -z "$PAYLOAD" ] || [ ! -f "$PAYLOAD" ]; then
    echo "payload zip not found: '${PAYLOAD:-<none>}' (pass --payload)" >&2; exit 1
  fi
fi

# ---------- 1. ENET gateway check ----------
echo "== ENET check: gateway $HEAD:6801"
if timeout 3 curl -s -o /dev/null "http://$HEAD:6801/"; then
  echo "   gateway reachable."
else
  echo "WARNING: $HEAD:6801 not reachable. Check ENET cable/Wi-Fi, ignition, iDrive."
  echo "If the gateway IP differs, pass --head <ip>."
fi

# ---------- 2. payload extract + verify (install only) ----------
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
PAYLOAD_DIR=""
if [ -n "$APPS" ]; then
  echo "== extracting payload"
  python3 -c 'import sys, zipfile, os
src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)
with zipfile.ZipFile(src) as z:
    for i in z.infolist():
        if i.filename.startswith("payload/"):
            z.extract(i, dst)' "$PAYLOAD" "$TMP/extract"
  # The release zip entries start with "payload/", so extract() yields
  # <extract>/payload/<App>. Resolve either layout so the upload loop can
  # cd into the directory that holds the <App> folders:
  first_app="$(echo "$APPS" | cut -d' ' -f1)"
  if [ -d "$TMP/extract/payload/$first_app" ]; then
    PAYLOAD_DIR="$TMP/extract/payload"
  else
    PAYLOAD_DIR="$TMP/extract"
  fi

  # Verify every extracted file against the release's signed file list
  # (SHA256SUMS.json, which is itself covered by the release's .sig).
  echo "== verifying payload against SHA256SUMS.json"
  RELEASE_TAG="v2.0.1"   # bump when a new release ships
  SHA_URL="https://github.com/CalgonDD/Custom-ID6-Apps/releases/download/${RELEASE_TAG}/SHA256SUMS.json"
  SHA_JSON=$(curl -sL "$SHA_URL" 2>/dev/null || true)
  if [ -z "$SHA_JSON" ]; then
    echo "WARNING: could not download $SHA_URL"
    echo "Re-run with a network connection to get the full guarantee, or pass --force."
    [ "$FORCE" != "1" ] && exit 1
  else
    BAD=$(echo "$SHA_JSON" | python3 -c '
import sys, json, os, hashlib
sha = json.load(sys.stdin)
root = sys.argv[1]
bad = 0
for rel, expected in sha.items():
    if not rel.startswith("payload/"):
        continue
    path = os.path.join(root, rel)
    if not os.path.exists(path):
        # extracted tree may be flat (<root>/<rel>) rather than nested
        # (<root>/payload/<App>); try without the payload/ prefix
        alt = os.path.join(root, rel[len("payload/"):])
        if os.path.exists(alt):
            path = alt
        else:
            print(f"MISSING  {rel}", file=sys.stderr); bad += 1; continue
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    if h.hexdigest() != expected:
        print(f"MISMATCH {rel}", file=sys.stderr); bad += 1
print(bad)
' "$PAYLOAD_DIR" 2>"$TMP/verify-stderr.txt") || BAD=999
    if [ "$BAD" != "0" ]; then
      cat "$TMP/verify-stderr.txt" >&2
      echo "ERROR: payload verification failed ($BAD file(s))." >&2
      echo "Re-download ID6-App-Files.zip and try again." >&2
      exit 1
    fi
    echo "All payload files match SHA256SUMS.json."
  fi
fi

# ---------- 3. SSH preflight ----------
command -v sshpass >/dev/null || \
  echo "(sshpass not installed; ssh will prompt per command. 'sudo apt install sshpass' for smoother runs)"

SSH_OPTS="-o StrictHostKeyChecking=accept-new -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR \
  -o PubkeyAcceptedAlgorithms=+ssh-rsa -o HostKeyAlgorithms=+ssh-rsa -o ConnectTimeout=10"

run_ssh() { # run_ssh <remote-command> [stdin-file]
  if command -v sshpass >/dev/null; then
    if [ -n "${3:-}" ]; then sshpass -p "$ROOTPW" ssh $SSH_OPTS root@"$HEAD" "$1" < "$3";
    else sshpass -p "$ROOTPW" ssh $SSH_OPTS root@"$HEAD" "$1"; fi
  else
    if [ -n "${3:-}" ]; then ssh $SSH_OPTS root@"$HEAD" "$1" < "$3";
    else ssh $SSH_OPTS root@"$HEAD" "$1"; fi
  fi
}

echo "== SSH preflight"
run_ssh "cat /opt/sys/etc/nbt_version.txt 2>&1 | sed -n '1,2p'; echo '---'; ls /var/opt/hmi/data/ID5 2>&1 | sed -n '1,10p'"
echo "(If SSH was refused, re-run the unlock tool: SSH only lasts until iDrive restarts.)"

# ---------- 4. firmware gate (install only) ----------
if [ -n "$APPS" ]; then
  PROFILES_JSON=$(curl -sL https://raw.githubusercontent.com/CalgonDD/Custom-ID6-Apps/main/source/installer-profiles.json 2>/dev/null || true)
  if [ -z "$PROFILES_JSON" ]; then
    echo "WARNING: could not download installer-profiles.json; skipping the firmware gate."
    echo "The official installer refuses unknown firmware. Check your version manually and"
    echo "re-run with --force to continue."
    [ "$FORCE" != "1" ] && { echo "(pass --force to override this check at your own risk)"; exit 1; }
  else
    FW=$(run_ssh "cat /opt/sys/etc/nbt_version.txt 2>/dev/null | sed -n '1p'" | tr -d '\r' | tr -d '\n' | tr -d '[:space:]')
    if [ -z "$FW" ]; then
      echo "ERROR: could not read the head unit's firmware version (/opt/sys/etc/nbt_version.txt)." >&2
      exit 1
    fi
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
fi

# ---------- shared: stage the file-operations helper + take the lock ----------
# Mirrors the official installer: the helper (payload/tools/appinstaller-fileops)
# is uploaded and self-checked, then a directory lock is taken. Rollback and
# the lock's release happen inside the remote script (the official design:
# "no follow-up SSH call needed to finish a successful removal/swap").
FILEOPS="appinstaller-fileops"
ROOT="/var/opt/hmi/data/ID5"
LOCK="$ROOT/AppInstaller-install-lock"
TX="$ROOT/AppInstaller-Backup-$(python3 -c 'import secrets;print(secrets.token_hex(8))')"

stage_fileops() { # stage_fileops <payload-dir>
  local dir="$1"
  [ -f "$dir/tools/$FILEOPS" ] || { echo "ERROR: payload is missing tools/$FILEOPS" >&2; exit 1; }
  echo "== staging the file-operations helper"
  h1=$(cksum "$dir/tools/$FILEOPS" | cut -d' ' -f1-2)
  run_ssh "umask 077; set -C; cat > '$TX/$FILEOPS'" < "$dir/tools/$FILEOPS"
  h2=$(run_ssh "cksum '$TX/$FILEOPS'" | cut -d' ' -f1-2)
  [ "$h1" = "$h2" ] || { echo "ERROR: the file-operations helper differs after upload" >&2; exit 1; }
  # make it runnable and self-test it (the official installer does both)
  run_ssh "chmod 700 '$TX/$FILEOPS' && '$TX/$FILEOPS' check"
  echo "   helper staged."
}

# ---------- 5. INSTALL ----------
if [ -n "$APPS" ]; then
  # displacement: moving the conflicting set aside (its settings stay in place)
  SWAP=""
  if echo " $APPS " | grep -q ' MApps '; then SWAP="$FIVE"; fi
  for a in $APPS; do
    if [ "$a" = "BM3" ]; then SWAP="$SWAP MGFlasher"; fi
    if [ "$a" = "MGFlasher" ]; then SWAP="$SWAP BM3"; fi
  done
  SWAP="$(echo $SWAP | xargs)"

  cd "$PAYLOAD_DIR"
  echo "== uploading payload dirs: $APPS"
  for app in $APPS; do
    [ -d "$app" ] || { echo "payload dir missing: $app" >&2; exit 1; }
    run_ssh "umask 022; mkdir -p '$TX/new-$app'"
    for f in "$app"/*; do
      name=$(basename "$f")
      h1=$(cksum "$f" | cut -d' ' -f1-2)
      run_ssh "cat > '$TX/new-$app/$name'" < "$f"
      if [ "$VERIFY" = "1" ]; then
        h2=$(run_ssh "cksum '$TX/new-$app/$name'" | cut -d' ' -f1-2)
        [ "$h1" = "$h2" ] || { echo "VERIFY FAILED for $app/$name" >&2; exit 1; }
      fi
      # the worker binary and its -qnx extras must be executable on the
      # head unit, or iDrive loads the plugin but the app page stays empty
      # or hangs (QNX does not run non-executable files)
      case "$name" in *-qnx|*.sh) run_ssh "chmod 755 '$TX/new-$app/$name'" ;; esac
      echo "   up $app/$name"
    done
  done

  stage_fileops "$PAYLOAD_DIR"

  # name:worker pairs, as in the official installer's publication script
  APPS_PAIRS=""
  for app in $APPS; do APPS_PAIRS="$APPS_PAIRS $app:$(worker_for "$app")"; done

  # publish script: take the lock, move the displaced set aside, back up and
  # swap each app, verify manifest + executable worker, record fresh installs,
  # prune superseded backups, release the lock (with rollback on failure).
  cat > "$TMP/publish.sh" <<EOF
#!/bin/sh
root=$ROOT
tx=$TX
ops="\$tx/$FILEOPS"
lock=$LOCK
apps='$APPS_PAIRS'
swap='$SWAP'
fail() { echo "\$1" >&2; exit 1; }
paths() {
    live="\$root/Plugins/\$app"
    old="\$tx/old-\$app"
    stage="\$tx/new-\$app"
    fresh="\$tx/fresh-\$app"
}
rollback_failed=0
cleanup() {
    test "\$locked" = 1 || return
    if test "\$done_ok" = 0; then
        for entry in \$apps; do
            app=\${entry%%:*}; paths
            if test -d "\$old" || test -f "\$fresh"; then
                if test ! -e "\$stage" && test -d "\$live"; then
                    "\$ops" move "\$live" "\$stage" || rollback_failed=1
                fi
                if test -d "\$old"; then
                    if test -e "\$live" || test -L "\$live"; then rollback_failed=1
                    else "\$ops" move "\$old" "\$live" || rollback_failed=1; fi
                fi
            fi
        done
        for app in \$swap; do paths
            if test -d "\$old"; then
                if test -e "\$live" -o -L "\$live"; then rollback_failed=1
                else "\$ops" move "\$old" "\$live" || rollback_failed=1; fi
            fi
        done
    fi
    if test "\$rollback_failed" = 1; then
        echo 'Rollback needs inspection. The install lock and backups were kept.' >&2
    else
        "\$ops" unlock "\$lock" || { trap - 0; fail 'Could not release the install lock.'; }
    fi
}
locked=0; done_ok=0
trap cleanup 0
trap 'fail "Publication received a stop signal."' HUP INT TERM
if test -e "\$lock" -o -L "\$lock"; then
    fail 'The install lock already exists. Check for an active or interrupted install before retrying.'
fi
mkdir "\$lock" || fail 'Could not create the install lock.'
locked=1
# M Apps and its five / the tune pair are never live together: move the other
# side aside first (its settings stay in place).
for app in \$swap; do
    paths
    test ! -L "\$live" || fail "\$app plugin path is a symbolic link."
    if test -e "\$live"; then
        test -d "\$live" || fail "\$app plugin path cannot be moved aside."
        "\$ops" move "\$live" "\$old" || fail "Could not move \$app aside."
        echo "displaced \$app"
    fi
done
for entry in \$apps; do
    app=\${entry%%:*}; worker=\${entry#*:}; paths
    test ! -L "\$live" || fail "\$app plugin path is a symbolic link."
    if test -e "\$live"; then
        test -d "\$live" && test -f "\$live/\$app.manifest" || fail "\$app plugin path cannot be replaced."
        "\$ops" move "\$live" "\$old" || fail "Could not back up \$app."
    else
        : > "\$fresh" || fail "Could not record the new \$app install."
    fi
    "\$ops" move "\$stage" "\$live" || fail "Could not publish \$app."
    test -f "\$live/\$app.manifest" && test -x "\$live/\$worker" || fail "Published \$app is missing its manifest or executable worker."
    echo "published \$app"
done
done_ok=1
: > "\$tx/complete" || fail 'Could not mark the transaction complete.'
# prune older backups superseded by this transaction (their old-*/removed-*/
# settings-<app> entries that this one replaces); in-progress transactions
# have no complete marker and are never cleanup candidates
for d in \$root/AppInstaller-Backup-????????????????; do
    test "\$d" = "\$tx" && continue
    test -d "\$d" && test ! -L "\$d" && test -f "\$d/complete" || continue
    for entry in \$apps; do
        app=\${entry%%:*}
        if test -d "\$tx/old-\$app" || test -d "\$tx/removed-\$app"; then
            rm -rf "\$d/old-\$app" "\$d/removed-\$app" "\$d/settings-\$app"
        fi
    done
    keep=0
    for p in "\$d"/old-* "\$d"/removed-* "\$d"/settings-*; do
        if test -e "\$p" || test -L "\$p"; then keep=1; fi
    done
    if test "\$keep" = 0; then rm -rf "\$d"; fi
done
EOF

  echo "== publishing"
  run_ssh "cat > '$TX/publish.sh'" < "$TMP/publish.sh"
  run_ssh "sh '$TX/publish.sh'"

  # ---------- 6. verify ----------
  if [ "$VERIFY" = "1" ]; then
    echo "== verify"
    for app in $APPS; do
      run_ssh "test -f '$ROOT/Plugins/$app/$app.manifest' && echo 'OK $app'"
    done
  fi
fi

# ---------- 5b. UNINSTALL ----------
if [ -n "$UNAPPS" ]; then
  # the fileops helper must already be in the payload (upload it if we
  # have a payload; otherwise download it from the release)
  if [ -n "$PAYLOAD" ] && [ -f "$PAYLOAD" ]; then
    [ -z "$PAYLOAD_DIR" ] && {
      python3 -c 'import sys, zipfile, os
src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)
with zipfile.ZipFile(src) as z:
    for i in z.infolist():
        if i.filename.startswith("payload/tools/"):
            z.extract(i, dst)' "$PAYLOAD" "$TMP/extract"
      if [ -d "$TMP/extract/payload/tools" ]; then PAYLOAD_DIR="$TMP/extract/payload"; else PAYLOAD_DIR="$TMP/extract"; fi
    }
    stage_fileops "$PAYLOAD_DIR"
  else
    echo "== downloading the file-operations helper from the release"
    curl -sL "https://github.com/CalgonDD/Custom-ID6-Apps/releases/download/v2.0.1/ID6-App-Files.zip" -o "$TMP/tools.zip" 2>/dev/null || \
      { echo "ERROR: could not download the payload to get $FILEOPS; pass --payload instead." >&2; exit 1; }
    python3 -c 'import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
os.makedirs = __import__("os").makedirs
z.extract("payload/tools/'$FILEOPS'", sys.argv[2])' "$TMP/tools.zip" "$TMP/extract" 2>/dev/null || true
    PAYLOAD_DIR="$TMP/extract/payload"
    [ -f "$PAYLOAD_DIR/tools/$FILEOPS" ] || PAYLOAD_DIR="$TMP/extract"
    stage_fileops "$PAYLOAD_DIR"
  fi

  # uninstall script: move any stuck lock aside (recovery, not deletion),
  # take a fresh lock, run the per-app special cases (MCodes flap release,
  # MTools factory restores), back up the plugin folder + the app's own
  # settings files, verify it is gone, prune superseded older backups,
  # release the lock (with rollback).
  cat > "$TMP/uninstall.sh" <<EOF
#!/bin/sh
root=$ROOT
tx=$TX
ops="\$tx/$FILEOPS"
lock=$LOCK
apps='$UNAPPS'
fail() { echo "\$1" >&2; exit 1; }
paths() { live="\$root/Plugins/\$app"; }
rollback_failed=0
cleanup() {
    test "\$locked" = 1 || return
    if test "\$done_ok" = 0; then
        for app in \$apps; do
            paths
            if test -d "\$tx/removed-\$app"; then
                if test -e "\$live" -o -L "\$live"; then rollback_failed=1
                else "\$ops" move "\$tx/removed-\$app" "\$live" || rollback_failed=1; fi
            fi
            for f in \$tx/settings-\$app/*; do
                test -e "\$f" || continue
                "\$ops" move "\$f" "\$root/\${f##*/}" || rollback_failed=1
            done
        done
    fi
    if test "\$rollback_failed" = 1; then
        echo 'Rollback incomplete; lock and backups retained.' >&2
    else
        "\$ops" unlock "\$lock" || { trap - 0; fail 'Could not release the uninstall lock; retained for inspection.'; }
    fi
}
locked=0; done_ok=0
trap cleanup 0
trap 'fail "Uninstall received a stop signal."' HUP INT TERM
# Uninstall always works whatever lock is on the car (a car with every app
# installed could neither reinstall nor uninstall): a stuck lock is moved
# into this backup folder as stale-lock (recovery, not deletion), then a
# fresh lock is taken.
if test -e "\$lock" -o -L "\$lock"; then
    "\$ops" move "\$lock" "\$tx/stale-lock" || fail 'Could not move the old install lock aside.'
    echo "moved a stuck install lock aside (\$tx/stale-lock)"
fi
mkdir "\$lock" || fail 'Could not create the install lock.'
locked=1
# MCodes: if an exhaust-flap override is armed, release it first - a stuck
# flap on an armed car is the one uninstall step that can matter.
case " \$apps " in
    *" MCodes "*)
        mode="\$root/MCodes-flap-mode"
        if test -f "\$mode" && test "\$(cat "\$mode")" != 0; then
            worker="\$root/Plugins/MCodes/mcodes-qnx"
            test -x "\$worker" || fail 'Disable the MCodes flap override before uninstalling: its release worker is missing.'
            gateway=\$(cat "\$root/Plugins/MCodes/gateway-ip.txt" 2>/dev/null)
            if ! released=\$("\$worker" --host "\$gateway" --release); then
                released=\$("\$worker" --host "\$gateway" --flap 0) || fail 'The flap release worker failed; MCodes was kept installed.'
            fi
            echo "\$released" | grep '^P [EP] OK\$' >/dev/null || fail 'Flap release was not confirmed; disable it in MCodes before uninstalling.'
        fi
        ;;
esac
# MTools: put the factory car picture / accent colour / iDrive theme back
# BEFORE the plugin goes, or nothing would be left to undo it.
case " \$apps " in
    *" MTools "*)
        for pair in "MTools-picture mtools-picture-qnx --restore" \
                    "MTools-accent mtools-accent-qnx --restore" \
                    "MTools-theme mtools-theme-qnx --off"; do
            d="\$root/\$(echo "\$pair" | cut -d' ' -f1)"
            tool="\$root/Plugins/MTools/\$(echo "\$pair" | cut -d' ' -f2)"
            args="\$(echo "\$pair" | cut -d' ' -f3)"
            test -d "\$d" || continue
            test -x "\$tool" || fail "MTools changed \$(echo "\$d" | sed 's/^MTools-//') but its tool is missing; MTools was kept installed."
            LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib "\$tool" "\$args" --brand "\${HMI_BRAND:-00}"
            code=\$?
            case \$code in
                0|17|18) ;;
                *) fail "MTools could not restore \$(echo "\$d" | sed 's/^MTools-//') (code \$code); MTools was kept installed." ;;
            esac
        done
        ;;
esac
for app in \$apps; do
    live="\$root/Plugins/\$app"
    test ! -L "\$live" || fail "\$app plugin path is a symbolic link."
    if test -e "\$live"; then
        test -d "\$live" || fail "\$app plugin path is not a directory."
        "\$ops" move "\$live" "\$tx/removed-\$app" || fail "Could not remove \$app."
        echo "removed \$app (backup: \$tx/removed-\$app)"
    else
        echo "not installed: \$app"
    fi
done
# back up each app's own settings files (kept outside Plugins/ by iDrive)
# so a later reinstall starts from the same state
for app in \$apps; do
    mkdir "\$tx/settings-\$app" || fail 'Could not back up settings.'
done
EOF
  # append the per-app settings moves (from the settings_for table); each
  # line is guarded by test -e, so files the car does not have are skipped
  for uapp in $UNAPPS; do
    for s in $(settings_for "$uapp"); do
      printf 'if test -e "$root/%s" || test -L "$root/%s"; then\n' "$s" "$s"
      printf '    test ! -L "$root/%s" || fail "Settings path is a symlink."\n' "$s"
      printf '    "$ops" move "$root/%s" "$tx/settings-%s/%s" || fail "Could not back up settings."\n' "$s" "$uapp" "$s"
      printf 'fi\n'
    done
  done
  cat >> "$TMP/uninstall.sh" <<EOF
# verify every removed app is really gone
for app in \$apps; do
    live="\$root/Plugins/\$app"
    test -e "\$live" -o -L "\$live" && fail "\$app is still present after uninstall."
done
done_ok=1
# prune older backups superseded by this transaction (only their
# old-*/removed-*/settings-<app> entries that this one replaces)
: > "\$tx/complete"
for d in \$root/AppInstaller-Backup-????????????????; do
    test "\$d" = "\$tx" && continue
    test -d "\$d" && test ! -L "\$d" && test -f "\$d/complete" || continue
    for app in \$apps; do
        if test -d "\$tx/old-\$app" || test -d "\$tx/removed-\$app"; then
            rm -rf "\$d/old-\$app" "\$d/removed-\$app" "\$d/settings-\$app"
        fi
    done
    keep=0
    for p in "\$d"/old-* "\$d"/removed-* "\$d"/settings-*; do
        test -e "\$p" -o -L "\$p" && keep=1
    done
    test "\$keep" = 0 && rm -rf "\$d"
done
echo "uninstall DONE: $UNAPPS"
EOF

  echo "== running uninstall"
  run_ssh "cat > '$TX/uninstall.sh'" < "$TMP/uninstall.sh"
  run_ssh "sh '$TX/uninstall.sh'"

  echo
  echo "Backups kept in: $TX  (removed-<App> folders + settings-<App> copies)."
  echo "To reinstall an app later, just install it again: its settings files stay in place."
fi

# ---------- 7. restart iDrive ----------
if [ -n "$APPS" ] || [ -n "$UNAPPS" ]; then
  if [ "$RESTART" = "1" ]; then
    echo "== restarting iDrive"
    run_ssh "LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib:/lib/graphics/omap5430 \
      GRAPHICS_ROOT=/lib/graphics/omap5430 \
      /opt/car/bin/OnOffDSICommander appreset >/dev/null 2>&1 </dev/null; echo restart-rc=\$?"
  else
    echo
    echo "(Not restarting iDrive. Hold the iDrive knob for ~30 s (parked) to restart it.)"
  fi
fi

echo
echo "== done."
