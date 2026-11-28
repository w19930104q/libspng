#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "spng.h"

/* Test: verify that progressive row-by-row decode matches
 * one-shot decode for first row, middle row, last row of
 * small interlaced palette+trns images */
int main(void)
{
    int failures = 0;
    uint32_t sizes[] = {3, 4, 5, 8};
    int nsizes = sizeof(sizes) / sizeof(sizes[0]);

    for (int si = 0; si < nsizes; si++) {
        uint32_t sz = sizes[si];
        printf("\n=== %ux%u: first/mid/last row comparison ===\n", sz, sz);

        /* Create PNG */
        spng_ctx *enc = spng_ctx_new(SPNG_CTX_ENCODER);
        spng_set_option(enc, SPNG_ENCODE_TO_BUFFER, 1);
        struct spng_ihdr ihdr = {0};
        ihdr.width = sz; ihdr.height = sz; ihdr.bit_depth = 8;
        ihdr.color_type = SPNG_COLOR_TYPE_INDEXED;
        ihdr.interlace_method = 1;
        spng_set_ihdr(enc, &ihdr);

        struct spng_plte plte = {0};
        plte.n_entries = 4;
        plte.entries[0].red=255; plte.entries[0].green=0;   plte.entries[0].blue=0;
        plte.entries[1].red=0;   plte.entries[1].green=255; plte.entries[1].blue=0;
        plte.entries[2].red=0;   plte.entries[2].green=0;   plte.entries[2].blue=255;
        plte.entries[3].red=128; plte.entries[3].green=128; plte.entries[3].blue=128;
        spng_set_plte(enc, &plte);

        struct spng_trns trns = {0};
        trns.n_type3_entries = 4;
        trns.type3_alpha[0] = 255;
        trns.type3_alpha[1] = 30;
        trns.type3_alpha[2] = 60;
        trns.type3_alpha[3] = 0;
        spng_set_trns(enc, &trns);

        /* Each pixel uses index (x+y)%4 for visual verification */
        unsigned char *img = malloc(sz * sz);
        for (uint32_t y = 0; y < sz; y++)
            for (uint32_t x = 0; x < sz; x++)
                img[y * sz + x] = (x + y) % 4;

        int ret = spng_encode_image(enc, 0, 0, SPNG_FMT_PNG,
                                    SPNG_ENCODE_PROGRESSIVE | SPNG_ENCODE_FINALIZE);
        struct spng_row_info row_info;
        do {
            ret = spng_get_row_info(enc, &row_info);
            if (ret) break;
            ret = spng_encode_row(enc, img + row_info.row_num * sz, sz);
        } while (!ret);
        free(img);
        size_t png_size; int err;
        unsigned char *png = spng_get_png_buffer(enc, &png_size, &err);
        spng_ctx_free(enc);

        /* One-shot decode */
        spng_ctx *d1 = spng_ctx_new(0);
        spng_set_png_buffer(d1, png, png_size);
        int fmt = SPNG_FMT_RGBA8;
        int flags = SPNG_DECODE_TRNS;
        size_t out_sz;
        spng_decoded_image_size(d1, fmt, &out_sz);
        unsigned char *oneshot = calloc(1, out_sz);
        ret = spng_decode_image(d1, oneshot, out_sz, fmt, flags);
        spng_ctx_free(d1);
        size_t row_width = out_sz / sz;

        /* Progressive decode */
        spng_ctx *d2 = spng_ctx_new(0);
        spng_set_png_buffer(d2, png, png_size);
        unsigned char *prog = calloc(1, out_sz);
        ret = spng_decode_image(d2, NULL, 0, fmt, flags | SPNG_DECODE_PROGRESSIVE);
        int calls = 0;
        do {
            ret = spng_get_row_info(d2, &row_info);
            if (ret) break;
            calls++;
            ret = spng_decode_row(d2, prog + row_info.row_num * row_width, row_width);
        } while (!ret);
        spng_ctx_free(d2);

        /* Compare row 0, middle row (sz/2), and last row (sz-1) */
        int row_ok = 1;
        for (int ri_idx = 0; ri_idx < 3; ri_idx++) {
            uint32_t row = (ri_idx == 0) ? 0 : (ri_idx == 1) ? sz/2 : sz-1;
            unsigned char *rp_o = oneshot + row * row_width;
            unsigned char *rp_p = prog + row * row_width;
            if (memcmp(rp_o, rp_p, row_width) != 0) {
                printf("  FAIL: row %u differs\n", row);
                printf("    oneshot: ");
                for (uint32_t x = 0; x < sz; x++)
                    printf("(%d,%d,%d,%d) ", rp_o[x*4], rp_o[x*4+1], rp_o[x*4+2], rp_o[x*4+3]);
                printf("\n    prog:    ");
                for (uint32_t x = 0; x < sz; x++)
                    printf("(%d,%d,%d,%d) ", rp_p[x*4], rp_p[x*4+1], rp_p[x*4+2], rp_p[x*4+3]);
                printf("\n");
                row_ok = 0;
                break;
            }
        }
        if (row_ok) {
            printf("  Row 0, %u, %u: MATCH\n", sz/2, sz-1);
        } else {
            failures++;
        }

        free(oneshot); free(prog); free(png);
    }
    printf("\n=== %d failures ===\n", failures);
    return failures ? 1 : 0;
}
