#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "spng.h"

static unsigned char *create_test_png(uint32_t w, uint32_t h, size_t *png_size)
{
    spng_ctx *enc = spng_ctx_new(SPNG_CTX_ENCODER);
    spng_set_option(enc, SPNG_ENCODE_TO_BUFFER, 1);
    struct spng_ihdr ihdr = {0};
    ihdr.width = w; ihdr.height = h; ihdr.bit_depth = 8;
    ihdr.color_type = SPNG_COLOR_TYPE_INDEXED;
    ihdr.interlace_method = 1;
    spng_set_ihdr(enc, &ihdr);

    struct spng_plte plte = {0};
    plte.n_entries = 4;
    plte.entries[0].red = 255; plte.entries[0].green = 0;   plte.entries[0].blue = 0;
    plte.entries[1].red = 0;   plte.entries[1].green = 255; plte.entries[1].blue = 0;
    plte.entries[2].red = 0;   plte.entries[2].green = 0;   plte.entries[2].blue = 255;
    plte.entries[3].red = 0;   plte.entries[3].green = 0;   plte.entries[3].blue = 128;
    spng_set_plte(enc, &plte);

    struct spng_trns trns = {0};
    trns.n_type3_entries = 4;
    trns.type3_alpha[0] = 255;
    trns.type3_alpha[1] = 255;
    trns.type3_alpha[2] = 255;
    trns.type3_alpha[3] = 0;
    spng_set_trns(enc, &trns);

    size_t row_size = w;
    unsigned char *image = calloc(h, row_size);
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++)
            image[y * row_size + x] = ((x + y) % 2) ? 3 : 0;

    int ret = spng_encode_image(enc, 0, 0, SPNG_FMT_PNG, SPNG_ENCODE_PROGRESSIVE | SPNG_ENCODE_FINALIZE);
    struct spng_row_info row_info;
    do {
        ret = spng_get_row_info(enc, &row_info);
        if (ret) break;
        ret = spng_encode_row(enc, image + row_info.row_num * row_size, row_size);
    } while (!ret);
    free(image);
    int err;
    unsigned char *png = spng_get_png_buffer(enc, png_size, &err);
    spng_ctx_free(enc);
    return png;
}

static void print_row(const char *label, const unsigned char *row, uint32_t w, int bytes_pp)
{
    printf("  %s: ", label);
    for (uint32_t x = 0; x < w; x++) {
        int off = x * bytes_pp;
        printf("(%d,%d,%d,%d) ", row[off], row[off+1], row[off+2], row[off+3]);
    }
    printf("\n");
}

int main(void)
{
    int failures = 0;
    uint32_t sz = 4;

    printf("=== Testing %ux%u indexed interlaced palette+trns ===\n", sz, sz);

    size_t png_size;
    unsigned char *png = create_test_png(sz, sz, &png_size);
    if (!png) { printf("FAIL: create png\n"); return 1; }

    int fmt = SPNG_FMT_RGBA8;

    /* --- One-shot WITH TRNS --- */
    {
        spng_ctx *ctx = spng_ctx_new(0);
        spng_set_png_buffer(ctx, png, png_size);
        size_t siz;
        spng_decoded_image_size(ctx, fmt, &siz);
        unsigned char *out = calloc(1, siz);
        int ret = spng_decode_image(ctx, out, siz, fmt, SPNG_DECODE_TRNS);
        spng_ctx_free(ctx);
        printf("One-shot +TRNS: ret=%d\n", ret);
        size_t rw = siz / sz;
        for (uint32_t y = 0; y < sz; y++) {
            char buf[64];
            snprintf(buf, sizeof(buf), "row %u", y);
            print_row(buf, out + y * rw, sz, 4);
        }
        free(out);
    }

    /* --- Progressive WITH TRNS --- */
    {
        spng_ctx *ctx = spng_ctx_new(0);
        spng_set_png_buffer(ctx, png, png_size);
        size_t siz;
        spng_decoded_image_size(ctx, fmt, &siz);
        unsigned char *out = calloc(1, siz);
        int ret = spng_decode_image(ctx, NULL, 0, fmt, SPNG_DECODE_TRNS | SPNG_DECODE_PROGRESSIVE);
        printf("\nProgressive +TRNS: init ret=%d\n", ret);
        size_t rw = siz / sz;
        struct spng_row_info ri;
        int row_num_log[16], pass_log[16], si_log[16];
        int cnt = 0;
        do {
            ret = spng_get_row_info(ctx, &ri);
            if (ret) break;
            row_num_log[cnt] = ri.row_num;
            pass_log[cnt] = ri.pass;
            si_log[cnt] = ri.scanline_idx;
            cnt++;
            ret = spng_decode_row(ctx, out + ri.row_num * rw, rw);
        } while (!ret);
        spng_ctx_free(ctx);
        printf("Progressive +TRNS: decoded %d rows, final ret=%d\n", cnt, ret);
        for (int i = 0; i < cnt; i++)
            printf("  call %d: pass=%d scanline_idx=%d row_num=%d\n", i, pass_log[i], si_log[i], row_num_log[i]);
        for (uint32_t y = 0; y < sz; y++) {
            char buf[64];
            snprintf(buf, sizeof(buf), "row %u", y);
            print_row(buf, out + y * rw, sz, 4);
        }
        free(out);
    }

    /* --- One-shot WITHOUT TRNS --- */
    {
        spng_ctx *ctx = spng_ctx_new(0);
        spng_set_png_buffer(ctx, png, png_size);
        size_t siz;
        spng_decoded_image_size(ctx, fmt, &siz);
        unsigned char *out = calloc(1, siz);
        int ret = spng_decode_image(ctx, out, siz, fmt, 0);
        spng_ctx_free(ctx);
        printf("\nOne-shot NO_TRNS: ret=%d\n", ret);
        size_t rw = siz / sz;
        for (uint32_t y = 0; y < sz; y++) {
            char buf[64];
            snprintf(buf, sizeof(buf), "row %u", y);
            print_row(buf, out + y * rw, sz, 4);
        }
        free(out);
    }

    /* --- Progressive WITHOUT TRNS --- */
    {
        spng_ctx *ctx = spng_ctx_new(0);
        spng_set_png_buffer(ctx, png, png_size);
        size_t siz;
        spng_decoded_image_size(ctx, fmt, &siz);
        unsigned char *out = calloc(1, siz);
        int ret = spng_decode_image(ctx, NULL, 0, fmt, SPNG_DECODE_PROGRESSIVE);
        printf("\nProgressive NO_TRNS: init ret=%d\n", ret);
        size_t rw = siz / sz;
        struct spng_row_info ri;
        int cnt = 0;
        do {
            ret = spng_get_row_info(ctx, &ri);
            if (ret) break;
            cnt++;
            ret = spng_decode_row(ctx, out + ri.row_num * rw, rw);
        } while (!ret);
        spng_ctx_free(ctx);
        for (uint32_t y = 0; y < sz; y++) {
            char buf[64];
            snprintf(buf, sizeof(buf), "row %u", y);
            print_row(buf, out + y * rw, sz, 4);
        }
        free(out);
    }

    free(png);
    return 0;
}
