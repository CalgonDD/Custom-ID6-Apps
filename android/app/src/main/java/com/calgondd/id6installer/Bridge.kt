package com.calgondd.id6installer

/** The installer itself (Go, libid6installer.so built by source/tools/build_android_lib.py). */
object Bridge {
    init { System.loadLibrary("id6installer") }

    @JvmStatic external fun init(filesDir: String, keyHex: String)
    @JvmStatic external fun setLocalAddrs(csv: String)
    @JvmStatic external fun setNetwork(handle: Long)
    /** Runs one page function; answers {"result": ...} or {"error": "..."}. */
    @JvmStatic external fun call(name: String, argsJson: String): String
    /** Blocks until the next event: {"Kind": "...", "Payload": ...}. */
    @JvmStatic external fun nextEvent(): String
}
