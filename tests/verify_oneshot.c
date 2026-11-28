#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "spng.h"

/* Use getimage_spng_oneshot from test_spng.h */
#define SPNGT_COMMON_NO_MAIN
#include "test_spng.h"

int main(void)
{
    /* Create a simple PNG to test with */
    spng_ctx *enc = spng_ctx_new(SPNG_CTX_ENCODER);
    spng_set_option(enc, SPNG_ENCODE_TO_BUFFER, 1);
    struct spng_ihdr ihdr = {0};
    ihdr.width = 4; ihdr.height = 4; ihdr.bit_depth = 8;
    ihdr.color_type = SPNG_COLOR_TYPE_INDEXED;
    ihdr.interlace_method = 1;
    spng_set_ihdr(enc, &ihdr);

    struct spng_plte plte = {0};
    plte.n_entries = 2;
    plte.entries[0].red=255; plte.entries[0].green=0; plte.entries[0].blue=0;
    plte.entries[1].red=0; plte.entries[1].green=255; plte.entries[1].blue=0;
    spng_set_plte(enc, &plte);

    struct spng_trns trns = {0};
    trns.n_type3_entries = 2;
    trns.type3_alpha[0] = 255;
    trns.type3_alpha[1] = 30;
    spng_set_trns(enc, &trns);

    unsigned char img[4*4];
    for (int y=0;y<4;y++) for(int x=0;x<4;x++) img[y*4+x] = (x+y)%2;
    int ret = spng_encode_image(enc, img, sizeof(img), SPNG_FMT_PNG,
                                SPNG_ENCODE_FINALIZE);
    size_t png_size; int err;
    unsigned char *png = spng_get_png_buffer(enc, &png_size, &err);
    spng_ctx_free(enc);

    /* Test getimage_spng (progressive) */
    spng_ctx *dec1 = spng_ctx_new(0);
    spng_set_png_buffer(dec1, png, png_size);
    size_t prog_sz;
    unsigned char *prog = getimage_spng(dec1, &prog_sz, SPNG_FMT_RGBA8, SPNG_DECODE_TRNS);
    spng_ctx_free(dec1);

    /* Test getimage_spng_oneshot */
    spng_ctx *dec2 = spng_ctx_new(0);
    spng_set_png_buffer(dec2, png, png_size);
    size_t oneshot_sz;
    unsigned char *oneshot = getimage_spng_oneshot(dec2, &oneshot_sz, SPNG_FMT_RGBA8, SPNG_DECODE_TRNS);
    spng_ctx_free(dec2);

    if (!prog || !oneshot) { printf("FAIL: decode failed\n"); return 1; }
    if (prog_sz != oneshot_sz) { printf("FAIL: size mismatch\n"); return 1; }
    if (memcmp(prog, oneshot, prog_sz) != 0) {
        printf("FAIL: data mismatch\n");
        return 1;
    }

    printf("PASS: getimage_spng_oneshot matches getimage_spng (progressive)\n");
    printf("  Size: %zu bytes\n", prog_sz);
    printf("  Row 0 alpha values: %d %d %d %d\n", prog[3], prog[7], prog[11], prog[15]);

    free(prog); free(oneshot); free(png);
    return 0;
}
