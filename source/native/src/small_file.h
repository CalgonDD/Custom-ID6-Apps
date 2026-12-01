// Small settings files written from a plugin's tick: path.tmp + rename(), so a reader sees the old file or the new
// one, never half. Deliberately WITHOUT fsync (the framework's savePersistentBytes calls it, and on this head unit's
// flash an fsync on the HMI thread can block for a long time). A power loss at the wrong moment can lose the last
// change; it cannot leave a torn file.
#ifndef ID6_SMALL_FILE_H
#define ID6_SMALL_FILE_H

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

inline bool saveSmallFile(const char* path, const unsigned char* data, size_t length) {
    char temp[256];
    if (snprintf(temp, sizeof temp, "%s.tmp", path) >= static_cast<int>(sizeof temp)) return false;
    int fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    bool ok = write(fd, data, length) == static_cast<ssize_t>(length);
    ok = close(fd) == 0 && ok;
    if (!ok || rename(temp, path) != 0) { unlink(temp); return false; }
    return true;
}

#endif
