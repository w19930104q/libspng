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
        /* 8-bit: packed == unpacked, just use src directly but with png_stride */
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
        TEST_ASSERT(ret == 0, "encode_image progressive init");

        struct spng_row_info ri;
        do {
            ret = spng_get_row_info(enc, &ri);
            if(ret) break;
            ret = spng_encode_row(enc, png_data + ri.row_num * png_stride, png_stride);
        } while(!ret);
        TEST_ASSERT(ret == SPNG_EOI, "progressive encode complete");
    } else {
        /* Non-progressive: image_width must match png_stride */
        uint32_t packed_width;
        if(bit_depth < 8) {
            uint32_t samples_per_byte = 8 / bit_depth;
            packed_width = (width + samples_per_byte - 1) / samples_per_byte;
        } else {
            packed_width = width;
        }
        TEST_ASSERT(png_stride == packed_width, "non-progressive stride must match packed width");
        ret = spng_encode_image(enc, png_data, (size_t)packed_width * height,
                                SPNG_FMT_PNG, SPNG_ENCODE_FINALIZE);
        TEST_ASSERT(ret == 0, "encode_image");
    }

    size_t png_len;
    void *png_buf = spng_get_png_buffer(enc, &png_len, &ret);
    TEST_ASSERT(ret == 0, "spng_get_png_buffer");

    /* Decode the re-encoded PNG and verify each palette index's transparency */
    spng_ctx *dec = spng_ctx_new(0);
    TEST_ASSERT(dec, "decoder context");
    ret = spng_set_png_buffer(dec, png_buf, png_len);
    TEST_ASSERT(ret == 0, "spng_set_png_buffer");

    size_t rgba_size;
    ret = spng_decoded_image_size(dec, SPNG_FMT_RGBA8, &rgba_size);
    TEST_ASSERT(ret == 0, "decoded_image_size");

    unsigned char *rgba = malloc(rgba_size);
    TEST_ASSERT(rgba, "rgba buffer alloc");

    ret = spng_decode_image(dec, rgba, rgba_size, SPNG_FMT_RGBA8, SPNG_DECODE_TRNS);
    TEST_ASSERT(ret == 0, "decode_image RGBA8");

    /* Verify each pixel's alpha matches the tRNS entry for its palette index */
    int mismatches = 0;
    for(y = 0; y < height && mismatches < 20; y++) {
        for(x = 0; x < width && mismatches < 20; x++) {
            uint8_t idx = src[y * src_stride + x];
            uint8_t expected_alpha = trns.type3_alpha[idx];
            uint8_t actual_alpha = rgba[(y * width + x) * 4 + 3];
            if(actual_alpha != expected_alpha) {
                fprintf(stderr, "  [%s] alpha mismatch (%u,%u): idx=%u exp=%u got=%u\n",
                        label, x, y, idx, expected_alpha, actual_alpha);
                mismatches++;
            }
        }
    }

    free(rgba);
    spng_ctx_free(dec);
    free(png_buf);
    spng_ctx_free(enc);
    free(src);
    free(png_data);

    if(mismatches == 0) {
        printf("  [%s] PASS\n", label);
        return 0;
    }
    fprintf(stderr, "  [%s] FAIL: %d mismatches\n", label, mismatches);
    return 1;
}

int main(void)
{
    int failures = 0;

    printf("=== palette + tRNS stride regression tests ===\n\n");

    /* 8-bit indexed, normal stride */
    failures += test_roundtrip("8bit normal", 32, 17, 8, 16, 0, 32, 32);

    /* 8-bit indexed, progressive + extra stride */
    failures += test_roundtrip("8bit prog extra", 32, 17, 8, 16, 1, 40, 40);

    /* 8-bit indexed, progressive + normal stride */
    failures += test_roundtrip("8bit prog normal", 32, 17, 8, 16, 1, 32, 32);

    /* 8-bit indexed, large palette (256), progressive + extra stride */
    failures += test_roundtrip("8bit large plte extra", 64, 17, 8, 256, 1, 72, 72);

    /* 1-bit indexed, progressive + extra stride (packed) */
    failures += test_roundtrip("1bit prog extra", 16, 17, 1, 2, 1, 24, 6);

    /* 2-bit indexed, progressive + extra stride (packed) */
    failures += test_roundtrip("2bit prog extra", 16, 17, 2, 4, 1, 24, 8);

    /* 4-bit indexed, progressive + extra stride (packed) */
    failures += test_roundtrip("4bit prog extra", 16, 17, 4, 16, 1, 24, 12);

    printf("\n%d failures\n", failures);
    return failures ? 1 : 0;
}
