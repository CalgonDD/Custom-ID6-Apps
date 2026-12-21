package main

// Restart iDrive from the installer (owner, 2026-11-27, option 2): the stock command MTools uses and the owner
// tested on the car (from the MTools plugin), /opt/car/bin/OnOffDSICommander appreset. It does not need MTools to
// be installed. Running it over SSH is NOT car-tested yet. (A "restart after install" feature was removed on
// 2026-11-12 because it never worked on this unit; that used a different method, per restartNote.)
// It refuses while an install/uninstall holds the lock (or left it behind) and while MTools' picture, colour or theme tool
// is running (a restart could interrupt a write to the system partition).

import (
	"fmt"
	"strings"
)

const restartIDriveCommand = "/opt/car/bin/OnOffDSICommander"

// upstreamInstallLock is upstream iDriveDeck's installer lock (its install.go installLock), held while it installs.
const upstreamInstallLock = root + "/GaugeDeck-install-lock"

// restartIDriveScript prints one line: LOCKED, OTHER, PICTURE, MISSING, or EXIT=<code of the restart command>.
func restartIDriveScript() string {
	return "if test -e " + installLock + " || test -L " + installLock + "; then echo LOCKED; " +
		"elif test -e " + upstreamInstallLock + " || test -L " + upstreamInstallLock + "; then echo OTHER; " +
		"elif pidin 2>/dev/null | grep -qE '" + mtoolsToolsPattern + "'; then echo PICTURE; " +
		"elif ! test -x " + restartIDriveCommand + "; then echo MISSING; " +
		// The library path and GRAPHICS_ROOT MTools' start sets (mtools_spawn.h), which the owner tested.
		"else LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib:/fs/sda0/lib:/lib/graphics/omap5430 " +
		"GRAPHICS_ROOT=/lib/graphics/omap5430 " + restartIDriveCommand + " appreset >/dev/null 2>&1 </dev/null; " +
		"echo \"EXIT=$?\"; fi"
}

// restartIDrive runs the checks and the restart command and says what happened.
func restartIDrive(r remoteRunner) inspection {
	out, err := r.run(restartIDriveScript(), nil, 512)
	reply := strings.TrimSpace(string(out))
	switch {
	case reply == "LOCKED":
		return inspection{Problem: "restartlocked", Result: "Not restarted: an install or uninstall is running or left its lock behind. " +
			"Let it finish (or use Check / Recover), then restart iDrive."}
	case reply == "OTHER":
		return inspection{Problem: "restartother", Result: "Not restarted: another installer (iDriveDeck) is installing or left its lock " +
			"behind. Let it finish, then restart iDrive."}
	case reply == "PICTURE":
		return inspection{Problem: "restartpicture", Result: "Not restarted: MTools is writing the car picture, accent colour or iDrive theme right " +
			"now. Try again in a minute."}
	case reply == "MISSING":
		return inspection{Problem: "restartmissing", Result: "Not restarted: the stock restart command " + restartIDriveCommand +
			" is not on this head unit. Restart by holding the volume/power knob (parked) for about 30 seconds."}
	case reply == "EXIT=0":
		return inspection{Result: "Restart requested. iDrive restarts within a few seconds; navigation, phone and " +
			"music stop until it is back."}
	case strings.HasPrefix(reply, "EXIT="):
		return inspection{Problem: "restartrefused", Result: fmt.Sprintf("The restart was not accepted (code %s). iDrive keeps running. "+
			"Restart by holding the volume/power knob (parked) for about 30 seconds.", strings.TrimPrefix(reply, "EXIT="))}
	case err != nil && reply == "":
		// The connection can close while the head unit's services restart.
		return inspection{Result: "Restart sent. The connection closed straight after, which can happen while iDrive " +
			"restarts. If iDrive did not restart, hold the volume/power knob (parked) for about 30 seconds."}
	}
	return inspection{Problem: "unknown", Result: "Unexpected reply from the head unit: " + reply}
}
