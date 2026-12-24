#include "image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned crc32(unsigned crc, const unsigned char *p, size_t n)
{
    int k;
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

static void be32(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

/* buf has 8 free bytes before the data and 4 after it. */
static int png_chunk(FILE *f, const char *type, unsigned char *buf, unsigned len)
{
    be32(buf, len);
    memcpy(buf + 4, type, 4);
    be32(buf + 8 + len, crc32(0, buf + 4, len + 4));
    return fwrite(buf, 1, len + 12, f) == len + 12;
}

/* Stored (uncompressed) deflate blocks: big files, but no library needed. */
int save_png(const char *path, const Image *im)
{
    static const unsigned char sig[8] = { 137, 'P', 'N', 'G', 13, 10, 26, 10 };
    unsigned row = 1 + im->w * 3, raw = row * im->h, pos = 0, a = 1, b = 0, i;
    unsigned char head[8 + 13 + 4] = {0}, tail[12];
    unsigned char *buf = malloc(8 + 2 + raw + (raw / 65535 + 1) * 5 + 4 + 4);
    unsigned char *p;
    FILE *f;
    int ok;

    if (!buf)
        return 0;
    p = buf + 8;
    *p++ = 0x78;
    *p++ = 0x01;
    for (i = 0; i < raw; i++) {
        unsigned x = i % row, v = 0;
        if (pos == 0) {
            unsigned n = min(raw - i, 65535u);
            *p++ = (unsigned char)(i + n == raw);
            *p++ = (unsigned char)n;
            *p++ = (unsigned char)(n >> 8);
            *p++ = (unsigned char)~n;
            *p++ = (unsigned char)(~n >> 8);
            pos = n;
        }
        if (x > 0) /* byte 0 of each row is the filter type */
            v = (im->px[(i / row) * im->w + (x - 1) / 3] >> (16 - 8 * ((x - 1) % 3))) & 255;
        *p++ = (unsigned char)v;
        a = (a + v) % 65521;
        b = (b + a) % 65521;
        pos--;
    }
    be32(p, b << 16 | a);
    p += 4;

    be32(head + 8, im->w);
    be32(head + 12, im->h);
    head[16] = 8; /* bits per channel */
    head[17] = 2; /* RGB */

    f = fopen(path, "wb");
    ok = f && fwrite(sig, 1, 8, f) == 8
           && png_chunk(f, "IHDR", head, 13)
           && png_chunk(f, "IDAT", buf, (unsigned)(p - buf - 8))
           && png_chunk(f, "IEND", tail, 0);
    if (f && fclose(f))
        ok = 0;
    free(buf);
    return ok;
}

int save_bmp(const char *path, const Image *im)
{
    BITMAPFILEHEADER fh = {0};
    BITMAPINFOHEADER ih = {0};
    DWORD size = im->w * im->h * 4;
    FILE *f = fopen(path, "wb");
    int ok, y;

    if (!f)
        return 0;
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + size;
    ih.biSize = sizeof ih;
    ih.biWidth = im->w;
    ih.biHeight = im->h;
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    ih.biSizeImage = size;
    ok = fwrite(&fh, sizeof fh, 1, f) == 1 && fwrite(&ih, sizeof ih, 1, f) == 1;
    for (y = im->h - 1; ok && y >= 0; y--)
        ok = fwrite(im->px + y * im->w, 4, im->w, f) == (size_t)im->w;
    if (fclose(f))
        ok = 0;
    return ok;
}
