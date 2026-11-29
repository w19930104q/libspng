/* Regression test: palette + tRNS encode-decode roundtrip with extra stride.
 *
 * Verifies that after encoding an indexed-color image with tRNS (transparency)
 * using progressive encoding and extra row stride, the decoded palette index
 * transparency values are consistent with the original tRNS alpha entries.
 *
 * Scene: "encoder stride shift palette transparency info submitted with rows"
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <spng.h>

#define TEST_ASSERT(cond, msg) do { \
    if(!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); return 1; } \
} while(0)

/* Pack indices into PNG-format bytes for sub-8-bit depths.
   dst_stride may be larger than the packed width (extra stride). */
static void pack_indices(unsigned char *dst, const unsigned char *src,
                         uint32_t width, uint32_t height,
                         uint8_t bit_depth, uint32_t src_stride,
                         uint32_t dst_stride)
{
    uint32_t samples_per_byte = 8 / bit_depth;
    uint32_t packed_width = (width + samples_per_byte - 1) / samples_per_byte;
    uint32_t x, y;

    for(y = 0; y < height; y++) {
        memset(dst + y * dst_stride, 0, dst_stride);
        for(x = 0; x < width; x++) {
            uint8_t idx = src[y * src_stride + x];
            uint32_t byte_pos = x / samples_per_byte;
            uint32_t bit_pos = (samples_per_byte - 1 - (x % samples_per_byte)) * bit_depth;
            dst[y * dst_stride + byte_pos] |= (uint8_t)(idx << bit_pos);
        }
    }
}

static int test_roundtrip(const char *label,
                          uint32_t width, uint32_t height,
                          uint8_t bit_depth, uint32_t n_plte,
                          int progressive, uint32_t src_stride,
                          uint32_t png_stride)
{
    int ret;
    struct spng_ihdr ihdr = { width, height, bit_depth, SPNG_COLOR_TYPE_INDEXED, 0, 0, 0 };
    struct spng_plte plte;
    struct spng_trns trns;
    uint32_t i, x, y;

    plte.n_entries = n_plte;
    for(i = 0; i < n_plte; i++) {
        plte.entries[i].red   = (uint8_t)(i * 13);
        plte.entries[i].green = (uint8_t)(i * 29);
        plte.entries[i].blue  = (uint8_t)(i * 43);
        plte.entries[i].alpha = 255;
    }

    trns.n_type3_entries = n_plte;
    for(i = 0; i < n_plte; i++)
        trns.type3_alpha[i] = (uint8_t)((i * 17 + 31) & 0xFF);

    /* Unpacked source with source stride */
    unsigned char *src = calloc(src_stride, height);
    for(y = 0; y < height; y++)
        for(x = 0; x < width; x++)
            src[y * src_stride + x] = (unsigned char)((x + y * 7) % n_plte);

    /* Pack into PNG format with png_stride */
    unsigned char *png_data = NULL;
    if(bit_depth < 8) {
        png_data = calloc(png_stride, height);
        pack_indices(png_data, src, width, height, bit_depth, src_stride, png_stride);
    } else {
        png_data = calloc(png_stride, height);
        for(y = 0; y < height; y++)
            memcpy(png_data + y * png_stride, src + y * src_stride, width);
    }

    spng_ctx *enc = spng_ctx_new(SPNG_CTX_ENCODER);
    TEST_ASSERT(enc, "encoder context creation");

    ret = spng_set_option(enc, SPNG_ENCODE_TO_BUFFER, 1);
    TEST_ASSERT(ret == 0, "SPNG_ENCODE_TO_BUFFER");

    ret = spng_set_ihdr(enc, &ihdr);
    TEST_ASSERT(ret == 0, "spng_set_ihdr");

    ret = spng_set_plte(enc, &plte);
    TEST_ASSERT(ret == 0, "spng_set_plte");

    ret = spng_set_trns(enc, &trns);
    TEST_ASSERT(ret == 0, "spng_set_trns");

    if(progressive) {
        ret = spng_encode_image(enc, NULL, 0, SPNG_FMT_PNG,
                                SPNG_ENCODE_PROGRESSIVE | SPNG_ENCODE_FINALIZE);
        TEST_ASSERT(ret == 0, "encode progressive init");

        struct spng_row_info row_info;
        do {
            ret = spng_get_row_info(enc, &row_info);
            if(ret) break;
            ret = spng_encode_row(enc,
                png_data + row_info.row_num * png_stride, png_stride);
        } while(!ret);
        TEST_ASSERT(ret == SPNG_EOI, "encode progressive finish");
    } else {
        ret = spng_encode_image(enc, png_data, (size_t)png_stride * height,
                                SPNG_FMT_PNG, SPNG_ENCODE_FINALIZE);
        TEST_ASSERT(ret == 0, "encode oneshot");
    }

    int err;
    size_t enc_size;
    unsigned char *enc_png = spng_get_png_buffer(enc, &enc_size, &err);
    TEST_ASSERT(enc_png != NULL, "get encoded PNG buffer");

    /* Decode and verify */
    spng_ctx *dec = spng_ctx_new(0);
    TEST_ASSERT(dec, "decoder context");

    spng_set_png_buffer(dec, enc_png, enc_size);

    struct spng_trns dec_trns;
    ret = spng_get_trns(dec, &dec_trns);
    TEST_ASSERT(ret == 0, "spng_get_trns");

    TEST_ASSERT(dec_trns.n_type3_entries == n_plte, "tRNS entry count");

    for(i = 0; i < n_plte; i++) {
        if(dec_trns.type3_alpha[i] != trns.type3_alpha[i]) {
            fprintf(stderr, "  tRNS alpha[%u] mismatch: got %u, expected %u\n",
                    i, dec_trns.type3_alpha[i], trns.type3_alpha[i]);
            return 1;
        }
    }

    /* Decode image and verify alpha values */
    size_t dec_sz;
    spng_decoded_image_size(dec, SPNG_FMT_RGBA8, &dec_sz);
    unsigned char *dec_img = calloc(1, dec_sz);
    ret = spng_decode_image(dec, dec_img, dec_sz, SPNG_FMT_RGBA8, SPNG_DECODE_TRNS);
    TEST_ASSERT(ret == 0, "decode");

    size_t row_width = dec_sz / height;
    for(y = 0; y < height; y++) {
        for(x = 0; x < width; x++) {
            unsigned char idx = src[y * src_stride + x];
            size_t off = y * row_width + x * 4;
            if(dec_img[off + 3] != trns.type3_alpha[idx]) {
                fprintf(stderr, "  pixel(%u,%u) alpha=%u, expected %u (idx=%u)\n",
                        x, y, dec_img[off+3], trns.type3_alpha[idx], idx);
                free(dec_img); free(enc_png); free(png_data); free(src);
                spng_ctx_free(dec); spng_ctx_free(enc);
                return 1;
            }
        }
    }

    printf("  %s: PASS (%ux%u bd=%u nplte=%u prog=%d src_stride=%u png_stride=%u)\n",
           label, width, height, bit_depth, n_plte, progressive, src_stride, png_stride);

    free(dec_img); free(enc_png); free(png_data); free(src);
    spng_ctx_free(dec); spng_ctx_free(enc);
    return 0;
}

int main(void)
{
    int failures = 0;

    /* Standard stride: one-shot and progressive */
    failures += test_roundtrip("std_oneshot",   8, 8, 8, 4, 0, 8, 8);
    failures += test_roundtrip("std_prog",      8, 8, 8, 4, 1, 8, 8);

    /* Extra stride: only progressive supports non-packed stride */
    failures += test_roundtrip("extra_prog",    8, 8, 8, 4, 1, 16, 16);

    /* Sub-8-bit: oneshot uses tightly packed stride, progressive can use extra */
    failures += test_roundtrip("sub8_oneshot",  5, 5, 2, 4, 0, 5, 2);
    failures += test_roundtrip("sub8_prog",     5, 5, 2, 4, 1, 5, 3);

    /* 1-bit: oneshot uses tightly packed stride */
    failures += test_roundtrip("1bit_oneshot",  3, 3, 1, 2, 0, 3, 1);
    failures += test_roundtrip("1bit_prog",     3, 3, 1, 2, 1, 3, 1);

    printf("\n=== %d failures ===\n", failures);
    return failures ? 1 : 0;
}
