/* Progressive + palette-tRNS + interlaced decode consistency test.
 *
 * Verifies that progressive row-by-row decoding produces identical results
 * to one-shot decoding for RGBA8 indexed-color interlaced PNGs with tRNS
 * transparency. Also verifies row_info consistency and correct alpha values.
 *
 * Field: "Progressive transparent PNG output shares the same commit as
 *         alpha transformation"
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spng.h"

static unsigned char *create_test_png(uint32_t width, uint32_t height, size_t *png_size)
{
    spng_ctx *enc = spng_ctx_new(SPNG_CTX_ENCODER);
    if (!enc) { fprintf(stderr, "encode ctx_new failed\n"); return NULL; }

    spng_set_option(enc, SPNG_ENCODE_TO_BUFFER, 1);

    struct spng_ihdr ihdr = {0};
    ihdr.width = width;
    ihdr.height = height;
    ihdr.bit_depth = 8;
    ihdr.color_type = SPNG_COLOR_TYPE_INDEXED;
    ihdr.interlace_method = 1; /* Adam7 */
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
    trns.type3_alpha[3] = 0;   /* entry 3 is fully transparent */
    spng_set_trns(enc, &trns);

    size_t row_size = width;
    unsigned char *image = calloc(height, row_size);
    if (!image) { spng_ctx_free(enc); return NULL; }
    for (uint32_t y = 0; y < height; y++)
        for (uint32_t x = 0; x < width; x++)
            image[y * row_size + x] = ((x + y) % 2) ? 3 : 0;

    int ret = spng_encode_image(enc, 0, 0, SPNG_FMT_PNG,
                                SPNG_ENCODE_PROGRESSIVE | SPNG_ENCODE_FINALIZE);
    if (ret) {
        fprintf(stderr, "encode init failed: %s\n", spng_strerror(ret));
        free(image); spng_ctx_free(enc); return NULL;
    }

    struct spng_row_info row_info;
    size_t src_width = row_size;
    do {
        ret = spng_get_row_info(enc, &row_info);
        if (ret) break;
        ret = spng_encode_row(enc, image + row_info.row_num * src_width, src_width);
    } while (!ret);
    if (ret != SPNG_EOI) {
        fprintf(stderr, "encode row failed: %s\n", spng_strerror(ret));
        free(image); spng_ctx_free(enc); return NULL;
    }
    free(image);

    int err;
    unsigned char *png = spng_get_png_buffer(enc, png_size, &err);
    spng_ctx_free(enc);
    if (!png) fprintf(stderr, "get_png_buffer failed: %d\n", err);
    return png;
}

int main(void)
{
    int failures = 0;
    uint32_t sizes[] = {1, 2, 3, 4, 5, 8, 16};
    int nsizes = sizeof(sizes) / sizeof(sizes[0]);
    int fmt = SPNG_FMT_RGBA8;
    int flags = SPNG_DECODE_TRNS;

    for (int si = 0; si < nsizes; si++) {
        uint32_t sz = sizes[si];
        printf("\n=== %ux%u indexed interlaced palette+trns ===\n", sz, sz);

        size_t png_size;
        unsigned char *png = create_test_png(sz, sz, &png_size);
        if (!png) { failures++; continue; }
        printf("  Encoded: %zu bytes\n", png_size);

        /* --- One-shot decode --- */
        spng_ctx *ctx1 = spng_ctx_new(0);
        spng_set_png_buffer(ctx1, png, png_size);
        size_t oneshot_sz;
        spng_decoded_image_size(ctx1, fmt, &oneshot_sz);
        unsigned char *oneshot = calloc(1, oneshot_sz);
        int ret = spng_decode_image(ctx1, oneshot, oneshot_sz, fmt, flags);
        if (ret) {
            fprintf(stderr, "  oneshot decode failed: %s\n", spng_strerror(ret));
            spng_ctx_free(ctx1); free(oneshot); free(png); failures++; continue;
        }
        spng_ctx_free(ctx1);

        /* --- Progressive decode --- */
        spng_ctx *ctx2 = spng_ctx_new(0);
        spng_set_png_buffer(ctx2, png, png_size);
        size_t prog_sz;
        spng_decoded_image_size(ctx2, fmt, &prog_sz);
        unsigned char *prog = calloc(1, prog_sz);
        ret = spng_decode_image(ctx2, NULL, 0, fmt, flags | SPNG_DECODE_PROGRESSIVE);
        if (ret) {
            fprintf(stderr, "  progressive init failed: %s\n", spng_strerror(ret));
            spng_ctx_free(ctx2); free(prog); free(oneshot); free(png); failures++; continue;
        }

        size_t row_width = prog_sz / sz;
        int row_nums[256];
        int row_count = 0;
        struct spng_row_info row_info;
        do {
            ret = spng_get_row_info(ctx2, &row_info);
            if (ret) break;
            row_nums[row_count++] = row_info.row_num;
            ret = spng_decode_row(ctx2, prog + row_info.row_num * row_width, row_width);
        } while (!ret);
        if (ret != SPNG_EOI) {
            fprintf(stderr, "  progressive decode error: %s\n", spng_strerror(ret));
            spng_ctx_free(ctx2); free(prog); free(oneshot); free(png); failures++; continue;
        }
        spng_ctx_free(ctx2);

        /* 1. Compare sizes */
        if (oneshot_sz != prog_sz) {
            printf("  FAIL: size mismatch oneshot=%zu prog=%zu\n", oneshot_sz, prog_sz);
            failures++;
        } else {
            printf("  Size: %zu bytes OK\n", oneshot_sz);
        }

        /* 2. Compare full images */
        if (memcmp(oneshot, prog, oneshot_sz) != 0) {
            printf("  FAIL: image data mismatch\n");
            for (uint32_t y = 0; y < sz; y++) {
                for (uint32_t x = 0; x < sz; x++) {
                    size_t off = y * row_width + x * 4;
                    if (memcmp(oneshot + off, prog + off, 4) != 0) {
                        printf("    First diff: pixel (%u,%u) oneshot=(%d,%d,%d,%d) prog=(%d,%d,%d,%d)\n",
                               x, y,
                               oneshot[off], oneshot[off+1], oneshot[off+2], oneshot[off+3],
                               prog[off], prog[off+1], prog[off+2], prog[off+3]);
                        goto mismatch_done;
                    }
                }
            }
mismatch_done:
            failures++;
        } else {
            printf("  Full image comparison: PASS\n");
        }

        /* 3. Row info: Adam7 may write the same row multiple times from
         *    different passes. Every output row must appear at least once. */
        {
            int seen[256] = {0};
            int ok = 1;
            for (int i = 0; i < row_count && ok; i++) {
                int rn = row_nums[i];
                if (rn < 0 || rn >= (int)sz) {
                    printf("  FAIL: row_num %d out of range [0,%u)\n", rn, sz);
                    ok = 0;
                }
                seen[rn]++;
            }
            if (ok) {
                for (uint32_t r = 0; r < sz && ok; r++) {
                    if (seen[r] == 0) {
                        printf("  FAIL: output row %u never written\n", r);
                        ok = 0;
                    }
                }
            }
            if (ok) {
                printf("  Row info: PASS (%d scanlines → %u output rows, all covered)\n",
                       row_count, sz);
            } else {
                failures++;
            }
        }

        /* 4. Compare first row, middle row, last row against one-shot */
        {
            int row_indices[] = {0, (int)sz/2, (int)sz-1};
            int ok = 1;
            for (int ri = 0; ri < 3 && ok; ri++) {
                uint32_t row = row_indices[ri];
                unsigned char *rp_o = oneshot + row * row_width;
                unsigned char *rp_p = prog + row * row_width;
                if (memcmp(rp_o, rp_p, row_width) != 0) {
                    printf("  FAIL: row %u differs between oneshot and progressive\n", row);
                    ok = 0;
                }
            }
            if (ok) {
                printf("  Row [0, %u, %u] comparison: PASS\n", sz/2, sz-1);
            } else {
                failures++;
            }
        }

        /* 5. Transparency check on progressive output */
        {
            int tp_err = 0;
            for (uint32_t y = 0; y < sz && !tp_err; y++) {
                for (uint32_t x = 0; x < sz && !tp_err; x++) {
                    size_t off = y * row_width + x * 4;
                    if ((x + y) % 2) {
                        /* entry 3: should be transparent (alpha=0) */
                        if (prog[off+3] != 0) {
                            printf("  FAIL: pixel (%u,%u) alpha=%d (expected 0, transparent)\n",
                                   x, y, prog[off+3]);
                            tp_err = 1;
                        }
                    } else {
                        /* entry 0: red (255,0,0,255) */
                        if (prog[off] != 255 || prog[off+1] != 0 ||
                            prog[off+2] != 0 || prog[off+3] != 255) {
                            printf("  FAIL: pixel (%u,%u) got (%d,%d,%d,%d) expected (255,0,0,255)\n",
                                   x, y, prog[off], prog[off+1], prog[off+2], prog[off+3]);
                            tp_err = 1;
                        }
                    }
                }
            }
            if (!tp_err) printf("  Transparency check: PASS\n");
            else failures++;
        }

        free(oneshot); free(prog); free(png);
    }

    printf("\n=== %d failures ===\n", failures);
    return failures ? 1 : 0;
}
