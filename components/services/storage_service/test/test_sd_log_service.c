#include "unity.h"
#include "sd_log_service.h"
#include "storage_service.h"
#include <string.h>

TEST_CASE("sd_log valida nomes de arquivo seguros contra path traversal", "[storage_service]")
{
    TEST_ASSERT_TRUE(sd_log_is_safe_filename("sys_20261231_235959.log"));
    TEST_ASSERT_TRUE(sd_log_is_safe_filename("sys_20261231_235959_p02.log"));
    TEST_ASSERT_TRUE(sd_log_is_safe_filename("sys_boot_0001.log"));
    TEST_ASSERT_TRUE(sd_log_is_safe_filename("power_20261231_235959.csv"));
    TEST_ASSERT_TRUE(sd_log_is_safe_filename("power_boot_0001.csv"));

    TEST_ASSERT_FALSE(sd_log_is_safe_filename(NULL));
    TEST_ASSERT_FALSE(sd_log_is_safe_filename(""));
    TEST_ASSERT_FALSE(sd_log_is_safe_filename(".log"));
    TEST_ASSERT_FALSE(sd_log_is_safe_filename(".csv"));
    TEST_ASSERT_FALSE(sd_log_is_safe_filename("sys_20261231.txt"));
    TEST_ASSERT_FALSE(sd_log_is_safe_filename("../secret.log"));
    TEST_ASSERT_FALSE(sd_log_is_safe_filename("../secret.csv"));
    TEST_ASSERT_FALSE(sd_log_is_safe_filename("logs/a.log"));
    TEST_ASSERT_FALSE(sd_log_is_safe_filename("logs\\a.log"));
    TEST_ASSERT_FALSE(sd_log_is_safe_filename("a..b.log"));
    TEST_ASSERT_FALSE(sd_log_is_safe_filename("bad\x01name.log"));
    TEST_ASSERT_FALSE(sd_log_is_safe_filename(
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.log")); /* 64 chars */
}

TEST_CASE("sd_log formata nomes de arquivo e prefixo de hora", "[storage_service]")
{
    char name[SD_LOG_FILENAME_MAX];
    TEST_ASSERT_FALSE(sd_log_format_filename(0U, 1U, 1U, NULL, sizeof(name)));
    TEST_ASSERT_FALSE(sd_log_format_filename(0U, 1U, 1U, name, 0U));

    /* Sem relogio valido: usa sys_boot_XXXX.log */
    TEST_ASSERT_TRUE(sd_log_format_filename(0U, 7U, 1U, name, sizeof(name)));
    TEST_ASSERT_EQUAL_STRING("sys_boot_0007.log", name);
    TEST_ASSERT_TRUE(sd_log_format_filename(100U, 7U, 3U, name, sizeof(name)));
    TEST_ASSERT_EQUAL_STRING("sys_boot_0007_p03.log", name);

    /* Com relogio valido */
    TEST_ASSERT_TRUE(sd_log_format_filename(STORAGE_SERVICE_MIN_VALID_EPOCH, 1U, 1U, name, sizeof(name)));
    TEST_ASSERT_EQUAL_INT(0, strncmp(name, "sys_2026", 8));
    TEST_ASSERT_TRUE(sd_log_is_safe_filename(name));
    TEST_ASSERT_TRUE(sd_log_format_filename(STORAGE_SERVICE_MIN_VALID_EPOCH, 1U, 2U, name, sizeof(name)));
    TEST_ASSERT_NOT_NULL(strstr(name, "_p02.log"));

    /* Nomes de telemetria de bateria power_*.csv */
    TEST_ASSERT_TRUE(sd_log_format_power_filename(0U, 9U, 1U, name, sizeof(name)));
    TEST_ASSERT_EQUAL_STRING("power_boot_0009.csv", name);
    TEST_ASSERT_TRUE(sd_log_format_power_filename(100U, 9U, 2U, name, sizeof(name)));
    TEST_ASSERT_EQUAL_STRING("power_boot_0009_p02.csv", name);
    TEST_ASSERT_TRUE(sd_log_format_power_filename(STORAGE_SERVICE_MIN_VALID_EPOCH, 1U, 1U, name, sizeof(name)));
    TEST_ASSERT_EQUAL_INT(0, strncmp(name, "power_2026", 10));
    TEST_ASSERT_TRUE(sd_log_is_safe_filename(name));
    TEST_ASSERT_TRUE(sd_log_format_power_filename(STORAGE_SERVICE_MIN_VALID_EPOCH, 1U, 3U, name, sizeof(name)));
    TEST_ASSERT_NOT_NULL(strstr(name, "_p03.csv"));

    char pfx[16];
    TEST_ASSERT_EQUAL_UINT32(11U, (uint32_t)sd_log_format_line_prefix(0U, false, pfx, sizeof(pfx)));
    TEST_ASSERT_EQUAL_STRING("[--:--:--] ", pfx);
    TEST_ASSERT_EQUAL_UINT32(11U, (uint32_t)sd_log_format_line_prefix(STORAGE_SERVICE_MIN_VALID_EPOCH, true, pfx, sizeof(pfx)));
    TEST_ASSERT_EQUAL_CHAR('[', pfx[0]);
    TEST_ASSERT_EQUAL_CHAR(':', pfx[3]);
    TEST_ASSERT_EQUAL_CHAR(':', pfx[6]);
    TEST_ASSERT_EQUAL_CHAR(']', pfx[9]);
    TEST_ASSERT_EQUAL_CHAR(' ', pfx[10]);
}

TEST_CASE("sd_log remove codigos ANSI de cores sem corromper texto", "[storage_service]")
{
    const char *src = "\x1b[0;32mI (123) tag: ok\x1b[0m\n";
    char out[64];
    size_t n = sd_log_strip_ansi(src, strlen(src), out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("I (123) tag: ok\n", out);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)strlen("I (123) tag: ok\n"), (uint32_t)n);

    /* Escape truncado no fim */
    const char *trunc = "abc\x1b[0;3";
    (void)sd_log_strip_ansi(trunc, strlen(trunc), out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("abc", out);

    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)sd_log_strip_ansi(NULL, 5U, out, sizeof(out)));
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)sd_log_strip_ansi(src, strlen(src), NULL, 0U));
}

TEST_CASE("sd_log seleciona arquivo mais antigo para pruning preservando o ativo", "[storage_service]")
{
    sd_log_file_info_t files[3] = {
        {.name = "sys_20261231_100000.log", .size_bytes = 4000U},
        {.name = "sys_boot_0005.log",       .size_bytes = 4000U},
        {.name = "sys_20261231_110000.log", .size_bytes = 4000U},
    };

    /* Dentro do limite: nao remove */
    TEST_ASSERT_EQUAL_INT(-1, sd_log_select_oldest_to_prune(files, 3, 12000ULL, "sys_20261231_110000.log"));
    /* Acima do limite: remove sys_boot_0005.log primeiro */
    TEST_ASSERT_EQUAL_INT(1, sd_log_select_oldest_to_prune(files, 3, 10000ULL, "sys_20261231_110000.log"));
    /* Se sys_boot_0005.log estiver ativo, remove o mais antigo com data */
    TEST_ASSERT_EQUAL_INT(0, sd_log_select_oldest_to_prune(files, 3, 10000ULL, "sys_boot_0005.log"));

    /* Montagem de caminho completo */
    char full[128];
    TEST_ASSERT_TRUE(sd_log_service_build_file_path("sys_boot_0005.log", full, sizeof(full)));
    TEST_ASSERT_NOT_NULL(strstr(full, "/logs/sys_boot_0005.log"));
    TEST_ASSERT_FALSE(sd_log_service_build_file_path("../x.log", full, sizeof(full)));
}
