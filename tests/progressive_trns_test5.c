#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "spng.h"

/* Test RGB8 and other formats */
int main(void)
{
    int failures = 0;

    /* Test truecolor + tRNS (non-indexed transparency) */
    {
        uint32_t sz = 4;
        printf("=== %ux%u truecolor interlaced + tRNS ===\n", sz, sz);

        spng_ctx *enc = spng_ctx_new(SPNG_CTX_ENCODER);
        spng_set_option(enc, SPNG_ENCODE_TO_BUFFER, 1);
        struct spng_ihdr ihdr = {0};
        ihdr.width = sz; ihdr.height = sz; ihdr.bit_depth = 8;
        ihdr.color_type = SPNG_COLOR_TYPE_TRUECOLOR;
        ihdr.interlace_method = 1;
        spng_set_ihdr(enc, &ihdr);

        struct spng_trns trns = {0};
        trns.red = 0; trns.green = 255; trns.blue = 0; /* green is transparent */
        spng_set_trns(enc, &trns);

        /* Image: alternating green and red pixels */
        unsigned char img[4 * 3 * 4]; /* 4x4 RGB */
        for (uint32_t y = 0; y < sz; y++)
            for (uint32_t x = 0; x < sz; x++) {
                size_t off = (y * sz + x) * 3;
                if ((x + y) % 2) {
                    img[off]=0; img[off+1]=255; img[off+2]=0; /* green (transparent) */
                } else {
                    img[off]=255; img[off+1]=0; img[off+2]=0; /* red */
                }
            }

        int ret = spng_encode_image(enc, img, sizeof(img), SPNG_FMT_RGB8,
                                    SPNG_ENCODE_FINALIZE);
        if (ret) { printf("encode failed: %s\n", spng_strerror(ret)); failures++; }
        else {
            size_t png_size; int err;
            unsigned char *png = spng_get_png_buffer(enc, &png_size, &err);
            spng_ctx_free(enc);

            /* One-shot RGBA8 + TRNS */
            spng_ctx *d1 = spng_ctx_new(0);
            spng_set_png_buffer(d1, png, png_size);
            int fmt = SPNG_FMT_RGBA8;
            size_t out_sz; spng_decoded_image_size(d1, fmt, &out_sz);
            unsigned char *oneshot = calloc(1, out_sz);
            ret = spng_decode_image(d1, oneshot, out_sz, fmt, SPNG_DECODE_TRNS);
            spng_ctx_free(d1);
            size_t rw = out_sz / sz;

            /* Progressive RGBA8 + TRNS */
            spng_ctx *d2 = spng_ctx_new(0);
            spng_set_png_buffer(d2, png, png_size);
            unsigned char *prog = calloc(1, out_sz);
            ret = spng_decode_image(d2, NULL, 0, fmt, SPNG_DECODE_TRNS | SPNG_DECODE_PROGRESSIVE);
            struct spng_row_info ri;
            do {
                ret = spng_get_row_info(d2, &ri);
                if (ret) break;
                ret = spng_decode_row(d2, prog + ri.row_num * rw, rw);
            } while (!ret);
            spng_ctx_free(d2);

            if (memcmp(oneshot, prog, out_sz) == 0) {
                printf("  RGBA8+TRNS: MATCH\n");
                /* Check that green pixels have alpha=0 */
                int tp_ok = 1;
                for (uint32_t y = 0; y < sz && tp_ok; y++)
                    for (uint32_t x = 0; x < sz && tp_ok; x++) {
                        size_t off = (y * sz + x) * 4;
                        if ((x + y) % 2 && prog[off+3] != 0) {
                            printf("  FAIL: pixel (%u,%u) alpha=%d expected 0\n",
                                   x, y, prog[off+3]);
                            tp_ok = 0;
                        }
                    }
                if (tp_ok) printf("  Green pixels transparent: PASS\n");
            } else {
                printf("  FAIL: mismatch\n");
                failures++;
            }

            free(oneshot); free(prog);
            free(png);
        }
    }

    printf("\n=== %d failures ===\n", failures);
    return failures ? 1 : 0;
}
