#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "spng.h"

int main(void)
{
    int failures = 0;

    /* Test 2x2: the most minimal interlaced case with multiple passes */
    {
        uint32_t w = 2, h = 2;
        printf("=== 2x2 indexed interlaced palette+trns: per-row decode trace ===\n");

        spng_ctx *enc = spng_ctx_new(SPNG_CTX_ENCODER);
        spng_set_option(enc, SPNG_ENCODE_TO_BUFFER, 1);
        struct spng_ihdr ihdr = {0};
        ihdr.width = w; ihdr.height = h; ihdr.bit_depth = 8;
        ihdr.color_type = SPNG_COLOR_TYPE_INDEXED;
        ihdr.interlace_method = 1;
        spng_set_ihdr(enc, &ihdr);

        struct spng_plte plte = {0};
        plte.n_entries = 3;
        /* Make each palette entry visually distinct */
        plte.entries[0].red=255; plte.entries[0].green=0;   plte.entries[0].blue=0;   /* red */
        plte.entries[1].red=0;   plte.entries[1].green=255; plte.entries[1].blue=0;   /* green */
        plte.entries[2].red=0;   plte.entries[2].green=0;   plte.entries[2].blue=255; /* blue */
        spng_set_plte(enc, &plte);

        struct spng_trns trns = {0};
        trns.n_type3_entries = 3;
        trns.type3_alpha[0] = 10;
        trns.type3_alpha[1] = 20;
        trns.type3_alpha[2] = 30;
        spng_set_trns(enc, &trns);

        /* Fill image: each pixel gets a different palette index to verify correctness */
        unsigned char img[] = { 0, 1, 2, 0 };
        /* Pixel (0,0)=0, (1,0)=1, (0,1)=2, (1,1)=0 */

        int ret = spng_encode_image(enc, 0, 0, SPNG_FMT_PNG, SPNG_ENCODE_PROGRESSIVE | SPNG_ENCODE_FINALIZE);
        struct spng_row_info row_info;
        size_t rsz = 2;
        do {
            ret = spng_get_row_info(enc, &row_info);
            if (ret) break;
            ret = spng_encode_row(enc, img + row_info.row_num * rsz, rsz);
        } while (!ret);
        size_t png_size;
        int err;
        unsigned char *png = spng_get_png_buffer(enc, &png_size, &err);
        spng_ctx_free(enc);

        /* --- Progressive decode with per-row trace --- */
        spng_ctx *dec = spng_ctx_new(0);
        spng_set_png_buffer(dec, png, png_size);
        int fmt = SPNG_FMT_RGBA8;

        size_t out_sz;
        spng_decoded_image_size(dec, fmt, &out_sz);
        size_t row_width = out_sz / h;
        unsigned char *prog = calloc(1, out_sz);

        ret = spng_decode_image(dec, NULL, 0, fmt, SPNG_DECODE_TRNS | SPNG_DECODE_PROGRESSIVE);
        printf("Progressive init: ret=%d\n", ret);

        struct spng_row_info ri;
        int call = 0;
        do {
            ret = spng_get_row_info(dec, &ri);
            if (ret) break;
            printf("Call %d: pass=%d scanline_idx=%d row_num=%d\n",
                   call, ri.pass, ri.scanline_idx, ri.row_num);

            /* Before decode: print current state of target row */
            printf("  Before: row %d = ", ri.row_num);
            unsigned char *rp = prog + ri.row_num * row_width;
            for (uint32_t x = 0; x < w; x++)
                printf("(%d,%d,%d,%d) ", rp[x*4], rp[x*4+1], rp[x*4+2], rp[x*4+3]);
            printf("\n");

            ret = spng_decode_row(dec, rp, row_width);

            /* After decode: print updated state */
            printf("  After:  row %d = ", ri.row_num);
            for (uint32_t x = 0; x < w; x++)
                printf("(%d,%d,%d,%d) ", rp[x*4], rp[x*4+1], rp[x*4+2], rp[x*4+3]);
            printf("\n");

            call++;
        } while (!ret);
        printf("Final ret=%d, calls=%d\n", ret, call);
        spng_ctx_free(dec);

        /* Compare with one-shot */
        spng_ctx *dec2 = spng_ctx_new(0);
        spng_set_png_buffer(dec2, png, png_size);
        unsigned char *oneshot = calloc(1, out_sz);
        ret = spng_decode_image(dec2, oneshot, out_sz, fmt, SPNG_DECODE_TRNS);
        spng_ctx_free(dec2);

        printf("\nOne-shot result:\n");
        for (uint32_t y = 0; y < h; y++) {
            printf("  row %d = ", y);
            unsigned char *rp = oneshot + y * row_width;
            for (uint32_t x = 0; x < w; x++)
                printf("(%d,%d,%d,%d) ", rp[x*4], rp[x*4+1], rp[x*4+2], rp[x*4+3]);
            printf("\n");
        }

        printf("\nProgressive result:\n");
        for (uint32_t y = 0; y < h; y++) {
            printf("  row %d = ", y);
            unsigned char *rp = prog + y * row_width;
            for (uint32_t x = 0; x < w; x++)
                printf("(%d,%d,%d,%d) ", rp[x*4], rp[x*4+1], rp[x*4+2], rp[x*4+3]);
            printf("\n");
        }

        if (memcmp(oneshot, prog, out_sz) == 0)
            printf("MATCH\n");
        else {
            printf("MISMATCH\n");
            failures++;
        }

        free(oneshot); free(prog); free(png);
    }

    return failures;
}
