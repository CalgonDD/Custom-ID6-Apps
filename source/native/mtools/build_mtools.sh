#!/bin/sh
# Builds MTools (reviewed and fixed 2026-11-27) for the installer: the same qcc commands as
# build.ps1, plus -lz for the picture tool's full PNG check. Works in a folder with no spaces in its path, then copies
#   libMTools.so, mtools-snow-qnx, mtools-picture-qnx,
#   mtools-accent-qnx, mtools-theme-qnx, mtools-look-qnx   -> native/out/
#   MTools.manifest, MTools.xml, MTools_ALL_Texts.zip,
#   MTools_ALL_Images.zip (one blank picture: the installer's usual seven files; MTools shows no pictures)
#                                                          -> native/plugin/
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
NATIVE="$HERE/.."
W=/c/qnxbuild/MTools
export QNX_HOST=C:/QNX650/host/win32/x86 QNX_TARGET=C:/QNX650/target/qnx6
export PATH=/c/QNX650/host/win32/x86/usr/bin:/c/tools/msys64/usr/bin:$PATH
rm -rf $W && mkdir -p $W/out $W/frameworks
cp -r "$HERE/src" "$HERE/include" $W/   # src/ includes png_check.h (tested on the PC: tests/test_png_check.c)
# The freeze rescue the other apps have (2026-11-27): src/mtools_rescue.h includes these two from native/src.
cp "$NATIVE/src/hmi_rescue.h" "$NATIVE/src/hmi_trace_protocol.h" $W/src/
# Full-screen (2026-11-27): the shared full-screen control (the program itself is native/out/dash-screen-qnx).
cp "$NATIVE/src/dash_ctl.h" "$NATIVE/src/lang.h" "$NATIVE/src/screen_control.h" "$NATIVE/src/hmi_deadline.h" "$NATIVE/src/cds_subscribe.h" "$NATIVE/src/build_id.c" $W/src/
cp "$NATIVE/frameworks/libAppFramework.A.so" "$NATIVE/frameworks/libCoreFramework.A.so" $W/frameworks/
cd $W
qccr() { qcc "$@" || qcc "$@" || qcc "$@"; }   # the QNX licence check sometimes fails once
C="-V4.4.2,gcc_ntoarmv7le -Wc,-std=gnu99 -Wall -Wextra -Werror -O2 -Iinclude"
qccr $C -fPIC -DBUILD_ID="\"${ID6_BUILD_ID:-dev}\"" -c src/build_id.c -o out/build_id.o
qccr $C src/snow.c out/build_id.o -lm -lsocket -o out/mtools-snow-qnx
qccr $C src/picture_tool.c out/build_id.o -lz -o out/mtools-picture-qnx
qccr $C src/accent_tool.c out/build_id.o -lz -lm -o out/mtools-accent-qnx   # the accent colour (2026-12-07)
qccr $C src/theme_tool.c out/build_id.o -lz -lm -o out/mtools-theme-qnx   # the iDrive theme (2026-12-16)
qccr $C src/look_tool.c out/build_id.o -o out/mtools-look-qnx   # app themes from the hard disk (2026-12-27)
qccr -V4.4.2,gcc_ntoarmv7le_gpp -lang-c++ -Wc,-std=gnu++98 -Wall -Wextra -Werror -O2 -fno-exceptions -fPIC -shared \
    -Iinclude src/mtools_plugin.cpp out/build_id.o frameworks/libAppFramework.A.so frameworks/libCoreFramework.A.so \
    -Wl,--allow-shlib-undefined -Wl,-soname,libMTools.so -o out/libMTools.so
cp out/libMTools.so out/mtools-snow-qnx out/mtools-picture-qnx out/mtools-accent-qnx out/mtools-theme-qnx out/mtools-look-qnx "$NATIVE/out/"
cp "$HERE/package/MTools.manifest" "$HERE/package/MTools.xml" "$NATIVE/plugin/"
# Texts: the same English texts for every language iDrive may ask for, Latin-1 (as build.ps1). Images: one blank.
/c/Python315/python.exe -I - "$HERE/package/texts.txt" "$NATIVE/plugin" "$HERE/package/images" <<'PYEOF'
import sys, zipfile, zlib, struct
texts = open(sys.argv[1], encoding="utf-8").read().replace("\r\n", "\n").encode("latin-1")
langs = ["ar","cs","da","de","el","en-UK","en-US","es-ES","fi","fr-FR","hu","it","ja","ko","nl-NL","no","pl","pt",
         "pt-BR","ru","sk","sl","sv","tr","zh-CN","zh-TW"]
fixed = (2026, 11, 27, 0, 0, 0)   # fixed dates: the zips come out the same on every build
with zipfile.ZipFile(sys.argv[2] + "/MTools_ALL_Texts.zip", "w", zipfile.ZIP_DEFLATED) as z:
    for l in langs:
        z.writestr(zipfile.ZipInfo(l + ".txt", fixed), texts, zipfile.ZIP_DEFLATED)
def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 6, 0, 0, 0)) +
       chunk(b"IDAT", zlib.compress(b"\x00\x00\x00\x00\x00")) + chunk(b"IEND", b""))
with zipfile.ZipFile(sys.argv[2] + "/MTools_ALL_Images.zip", "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr(zipfile.ZipInfo("57750.png", fixed), png, zipfile.ZIP_DEFLATED)
    # full-screen (2026-11-27, tools/make_mtools_fullscreen.py): the plain page picture and the hover preview
    import os
    for name in sorted(os.listdir(sys.argv[3])):
        z.writestr(zipfile.ZipInfo(name, fixed), open(os.path.join(sys.argv[3], name), "rb").read(), zipfile.ZIP_DEFLATED)
PYEOF
echo "built MTools into native/out and native/plugin"
