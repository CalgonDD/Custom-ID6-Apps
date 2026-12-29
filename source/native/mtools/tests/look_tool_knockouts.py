"""Each safety line taken out of a copy of look_tool.c in turn: its test must then fail. usage (from native/): python -I -B mtools/tests/look_tool_knockouts.py"""
import os, subprocess, sys
T = os.path.dirname(os.path.abspath(__file__)); N = os.path.dirname(os.path.dirname(T))
H = "build/mt"; os.chdir(N); src = open(N + "/mtools/src/look_tool.c").read()
CC = ("cc -std=gnu99 -O2 -Wall -Wextra -Werror -Wno-format-truncation -Wdeclaration-after-statement -DACCENT_HOST_TEST "
      "'-DBUILD_ID=\"host\"' -Isrc -Imtools/src -Imtools/include src/build_id.c ")   # as the Makefile
os.makedirs(H, exist_ok=True)
KO = [  # (what is removed, text, replacement, the test that must fail)
 ("stored file's hash check", "total != f->size || strcmp(hex, f->sha) != 0) { fprintf(stderr, \"%s: damaged", "total != f->size) { fprintf(stderr, \"%s: damaged", "corrupt_stored_file_changes_nothing"),
 ("read back of the written file", "back != f->size || strcmp(hex, f->sha) != 0)", "0)", "bad_read_back_at_each_file_changes_nothing"),
 ("temporaries removed on failure", "if (result) { drop_temps(); return result; }", "if (result) return result;", "write_failure_at_each_file_changes_nothing"),
 ("free flash check", "if (n && !flash_room(dir, need)) return 36;", "if (n && !flash_room(dir, need) && 0) return 36;", "flash_full_changes_nothing"),
 ("built-for check", "if (!is_file(path, &g_need[i])) {", "if (0) {", "look_for_another_app_version_language_or_m_setting_is_refused"),
 ("link check of the target", "        if (k == K_LINK) return 57;\n        if (k != K_FILE) { fprintf(stderr, \"%s: the app has no such file", "        if (k != K_FILE && k != K_LINK) { fprintf(stderr, \"%s: the app has no such file", "symlinks_are_refused"),
 ("look files limited to packs and pictures", "if (strncmp(l, prefix, strlen(prefix)) != 0) return 53;", "", "damaged_or_unsafe_index_is_refused"),
 ("pending note before the renames", "if (!result && n && note_write(app, \"pending\", want) != 0) result = 60;", "", "rename_failure_at_each_file_then_finish_or_go_back"),
 ("already-set answer", "if (!n && !strcmp(use, want) && !pending[0]) return 4;", "", "set_twice_is_already_set"),
 ("same files in every look", "if (g_looks[i].nf != g_looks[0].nf) return 53;", "", "damaged_or_unsafe_index_is_refused"),
 ("sizes checked in the list", "|| (long)st.st_size != L->f[j].size) break;", ") break;", "list_leaves_out_damaged_looks"),
]
bad = 0
for what, a, b, test in KO:
    assert src.count(a) == 1, what
    open(H + "/ko.c", "w").write(src.replace(a, b))
    subprocess.run(["sh", "-c", CC + H + "/ko.c -o " + H + "/ko.exe"], check=True)
    r = subprocess.run([sys.executable, "-I", "-B", T + "/test_look_tool.py", H + "/ko.exe", test], capture_output=True, text=True,
                       env=dict(os.environ, LOOK_TEST_WORK=H + "/look_ko_work"))
    line = r.stdout.splitlines()[0]
    ok = r.returncode == 1 and line.startswith("FAIL")
    bad += not ok
    print("%s  without the %s: %s" % ("caught" if ok else "NOT CAUGHT", what, line[:170]))
os.remove(H + "/ko.c"); os.remove(H + "/ko.exe")
sys.exit(1 if bad else 0)
