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

#define TEST_ASSERT(cond, msg) do { \
    if(!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); return 1; } \
} while(0)

static unsigned char *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return NULL; }
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    rewind(f);
    unsigned char *buf = malloc(*len);
    if (!buf) { fclose(f); return NULL; }
    fread(buf, 1, *len, f);
    fclose(f);
    return buf;
}

int main(void)
{
    int failures = 0;
    const char *paths[] = {
        "tests/images/prog_trns_i1x1.png",
        "tests/images/prog_trns_i2x2.png",
        "tests/images/prog_trns_i3x3.png",
        "tests/images/prog_trns_i4x4.png",
        "tests/images/prog_trns_i5x5.png",
        "tests/images/prog_trns_i8x8.png",
    };
    int npaths = sizeof(paths) / sizeof(paths[0]);
    int fmt = SPNG_FMT_RGBA8;
    int flags = SPNG_DECODE_TRNS;

    for (int pi = 0; pi < npaths; pi++) {
        printf("\n=== %s ===\n", paths[pi]);

        size_t png_size;
        unsigned char *png = read_file(paths[pi], &png_size);
        if (!png) { failures++; continue; }
        printf("  File: %zu bytes\n", png_size);

        /* --- One-shot decode --- */
        spng_ctx *ctx1 = spng_ctx_new(0);
        spng_set_png_buffer(ctx1, png, png_size);

        struct spng_ihdr ihdr;
        spng_get_ihdr(ctx1, &ihdr);
        uint32_t w = ihdr.width, h = ihdr.height;
        printf("  Image: %ux%u depth=%u color=%u interlace=%u\n",
               w, h, ihdr.bit_depth, ihdr.color_type, ihdr.interlace_method);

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

        size_t row_width = prog_sz / h;
        int row_nums[256];
        int row_count = 0;
        struct spng_row_info row_info;

        /* Capture first row info for stride/dimension check */
        ret = spng_get_row_info(ctx2, &row_info);
        if (ret) {
            fprintf(stderr, "  get_row_info (first) failed: %s\n", spng_strerror(ret));
            spng_ctx_free(ctx2); free(prog); free(oneshot); free(png); failures++; continue;
        }
        int first_pass = row_info.pass;
        unsigned first_row_num = row_info.row_num;

        do {
            row_nums[row_count++] = row_info.row_num;
            ret = spng_decode_row(ctx2, prog + row_info.row_num * row_width, row_width);
            if (ret) break;
            ret = spng_get_row_info(ctx2, &row_info);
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

        /* 2. Row stride: row_width should equal image_width */
        {
            size_t expected_row = oneshot_sz / h;
            if (row_width != expected_row) {
                printf("  FAIL: row_width=%zu expected=%zu\n", row_width, expected_row);
                failures++;
            } else {
                printf("  Row stride: %zu bytes OK\n", row_width);
            }
        }

        /* 3. Compare full images */
        if (memcmp(oneshot, prog, oneshot_sz) != 0) {
            printf("  FAIL: image data mismatch\n");
            for (uint32_t y = 0; y < h; y++) {
                for (uint32_t x = 0; x < w; x++) {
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

        /* 4. Row info: verify all output rows are covered */
        {
            int seen[256] = {0};
            int ok = 1;
            for (int i = 0; i < row_count && ok; i++) {
                int rn = row_nums[i];
                if (rn < 0 || (uint32_t)rn >= h) {
                    printf("  FAIL: row_num %d out of range [0,%u)\n", rn, h);
                    ok = 0;
                }
                seen[rn]++;
            }
            if (ok) {
                for (uint32_t r = 0; r < h && ok; r++) {
                    if (seen[r] == 0) {
                        printf("  FAIL: output row %u never written\n", r);
                        ok = 0;
                    }
                }
            }
            if (ok) {
                printf("  Row info: PASS (%d scanlines -> %u output rows, all covered)\n",
                       row_count, h);
            } else {
                failures++;
            }
        }

        /* 5. Compare first row, middle row, last row against one-shot */
        {
            int row_indices[] = {0, (int)h/2, (int)h-1};
            int ok = 1;
            for (int ri = 0; ri < 3 && ok; ri++) {
                uint32_t row = (uint32_t)row_indices[ri];
                unsigned char *rp_o = oneshot + row * row_width;
                unsigned char *rp_p = prog + row * row_width;
                if (memcmp(rp_o, rp_p, row_width) != 0) {
                    printf("  FAIL: row %u differs between oneshot and progressive\n", row);
                    ok = 0;
                }
            }
            if (ok) {
                printf("  Row [0, %u, %u] comparison: PASS\n", h/2, h-1);
            } else {
                failures++;
            }
        }

        /* 6. Transparency check: odd (x+y) pixels should be transparent */
        {
            int tp_err = 0;
            for (uint32_t y = 0; y < h && !tp_err; y++) {
                for (uint32_t x = 0; x < w && !tp_err; x++) {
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
