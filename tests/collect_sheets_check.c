// runtime/collect_sheets.c's core on a sheet made here (no game data): a 2x2 grid of 80x80 BC7 cells (the game's cell
// size) with 5 mips, grown to 8 cells with pictures in cells 4, 5 and 7 and none in cell 6. Checks the header (cell
// table, records, texture section, footer), that the old cells keep their blocks in every mip, where the new blocks
// land, that a new cell without a picture stays empty, and that from mip 3 (10-pixel cells, off the 4-pixel block grid)
// no picture is put in, so none spills into a cell beside it. Sheets whose footer doesn't fit their data are refused.
// The block-linear copies are a small reference of this file's own (GOBs of 64 bytes x 8 rows, block heights from
// runtime/nvn_tex.c); the runtime's own tiler (tex_deswizzle.c) needs the Vulkan headers. Prints "ok" and exits 0.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "collect_sheets.h"
#include "nvn_tex.h"

const char *cfg_get(const char *k) { (void)k; return NULL; }

static uint64_t addr(uint32_t xb, uint32_t y, uint32_t wg, uint32_t bh) {
    uint32_t bhr = 8 * bh;
    return (uint64_t)(y / bhr) * wg * 512 * bh + (uint64_t)(xb / 64) * 512 * bh + ((y % bhr) / 8) * 512 +
           ((xb % 64) / 32) * 256 + ((y % 8) / 2) * 64 + ((xb % 32) / 16) * 32 + (y % 2) * 16 + (xb % 16);
}

static int copy(const nvn_texdesc *d, unsigned level, uint8_t *storage, uint8_t *lin, size_t pitch, int to_lin) {
    uint32_t mw = d->width >> level ? d->width >> level : 1, mh = d->height >> level ? d->height >> level : 1;
    uint32_t rb = (mw + 3) / 4 * 16, rows = (mh + 3) / 4, wg = (rb + 63) / 64;
    unsigned th, td;
    nvn_tex_level_tiles(d, level, &th, &td);
    uint8_t *base = storage + nvn_tex_level_offset(d, level);
    for (uint32_t y = 0; y < rows; y++)
        for (uint32_t x = 0; x < rb; x++) {
            uint8_t *t = base + addr(x, y, wg, 1u << th);
            if (to_lin) lin[(size_t)y * pitch + x] = *t;
            else *t = lin[(size_t)y * pitch + x];
        }
    return 0;
}
int nvn_deswizzle(const nvn_texdesc *d, unsigned level, unsigned layer, const void *src, void *dst, size_t pitch) {
    (void)layer;
    return copy(d, level, (uint8_t *)src, dst, pitch, 1);
}
int nvn_swizzle(const nvn_texdesc *d, unsigned level, unsigned layer, const void *src, size_t pitch, void *dst) {
    (void)layer;
    return copy(d, level, dst, (uint8_t *)src, pitch, 0);
}

#define FAIL(...) do { printf(__VA_ARGS__); printf("\n"); return 1; } while (0)
#define BLK(x) (((x) + 3) / 4)
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static float rdf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
static void wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void wrf(uint8_t *p, float v) { memcpy(p, &v, 4); }

enum { SHEET_W = 160, SHEET_H = 160, COLS = 2, ROWS = 2, CW = 80, CH = 80, MIPS = 5, CELLS = 4, WHOLE_MIPS = 3 };

static nvn_texdesc desc(uint32_t h) {
    nvn_texdesc t;
    memset(&t, 0, sizeof t);
    t.target = 1;
    t.format = 77;
    t.width = SHEET_W;
    t.height = h;
    t.depth = 1;
    t.levels = MIPS;
    return t;
}
static uint32_t side(uint32_t v, unsigned m) { return v >> m ? v >> m : 1; }

static uint32_t rnd = 12345;
static uint8_t next(void) { rnd = rnd * 1103515245u + 12345u; return (uint8_t)(rnd >> 16); }

int main(void) {
    // the sheet: header page, texture, footer page
    nvn_texdesc d = desc(SHEET_H);
    nvn_texlayout L;
    nvn_tex_layout(&d, &L);
    uint32_t size = (uint32_t)((L.size + 0xfff) & ~0xfffull), sec = 0x214 + CELLS * 0x1c;
    size_t n = 0x1000 + size + 0x1000;
    uint8_t *s = calloc(1, n);
    memcpy(s, "LAHD", 4);
    wr32(s + 0x24, sec);
    wr32(s + 0x1e8, CELLS);
    wr32(s + 0x1f0, COLS);
    wr32(s + 0x1f4, ROWS);
    wrf(s + 0x1f8, 1.0f / COLS);
    wrf(s + 0x1fc, 1.0f / ROWS);
    wr32(s + 0x200, 0x2c);
    for (int k = 0; k < CELLS; k++) {
        uint8_t *r = s + 0x214 + k * 0x1c;
        wrf(r, 1);
        wrf(r + 4, 1);
        wrf(r + 8, (float)((CW - 1) / (double)SHEET_W));
        wrf(r + 12, (float)((CH - 1) / (double)SHEET_H));
        wrf(r + 16, (float)(((k % COLS) * CW + 0.5) / SHEET_W));
        wrf(r + 20, (float)(((k / COLS) * CH + 0.5) / SHEET_H));
        uint16_t wh[2] = {CW, CH};
        memcpy(r + 24, wh, 4);
    }
    wr32(s + sec, 0x18);
    wr32(s + sec + 0x1c, 0x1000 - sec);
    wr32(s + sec + 0x20, size + 0x1000);
    uint8_t *old_lin[MIPS];
    for (unsigned m = 0; m < MIPS; m++) {
        uint32_t rb = BLK(side(SHEET_W, m)) * 16, rows = BLK(side(SHEET_H, m));
        old_lin[m] = malloc((size_t)rb * rows);
        for (size_t i = 0; i < (size_t)rb * rows; i++) old_lin[m][i] = next();
        nvn_swizzle(&d, m, 0, old_lin[m], rb, s + 0x1000);
    }
    uint32_t foot[9] = {size, 0x1000, SHEET_W, SHEET_H, 1, 1, 77, MIPS, 10001};
    memcpy(s + n - 40, foot, 36);
    memcpy(s + n - 4, "LBIM", 4);
    CollectSheetInfo si;
    if (collect_sheet_parse(s, n, &si) || si.count != CELLS || si.cw != CW || si.ch != CH || si.base != 0x1000)
        FAIL("the made sheet doesn't parse");

    // a footer that claims more texture than its data holds (the copies would read past it)
    {
        uint8_t *h = malloc(n);
        memcpy(h, s, n);
        wr32(h + n - 40 + 8, 4096);   // width 4096 in the same data
        if (!collect_sheet_parse(h, n, &si)) FAIL("a footer larger than its data is taken");
        free(h);
    }
    // a sheet wider than 4096 with all its data is refused; the same at 4096 is taken
    for (uint32_t wide = 4096; wide <= 8192; wide += 4096) {
        nvn_texdesc wd = desc(SHEET_H);
        wd.width = wide;
        nvn_texlayout wl;
        nvn_tex_layout(&wd, &wl);
        uint32_t wsize = (uint32_t)((wl.size + 0xfff) & ~0xfffull);
        size_t wn = 0x1000 + (size_t)wsize + 0x1000;
        uint8_t *h = calloc(1, wn);
        memcpy(h, s, 0x1000);
        wr32(h + sec + 0x20, wsize + 0x1000);
        uint32_t wfoot[9] = {wsize, 0x1000, wide, SHEET_H, 1, 1, 77, MIPS, 10001};
        memcpy(h + wn - 40, wfoot, 36);
        memcpy(h + wn - 4, "LBIM", 4);
        int r = collect_sheet_parse(h, wn, &si);
        free(h);
        if (wide == 4096 && (r || si.cw != wide / COLS)) FAIL("a sheet 4096 wide is refused");
        if (wide == 8192 && !r) FAIL("a sheet wider than 4096 is taken");
    }
    if (collect_sheet_parse(s, n, &si) || collect_sheet_whole_mips(&si) != 3) FAIL("80x80 cells: not 3 whole-block mips");

    // growing by nothing gives the same file
    size_t on = 0;
    uint8_t *same = collect_sheet_grow(s, n, CELLS, NULL, 0, &on);
    if (!same || on != n || memcmp(same, s, n)) FAIL("a sheet grown by nothing is not the same file");
    free(same);

    // three DDS files of one cell: 5 mips of random blocks each, for cells 7, 4 and 5 (out of order); cell 6 gets none
    size_t dn = 148;
    for (unsigned m = 0; m < MIPS; m++) dn += (size_t)BLK(side(CW, m)) * BLK(side(CH, m)) * 16;
    enum { PICS = 3, GROWN = 8, GH = 320 };
    static const uint32_t cells[PICS] = {7, 4, 5};
    uint8_t *dds[PICS];
    CollectSheetPic pics[PICS];
    memset(pics, 0, sizeof pics);
    for (int k = 0; k < PICS; k++) {
        dds[k] = calloc(1, dn);
        memcpy(dds[k], "DDS ", 4);
        wr32(dds[k] + 12, CH);
        wr32(dds[k] + 16, CW);
        wr32(dds[k] + 28, MIPS);
        memcpy(dds[k] + 84, "DX10", 4);
        wr32(dds[k] + 128, 98);
        for (size_t i = 148; i < dn; i++) dds[k][i] = next();
        pics[k].cell = cells[k];
        if (collect_sheet_dds(dds[k], dn, CW, CH, pics[k].mip, &pics[k].nmips) || pics[k].nmips != MIPS)
            FAIL("dds %d not read", k);
    }
    const uint8_t *tmp[16];
    uint32_t tn;
    if (collect_sheet_dds(dds[0], dn, CW * 2, CH, tmp, &tn) != -2) FAIL("a DDS of another size is not refused");

    uint8_t *g = collect_sheet_grow(s, n, GROWN, pics, PICS, &on);
    CollectSheetInfo gi;
    if (!g || collect_sheet_parse(g, on, &gi)) FAIL("the grown sheet doesn't parse");
    if (gi.count != GROWN || gi.rows != 4 || gi.h != GH || gi.w != SHEET_W || gi.mips != MIPS)
        FAIL("grown cell table / footer");
    if (gi.sec != 0x214 + GROWN * 0x1c || rd32(g + gi.sec) != 0x18) FAIL("texture section not moved after the records");
    if (fabs(rdf(g + 0x214 + 7 * 0x1c + 20) - (3 * CH + 0.5) / (double)GH) > 1e-7 ||
        fabs(rdf(g + 0x214 + 7 * 0x1c + 16) - (CW + 0.5) / (double)SHEET_W) > 1e-7 ||
        fabs(rdf(g + 0x214 + 0 * 0x1c + 12) - (CH - 1) / (double)GH) > 1e-7)
        FAIL("records not made for the new height");
    if (fabs(rdf(g + 0x1fc) - 1 / 4.0) > 1e-7) FAIL("1/rows");
    nvn_texdesc gd = desc(GH);
    static const uint8_t zero[16];
    for (unsigned m = 0; m < MIPS; m++) {
        uint32_t rb = BLK(side(SHEET_W, m)) * 16, rows = BLK(side(GH, m)), orows = BLK(side(SHEET_H, m));
        uint8_t *lin = malloc((size_t)rb * rows);
        nvn_deswizzle(&gd, m, 0, g + gi.base, lin, rb);
        if (memcmp(lin, old_lin[m], (size_t)rb * orows)) FAIL("mip %u: the old cells' blocks changed", m);
        if (m >= WHOLE_MIPS) {   // off the block grid: nothing put in, the new rows empty
            for (size_t i = (size_t)rb * orows; i < (size_t)rb * rows; i++)
                if (lin[i]) FAIL("mip %u: a picture was put in off the block grid", m);
            free(lin);
            continue;
        }
        uint32_t pw = BLK(side(CW, m)), ph = BLK(side(CH, m));
        for (uint32_t c = CELLS; c < GROWN; c++) {
            const uint8_t *pm = NULL;
            for (int k = 0; k < PICS; k++)
                if (pics[k].cell == c) pm = pics[k].mip[m];
            uint32_t by = ((c / COLS) * CH >> m) / 4, bx = ((c % COLS) * CW >> m) / 4;
            for (uint32_t y = 0; y < ph; y++)
                for (uint32_t x = 0; x < pw; x++) {
                    const uint8_t *got = lin + (size_t)(by + y) * rb + (bx + x) * 16;
                    if (memcmp(got, pm ? pm + ((size_t)y * pw + x) * 16 : zero, 16))
                        FAIL("mip %u: cell %u block %u,%u is not %s", m, c, x, y, pm ? "its picture's" : "empty");
                }
        }
        free(lin);
    }
    printf("ok: %zu -> %zu bytes\n", n, on);
    return 0;
}
