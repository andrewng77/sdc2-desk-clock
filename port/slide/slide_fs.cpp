#include "slide_fs.h"
#include <new>
#include <stdio.h>
#include <string.h>
#include "lfs.h"
#include "slide_part.h"

static int writeAttempts;
int slfsWriteAttempts(void) { return writeAttempts; }

// ---- the block device: reads only ----
static int devRead(const struct lfs_config *c, lfs_block_t block, lfs_off_t off, void *buf, lfs_size_t n) {
    return slidePartRead(block * c->block_size + off, buf, n) ? 0 : LFS_ERR_IO;
}
static int devProg(const struct lfs_config *, lfs_block_t, lfs_off_t, const void *, lfs_size_t) { writeAttempts++; return LFS_ERR_IO; }
static int devErase(const struct lfs_config *, lfs_block_t) { writeAttempts++; return LFS_ERR_IO; }
static int devSync(const struct lfs_config *) { writeAttempts++; return LFS_ERR_IO; }
int slfsDevProg(const void *cfg, uint32_t block, uint32_t off, const void *buf, uint32_t n) {
    return devProg(static_cast<const struct lfs_config *>(cfg), block, off, buf, n);
}
int slfsDevErase(const void *cfg, uint32_t block) { return devErase(static_cast<const struct lfs_config *>(cfg), block); }

constexpr uint32_t BLOCK = 4096, CACHE = 128;

struct SlideFs {
    lfs_t lfs;
    lfs_config cfg;
    lfs_file_config fcfg;
    lfs_file_t file;
    bool mounted, fileOpen;
    uint8_t rbuf[CACHE], lbuf[8], fbuf[CACHE];
    char names[SLIDE_SCAN_MAX][SLIDE_NAME_MAX];    // every file of /photo (up to the cap), in directory order
    uint8_t play[SLIDE_MAX_ITEMS];                 // the playlist: indices into names
    int nplay;
    lfs_info info;                                 // scratch of the directory walk and the config read
    char cfgText[256];
    SlideSrc src;
};

static int srcRead(void *ctx, uint32_t off, void *buf, uint32_t n) {
    SlideFs *f = static_cast<SlideFs *>(ctx);
    if (!f->fileOpen) return -1;
    if (lfs_file_seek(&f->lfs, &f->file, lfs_soff_t(off), LFS_SEEK_SET) < 0) return -1;
    return int(lfs_file_read(&f->lfs, &f->file, buf, n));
}

void slfsCloseItem(SlideFs *f) {
    if (f->fileOpen) lfs_file_close(&f->lfs, &f->file);
    f->fileOpen = false;
}

void slfsClose(SlideFs *f) {
    if (!f) return;
    slfsCloseItem(f);
    if (f->mounted) lfs_unmount(&f->lfs);
    delete f;
}

static void readCfg(SlideFs *f, SlideCfg &c) {
    lfs_file_t *fl = &f->file;
    if (lfs_file_opencfg(&f->lfs, fl, "/photo_config.json", LFS_O_RDONLY, &f->fcfg) < 0) { slideCfgParse(c, nullptr, 0); return; }   // no file: all enabled
    lfs_soff_t sz = lfs_file_size(&f->lfs, fl);
    lfs_ssize_t n = sz > 0 && sz < lfs_soff_t(sizeof f->cfgText) ? lfs_file_read(&f->lfs, fl, f->cfgText, lfs_size_t(sz)) : -1;
    lfs_file_close(&f->lfs, fl);
    if (n != sz) { c.n = 0; c.bad = true; return; }   // too big / unreadable: fail closed
    slideCfgParse(c, f->cfgText, size_t(n));
}

SlideFs *slfsOpen(void) {
    if (!slidePartOpen() || slidePartSize() < BLOCK * 4) return nullptr;
    SlideFs *f = new (std::nothrow) SlideFs;
    if (!f) return nullptr;
    memset(f, 0, sizeof *f);
    f->cfg.read = devRead;
    f->cfg.prog = devProg;
    f->cfg.erase = devErase;
    f->cfg.sync = devSync;
    f->cfg.read_size = 16;
    f->cfg.prog_size = 16;
    f->cfg.block_size = BLOCK;
    f->cfg.block_count = slidePartSize() / BLOCK;
    f->cfg.block_cycles = -1;
    f->cfg.cache_size = CACHE;
    f->cfg.lookahead_size = 8;
    f->cfg.read_buffer = f->rbuf;
    f->cfg.prog_buffer = f->rbuf;   // read-only: never written, never flushed; the same bytes as the read cache are harmless
    f->cfg.lookahead_buffer = f->lbuf;
    f->fcfg.buffer = f->fbuf;
    if (lfs_mount(&f->lfs, &f->cfg) != 0) { delete f; return nullptr; }
    f->mounted = true;
    SlideCfg *c = new (std::nothrow) SlideCfg;
    lfs_dir_t dir;
    if (!c || lfs_dir_open(&f->lfs, &dir, "/photo") < 0) { delete c; slfsClose(f); return nullptr; }
    readCfg(f, *c);
    int n = 0;
    while (n < int(SLIDE_SCAN_MAX) && lfs_dir_read(&f->lfs, &dir, &f->info) > 0) {
        if (f->info.type != LFS_TYPE_REG || strlen(f->info.name) >= SLIDE_NAME_MAX) continue;
        strcpy(f->names[n++], f->info.name);
    }
    lfs_dir_close(&f->lfs, &dir);
    f->nplay = int(slidePlaylist(f->names, size_t(n), *c, f->play, SLIDE_MAX_ITEMS));
    delete c;
    if (f->nplay == 0) { slfsClose(f); return nullptr; }
    return f;
}

int slfsCount(const SlideFs *f) { return f->nplay; }
const char *slfsName(const SlideFs *f, int i) { return f->names[f->play[i]]; }
SlideKind slfsKind(const SlideFs *f, int i) { return slideKindOf(slfsName(f, i)); }

bool slfsOpenItem(SlideFs *f, int i, SlideSrc *out) {
    slfsCloseItem(f);
    char p[8 + SLIDE_NAME_MAX];
    snprintf(p, sizeof p, "/photo/%s", slfsName(f, i));
    if (lfs_file_opencfg(&f->lfs, &f->file, p, LFS_O_RDONLY, &f->fcfg) < 0) return false;
    f->fileOpen = true;
    lfs_soff_t sz = lfs_file_size(&f->lfs, &f->file);
    if (sz <= 0) { slfsCloseItem(f); return false; }
    f->src = SlideSrc{srcRead, f, uint32_t(sz)};
    *out = f->src;
    return true;
}
