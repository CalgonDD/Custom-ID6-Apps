#!/usr/bin/env python3
"""Build all four QNX payloads with the installed SDP 6.5 host toolchain."""
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1] / "native"


def main():
    os.chdir(ROOT)
    host = Path(os.environ.get("QNX_HOST", "C:/QNX650/host/win32/x86" if os.name == "nt" else "/opt/qnx650/host/linux/x86"))
    os.environ.setdefault("QNX_HOST", str(host))
    os.environ.setdefault("QNX_TARGET", "C:/QNX650/target/qnx6" if os.name == "nt" else "/opt/qnx650/target/qnx6")
    os.environ.setdefault("QNX_CONFIGURATION", "C:/Program Files (x86)/QNX Software Systems" if os.name == "nt" else "/etc/qnx")
    os.environ["PATH"] = str(host / "usr/bin") + os.pathsep + os.environ["PATH"]
    qcc = shutil.which("qcc")
    if not qcc:
        raise SystemExit("QNX qcc not found; set QNX_HOST to the licensed SDP 6.5 installation.")
    frameworks = Path(os.environ.get("NBTEVO_FRAMEWORKS_DIR", str(ROOT / "frameworks")))
    framework_names = ("libAppFramework.A.so", "libCoreFramework.A.so")
    for name in framework_names:
        if not (frameworks / name).is_file():
            raise SystemExit("Missing private framework: " + str(frameworks / name))
    out = ROOT / "out"
    out.mkdir(exist_ok=True)
    # The Win32 QNX linker rejects space-containing absolute library arguments.
    # Keep private link inputs under the ignored output tree and pass relative
    # names, which also works when the project itself is in "BMW APP DEV".
    link_inputs = out / "link-inputs"
    link_inputs.mkdir(exist_ok=True)
    for name in framework_names:
        destination = link_inputs / name
        if (frameworks / name).resolve() != destination.resolve():
            shutil.copyfile(frameworks / name, destination)
    libraries = [(Path("out/link-inputs") / name).as_posix() for name in framework_names]
    runtime = Path(os.environ.get("NBTEVO_RUNTIME_DIR", str(ROOT / "runtime")))
    for link, versioned in (("libm.so", "libm.so.2"), ("libsocket.so", "libsocket.so.3"), ("libstdc++.so", "libstdc++.so.6")):
        if (runtime / versioned).is_file():
            shutil.copyfile(runtime / versioned, out / link)
    c = [qcc, "-V4.4.2,gcc_ntoarmv7le", "-Wc,-std=c99", "-Wall", "-Wextra", "-Werror", "-Isrc", "-O2"]
    cpp = [qcc, "-V4.4.2,gcc_ntoarmv7le_gpp", "-lang-c++", "-Wc,-std=gnu++98", "-Wall", "-Wextra", "-Werror", "-Isrc", "-Iprivate", "-Idata", "-Isdk", "-O2", "-fno-exceptions", "-fPIC", "-shared"]
    commands = [c + ["-fPIC", "-c", "src/gauge_core.c", "-o", "out/core.o"]]
    for app, source, core in (("MBoost", "mboost.cpp", True), ("MShift", "mshift.cpp", True), ("MHDLive", "mhdlive.cpp", False), ("MCodes", "mcodes.cpp", False), ("MStrobe", "mstrobe.cpp", False)):
        commands.append(cpp + (["-fno-strict-aliasing"] if core else []) + ["src/" + source] + (["out/core.o"] if core else []) + libraries + ["-Lout", "-lm", "-lsocket", "-Wl,--allow-shlib-undefined", "-Wl,-soname,lib" + app + ".so", "-o", "out/lib" + app + ".so"])
    for worker, define in (("mboost-collector-qnx", None), ("mshift-qnx", "MSHIFT_ONLY"), ("mhdlive-qnx", "MHDLIVE_ONLY"), ("mcodes-qnx", "DIAG_ONLY")):
        commands.append(c + (["-D" + define] if define else []) + ["src/collector.c", "src/gauge_core.c", "-Lout", "-lm", "-lsocket", "-o", "out/" + worker])
    transport = ["src/diag_link.c"] + sorted(p.as_posix() for p in Path("src/most").glob("*.c"))
    for worker, source in (("mstrobe-qnx", "src/mstrobe_worker.c"),):
        commands.append(c + [source, "src/gauge_core.c"] + transport + ["-Lout", "-lm", "-lsocket", "-o", "out/" + worker])
    commands.append(c + ["-static", "fileops.c", "-o", "out/appinstaller-fileops"])
    for command in commands:
        print("Building", command[-1], flush=True)
        subprocess.run(command, check=True)


if __name__ == "__main__":
    main()
