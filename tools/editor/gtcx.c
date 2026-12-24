/* gtcx - LEGO Racers 2 GAMEDATA.GTC extractor
 * usage: gtcx <gamedir> <outdir> [name-substring]
 * Format (from lr2.exe FUN_004a4930 / FUN_004e7bb0):
 *  FileList.Inf: N x {char name[0x80]; u32 voffset; u32 size;}
 *  Compress.Inf: chunk i (0x20000 bytes of virtual space) = {u32 gtcoff; u32 complen; u32 readlen; u32 ?; u32 ?}
 *     readlen >= 0x20000 -> stored raw. Else compressed stream is the last complen bytes of the readlen block.
 *  LZ: 32-bit LE flag words, LSB first. 0=literal. 1 then 0 = short match (8-bit back offset, len 2..5),
 *      1 then 1 = long match (13/14-bit offset, len 3..9 / 7-bit / 16-bit), len code 1 = end.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include <errno.h>

typedef uint8_t u8; typedef uint32_t u32;

/* s..send = packed bytes; base = start of the whole output, so a damaged file can never read or write outside the buffers
 * (the output has 0x40000 bytes of slack, more than the longest match) */
static size_t lz(const u8 *s, const u8 *send, u8 *d, u8 *dend, const u8 *base) {
    u8 *d0 = d;
    u32 f; int n;
    /* same order as the game: shift, then refill */
#define NEXT() do { n--; f >>= 1; if (n == 0) { n = 32; f = s[0] | s[1]<<8 | s[2]<<16 | (u32)s[3]<<24; s += 4; } } while(0)
    f = s[0] | s[1]<<8 | s[2]<<16 | (u32)s[3]<<24; s += 4; n = 32;
    for (;;) {
        if (d >= dend || s >= send) return d - d0;
        if (!(f & 1)) { *d++ = *s++; }
        else {
            NEXT();
            if (!(f & 1)) {
                const u8 *p = d - 256 + *s++;
                int len = 2;
                NEXT();
                if (f & 1) len += 2;
                NEXT();
                if (f & 1) len += 1;
                if (p < base) return d - d0;
                for (int i = 0; i < len; i++) d[i] = p[i];
                d += len;
            } else {
                u32 v = s[0] | s[1] << 8; s += 2;
                u32 len = v & 7;
                const u8 *p = d + (int)((v >> 3) | 0xffffe000);
                if (len == 0) {
                    u8 b = *s++;
                    if (b & 0x80) p -= 0x2000;
                    len = b & 0x7f;
                    if (len == 1) return d - d0;
                    if (len == 0) { len = s[0] | s[1] << 8; s += 2; }
                    else len += 2;
                } else len += 2;
                if (p < base) return d - d0;
                for (u32 i = 0; i < len; i++) d[i] = p[i];
                d += len;
            }
        }
        NEXT();
    }
}

/* names come from the archive: only plain relative paths may leave it */
static int safe_name(const char *n) {
    if (!*n || *n == '/' || strchr(n, ':')) return 0;
    for (const char *p = n; *p; p = strchr(p, '/') ? strchr(p, '/') + 1 : p + strlen(p))
        if (!strncmp(p, "..", 2) && (p[2] == '/' || !p[2])) return 0;
    return 1;
}
static u8 *slurp(const char *path, long *len) {
    FILE *f = fopen(path, "rb"); if (!f) { perror(path); return NULL; }
    fseek(f, 0, SEEK_END); *len = ftell(f); rewind(f);
    u8 *b = *len > 0 ? calloc((size_t)*len + 16, 1) : NULL;
    if (!b || fread(b, 1, (size_t)*len, f) != (size_t)*len) { fprintf(stderr, "%s: cannot read\n", path); free(b); b = NULL; }
    fclose(f); return b;
}

static void mkdirs(char *path) {
    for (char *p = path + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(path, 0755); *p = '/'; }
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: gtcx gamedir outdir [filter]\n"); return 1; }
    char pth[1024];
    snprintf(pth, sizeof pth, "%s/Compress.Inf", argv[1]);
    long clen, glen;
    u32 (*ci)[5] = (u32 (*)[5])slurp(pth, &clen); if (!ci) return 1;
    long cn = clen / 20;
    snprintf(pth, sizeof pth, "%s/GAMEDATA.GTC", argv[1]);
    u8 *g = slurp(pth, &glen); if (!g) return 1;
    /* decompress all chunks into virtual space */
    size_t vlen = (size_t)cn * 0x20000;
    u8 *v = calloc(vlen + 0x40000, 1); if (!v) { fprintf(stderr, "out of memory\n"); return 1; }
    int bad = 0;
    for (long i = 0; i < cn; i++) {
        u32 off = ci[i][0], cl = ci[i][1], rl = ci[i][2];
        u8 *dst = v + (size_t)i * 0x20000;
        if ((uint64_t)off + rl > (uint64_t)glen || (rl < 0x20000 ? cl > rl : (uint64_t)off + 0x20000 > (uint64_t)glen)) { bad++; fprintf(stderr, "chunk %ld: outside the archive\n", i); continue; }
        if (rl >= 0x20000) memcpy(dst, g + off, 0x20000);
        else {
            size_t got = lz(g + off + rl - cl, g + off + rl, dst, dst + 0x20000 + 0x100, v);
            if (got != 0x20000 && i != cn - 1) { bad++; if (bad < 10) fprintf(stderr, "chunk %ld: got %zx\n", i, got); }
        }
    }
    fprintf(stderr, "%ld chunks, %d bad\n", cn, bad);
    snprintf(pth, sizeof pth, "%s/FileList.Inf", argv[1]);
    FILE *fl = fopen(pth, "rb"); if (!fl) { perror(pth); return 1; }
    u8 e[0x88]; int nf = 0;
    while (fread(e, 0x88, 1, fl) == 1) {
        char name[0x81]; memcpy(name, e, 0x80); name[0x80] = 0;
        u32 vo = *(u32 *)(e + 0x80), sz = *(u32 *)(e + 0x84);
        if (argc > 3 && !strstr(name, argv[3])) continue;
        for (char *p = name; *p; p++) if (*p == '\\') *p = '/';
        if (!safe_name(name)) { fprintf(stderr, "skipped unsafe name: %s\n", name); continue; }
        if (snprintf(pth, sizeof pth, "%s/%s", argv[2], name) >= (int)sizeof pth) { fprintf(stderr, "path too long: %s\n", name); continue; }
        mkdirs(pth);
        FILE *o = fopen(pth, "wb");
        if (!o) { perror(pth); continue; }
        if ((size_t)vo + sz <= vlen) fwrite(v + vo, 1, sz, o);
        fclose(o); nf++;
    }
    fprintf(stderr, "%d files\n", nf);
    return 0;
}
