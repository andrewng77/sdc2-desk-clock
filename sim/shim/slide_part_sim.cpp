// Simulator backend of the stock photo partition (port/slide/slide_part.h): the file named by $SIM_LFS, opened read-only.
// Unset or unreadable: no partition, the slideshow is off.
#include "slide_part.h"
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static int fd = -1;
static uint32_t size_;

bool slidePartOpen(void) {
    if (fd >= 0) return true;
    const char *p = getenv("SIM_LFS");
    struct stat st;
    if (!p || (fd = open(p, O_RDONLY)) < 0) return false;
    if (fstat(fd, &st) != 0 || st.st_size <= 0 || st.st_size > 0x270000) { close(fd); fd = -1; return false; }
    size_ = uint32_t(st.st_size);
    return true;
}
uint32_t slidePartSize(void) { return size_; }
bool slidePartRead(uint32_t off, void *buf, uint32_t n) {
    if (fd < 0 || off > size_ || n > size_ - off) return false;
    return pread(fd, buf, n, off) == ssize_t(n);
}
