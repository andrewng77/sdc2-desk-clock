/* Test tool: builds a LittleFS image like the stock firmware's "spiffs" partition (4096-byte blocks, 0x270 of them) from a
 * directory tree: ROOT/<files> and ROOT/<dir>/<files> (one level). Usage: slide_mklfs OUT.img ROOT
 * Built from the vendored lfs.c WITHOUT LFS_READONLY; the firmware's own (read-only) build is never linked with this one. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "lfs.h"

#define BLOCKS 0x270
static FILE *img;
static int rd(const struct lfs_config *c, lfs_block_t b, lfs_off_t o, void *buf, lfs_size_t n) {
    fseek(img, (long)(b * c->block_size + o), SEEK_SET); return fread(buf, 1, n, img) == n ? 0 : LFS_ERR_IO;
}
static int pr(const struct lfs_config *c, lfs_block_t b, lfs_off_t o, const void *buf, lfs_size_t n) {
    fseek(img, (long)(b * c->block_size + o), SEEK_SET); return fwrite(buf, 1, n, img) == n ? 0 : LFS_ERR_IO;
}
static int er(const struct lfs_config *c, lfs_block_t b) {
    static unsigned char ff[4096]; memset(ff, 0xff, sizeof ff);
    fseek(img, (long)(b * c->block_size), SEEK_SET); return fwrite(ff, 1, sizeof ff, img) == sizeof ff ? 0 : LFS_ERR_IO;
}
static int sy(const struct lfs_config *c) { (void)c; fflush(img); return 0; }
static lfs_t lfs;
static struct lfs_config cfg = { .read = rd, .prog = pr, .erase = er, .sync = sy, .read_size = 16, .prog_size = 16, .block_size = 4096,
    .block_count = BLOCKS, .block_cycles = -1, .cache_size = 128, .lookahead_size = 16 };
static unsigned char rb[128], pb[128], lb[16];

static void put(const char *src, const char *dst) {
    FILE *f = fopen(src, "rb"); if (!f) { perror(src); exit(1); }
    static unsigned char buf[1 << 16]; size_t n = fread(buf, 1, sizeof buf, f); fclose(f);
    lfs_file_t lf; static unsigned char fb[128]; struct lfs_file_config fc = { .buffer = fb };
    if (lfs_file_opencfg(&lfs, &lf, dst, LFS_O_WRONLY | LFS_O_CREAT, &fc) < 0 || lfs_file_write(&lfs, &lf, buf, (lfs_size_t)n) != (lfs_ssize_t)n || lfs_file_close(&lfs, &lf) < 0) { fprintf(stderr, "write %s failed\n", dst); exit(1); }
}
int main(int argc, char **argv) {
    if (argc != 3) return 2;
    img = fopen(argv[1], "w+b"); if (!img) return 1;
    for (int i = 0; i < BLOCKS; i++) er(&cfg, (lfs_block_t)i);
    cfg.read_buffer = rb; cfg.prog_buffer = pb; cfg.lookahead_buffer = lb;
    if (lfs_format(&lfs, &cfg) || lfs_mount(&lfs, &cfg)) return 1;
    DIR *d = opendir(argv[2]); struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[512], q[300]; snprintf(p, sizeof p, "%s/%s", argv[2], e->d_name); snprintf(q, sizeof q, "/%s", e->d_name);
        struct stat st; stat(p, &st);
        if (S_ISDIR(st.st_mode)) {
            lfs_mkdir(&lfs, q);
            DIR *d2 = opendir(p); struct dirent *e2;
            while ((e2 = readdir(d2))) {
                if (e2->d_name[0] == '.') continue;
                char p2[1100], q2[600]; snprintf(p2, sizeof p2, "%s/%s", p, e2->d_name); snprintf(q2, sizeof q2, "%s/%s", q, e2->d_name);
                put(p2, q2);
            }
            closedir(d2);
        } else put(p, q);
    }
    closedir(d);
    lfs_unmount(&lfs); fclose(img);
    return 0;
}
