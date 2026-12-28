/*
 * Gera fontes LVGL 9.6 de fallback Latin-1 (U+00A0..U+00FF) usando Win32 GDI
 * a partir de Montserrat-Medium.ttf oficial do LVGL.
 *
 * Compilar (MinGW):
 *   gcc -O2 -Wall -Wextra tools/gen_ptbr_fonts.c -lgdi32 -o gen_ptbr_fonts.exe
 *
 * Executar a partir da raiz do repositorio:
 *   .\gen_ptbr_fonts.exe
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int size;
    int line_height;
    int base_line;
    int cap_height;
    int x_height;
} font_spec_t;

typedef struct {
    uint32_t bitmap_index;
    uint16_t adv_w;
    uint8_t box_w;
    uint8_t box_h;
    int8_t ofs_x;
    int8_t ofs_y;
} glyph_entry_t;

static const font_spec_t k_specs[] = {
    {10, 11, 2, 7, 5},
    {12, 15, 3, 8, 6},
    {14, 16, 3, 10, 7},
    {16, 18, 3, 11, 8},
};

static int generate_one(const font_spec_t *spec, HDC hdc)
{
    int sz = spec->size;
    HFONT hfont = CreateFontW(
        -sz, 0, 0, 0,
        FW_MEDIUM, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS,
        L"Montserrat Medium");
    if (hfont == NULL) {
        hfont = CreateFontW(
            -sz, 0, 0, 0,
            FW_MEDIUM, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS,
            L"Montserrat");
    }
    if (hfont == NULL) {
        fprintf(stderr, "ERROR: CreateFontW failed for size %d\n", sz);
        return 1;
    }

    HGDIOBJ old_font = SelectObject(hdc, hfont);
    wchar_t face[128] = {0};
    GetTextFaceW(hdc, 128, face);
    if (wcsstr(face, L"Montserrat") == NULL) {
        wprintf(L"ERROR: Loaded face is '%ls' instead of Montserrat!\n", face);
        SelectObject(hdc, old_font);
        DeleteObject(hfont);
        return 1;
    }

    TEXTMETRICW tm;
    GetTextMetricsW(hdc, &tm);
    wprintf(L"[size %2d] face='%ls' tmHeight=%ld tmAscent=%ld tmDescent=%ld\n",
            sz, face, (long)tm.tmHeight, (long)tm.tmAscent, (long)tm.tmDescent);

    const uint32_t range_start = 0x00A0;
    const uint32_t range_len = 96; /* U+00A0..U+00FF */

    glyph_entry_t glyphs[96];
    memset(glyphs, 0, sizeof(glyphs));

    size_t bmp_cap = 16384;
    size_t bmp_len = 0;
    uint8_t *bmp = (uint8_t *)calloc(1, bmp_cap);
    if (bmp == NULL) {
        SelectObject(hdc, old_font);
        DeleteObject(hfont);
        return 1;
    }

    MAT2 mat = {
        {0, 1}, {0, 0},
        {0, 0}, {0, 1}
    };

    int non_empty = 0;
    for (uint32_t idx = 0; idx < range_len; idx++) {
        UINT cp = range_start + idx;
        GLYPHMETRICS gm;
        memset(&gm, 0, sizeof(gm));
        DWORD needed = GetGlyphOutlineW(hdc, cp, GGO_GRAY8_BITMAP, &gm, 0, NULL, &mat);

        glyphs[idx].bitmap_index = (uint32_t)bmp_len;
        glyphs[idx].adv_w = (uint16_t)((gm.gmCellIncX > 0 ? gm.gmCellIncX : 0) * 16);

        if (needed == GDI_ERROR || needed == 0 || gm.gmBlackBoxX == 0 || gm.gmBlackBoxY == 0) {
            glyphs[idx].box_w = 0;
            glyphs[idx].box_h = 0;
            glyphs[idx].ofs_x = 0;
            glyphs[idx].ofs_y = 0;
            continue;
        }

        uint8_t *raw = (uint8_t *)malloc(needed);
        if (raw == NULL) {
            free(bmp);
            SelectObject(hdc, old_font);
            DeleteObject(hfont);
            return 1;
        }

        DWORD got = GetGlyphOutlineW(hdc, cp, GGO_GRAY8_BITMAP, &gm, needed, raw, &mat);
        if (got == GDI_ERROR) {
            free(raw);
            continue;
        }

        uint32_t w = gm.gmBlackBoxX;
        uint32_t h = gm.gmBlackBoxY;
        uint32_t stride = (w + 3U) & ~3U;
        size_t packed_bytes = ((size_t)w * (size_t)h + 1U) / 2U;

        if (bmp_len + packed_bytes > bmp_cap) {
            bmp_cap = (bmp_len + packed_bytes) * 2U;
            uint8_t *nb = (uint8_t *)realloc(bmp, bmp_cap);
            if (nb == NULL) {
                free(raw);
                free(bmp);
                SelectObject(hdc, old_font);
                DeleteObject(hfont);
                return 1;
            }
            bmp = nb;
        }

        uint8_t *dst = bmp + bmp_len;
        memset(dst, 0, packed_bytes);

        size_t p_idx = 0;
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                uint32_t v = raw[y * stride + x];
                if (v > 64U) v = 64U;
                uint8_t q = (uint8_t)((v * 15U + 32U) / 64U);
                if ((p_idx & 1U) == 0U) {
                    dst[p_idx >> 1] = (uint8_t)(q << 4);
                } else {
                    dst[p_idx >> 1] |= (uint8_t)(q & 0x0FU);
                }
                p_idx++;
            }
        }
        free(raw);

        glyphs[idx].box_w = (uint8_t)w;
        glyphs[idx].box_h = (uint8_t)h;
        glyphs[idx].ofs_x = (int8_t)gm.gmptGlyphOrigin.x;
        glyphs[idx].ofs_y = (int8_t)(gm.gmptGlyphOrigin.y - (int)h);
        bmp_len += packed_bytes;
        non_empty++;
    }

    char out_path[160];
    snprintf(out_path, sizeof(out_path),
             "components/core/src/fonts/ui_font_latin1_%d.c", sz);

    FILE *fp = fopen(out_path, "wb");
    if (fp == NULL) {
        fprintf(stderr, "ERROR: cannot open %s for writing\n", out_path);
        free(bmp);
        SelectObject(hdc, old_font);
        DeleteObject(hfont);
        return 1;
    }

    fprintf(fp, "/* Gerado por tools/gen_ptbr_fonts.c — Latin-1 U+00A0..U+00FF (Montserrat Medium %dpx, bpp=4) */\n", sz);
    fprintf(fp, "#ifdef __has_include\n");
    fprintf(fp, "    #if __has_include(\"lvgl.h\")\n");
    fprintf(fp, "        #ifndef LV_LVGL_H_INCLUDE_SIMPLE\n");
    fprintf(fp, "            #define LV_LVGL_H_INCLUDE_SIMPLE\n");
    fprintf(fp, "        #endif\n");
    fprintf(fp, "    #endif\n");
    fprintf(fp, "#endif\n\n");
    fprintf(fp, "#ifdef LV_LVGL_H_INCLUDE_SIMPLE\n");
    fprintf(fp, "    #include \"lvgl.h\"\n");
    fprintf(fp, "#else\n");
    fprintf(fp, "    #include \"../../lvgl.h\"\n");
    fprintf(fp, "#endif\n\n");

    fprintf(fp, "static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {\n");
    for (size_t i = 0; i < bmp_len; i++) {
        if ((i % 16U) == 0U) fprintf(fp, "    ");
        fprintf(fp, "0x%02x%s", bmp[i], (i + 1U < bmp_len) ? ", " : "");
        if ((i % 16U) == 15U || i + 1U == bmp_len) fprintf(fp, "\n");
    }
    fprintf(fp, "};\n\n");

    fprintf(fp, "static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {\n");
    fprintf(fp, "    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0},\n");
    for (uint32_t i = 0; i < range_len; i++) {
        fprintf(fp, "    {.bitmap_index = %u, .adv_w = %u, .box_w = %u, .box_h = %u, .ofs_x = %d, .ofs_y = %d}%s /* U+%04X */\n",
                (unsigned)glyphs[i].bitmap_index,
                (unsigned)glyphs[i].adv_w,
                (unsigned)glyphs[i].box_w,
                (unsigned)glyphs[i].box_h,
                (int)glyphs[i].ofs_x,
                (int)glyphs[i].ofs_y,
                (i + 1U < range_len) ? "," : "",
                (unsigned)(range_start + i));
    }
    fprintf(fp, "};\n\n");

    fprintf(fp, "static const lv_font_fmt_txt_cmap_t cmaps[] = {\n");
    fprintf(fp, "    {\n");
    fprintf(fp, "        .range_start = 0x%04X, .range_length = %u, .glyph_id_start = 1,\n",
            (unsigned)range_start, (unsigned)range_len);
    fprintf(fp, "        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0,\n");
    fprintf(fp, "        .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY\n");
    fprintf(fp, "    }\n");
    fprintf(fp, "};\n\n");

    fprintf(fp, "static const lv_font_fmt_txt_dsc_t font_dsc = {\n");
    fprintf(fp, "    .glyph_bitmap = glyph_bitmap,\n");
    fprintf(fp, "    .glyph_dsc = glyph_dsc,\n");
    fprintf(fp, "    .cmaps = cmaps,\n");
    fprintf(fp, "    .kern_dsc = NULL,\n");
    fprintf(fp, "    .kern_scale = 0,\n");
    fprintf(fp, "    .cmap_num = 1,\n");
    fprintf(fp, "    .bpp = 4,\n");
    fprintf(fp, "    .kern_classes = 0,\n");
    fprintf(fp, "    .bitmap_format = 0,\n");
    fprintf(fp, "};\n\n");

    fprintf(fp, "const lv_font_t ui_font_latin1_%d = {\n", sz);
    fprintf(fp, "    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,\n");
    fprintf(fp, "    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,\n");
    fprintf(fp, "    .line_height = %d,\n", spec->line_height);
    fprintf(fp, "    .base_line = %d,\n", spec->base_line);
    fprintf(fp, "#if LV_VERSION_CHECK(9, 6, 0) || LVGL_VERSION_MAJOR >= 10\n");
    fprintf(fp, "    .cap_height = %d,\n", spec->cap_height);
    fprintf(fp, "    .x_height = %d,\n", spec->x_height);
    fprintf(fp, "#endif\n");
    fprintf(fp, "    .subpx = LV_FONT_SUBPX_NONE,\n");
    fprintf(fp, "    .underline_position = -1,\n");
    fprintf(fp, "    .underline_thickness = 1,\n");
    fprintf(fp, "#if LV_VERSION_CHECK(9, 3, 0)\n");
    fprintf(fp, "    .static_bitmap = 1,\n");
    fprintf(fp, "#endif\n");
    fprintf(fp, "    .dsc = &font_dsc,\n");
    fprintf(fp, "    .fallback = NULL,\n");
    fprintf(fp, "    .user_data = NULL,\n");
    fprintf(fp, "};\n");

    fclose(fp);
    free(bmp);
    SelectObject(hdc, old_font);
    DeleteObject(hfont);

    printf("  -> %s (%d glyphs, %zu bitmap bytes)\n", out_path, non_empty, bmp_len);
    return (non_empty >= 90) ? 0 : 1;
}

int main(void)
{
    const wchar_t *ttf_path =
        L"managed_components\\lvgl__lvgl\\scripts\\generators\\built_in_font\\Montserrat-Medium.ttf";
    int added = AddFontResourceExW(ttf_path, FR_PRIVATE, 0);
    if (added <= 0) {
        fprintf(stderr, "ERROR: AddFontResourceExW failed for Montserrat-Medium.ttf\n");
        return 1;
    }

    CreateDirectoryA("components\\core\\src\\fonts", NULL);

    HDC hdc = CreateCompatibleDC(NULL);
    if (hdc == NULL) {
        RemoveFontResourceExW(ttf_path, FR_PRIVATE, 0);
        return 1;
    }

    int rc = 0;
    for (size_t i = 0; i < sizeof(k_specs) / sizeof(k_specs[0]); i++) {
        if (generate_one(&k_specs[i], hdc) != 0) {
            rc = 1;
            break;
        }
    }

    DeleteDC(hdc);
    RemoveFontResourceExW(ttf_path, FR_PRIVATE, 0);
    return rc;
}
