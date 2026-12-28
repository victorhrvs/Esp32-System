#include "unity.h"
#include "auto_rotate.h"

TEST_CASE("auto_rotate trata NULL e detecta todas as 4 orientacoes", "[core][auto_rotate]")
{
    auto_rotate_state_t st;
    uint16_t out = 0;

    auto_rotate_init(NULL, 90, 500);
    auto_rotate_reset(NULL, 90);
    TEST_ASSERT_FALSE(auto_rotate_step(NULL, 1.0f, 0.0f, 0.0f, 0, &out));
    auto_rotate_init(&st, 90, 500);
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 1.0f, 0.0f, 0, NULL));

    /* 90 -> 0 (ay = +1g) */
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 1.0f, 0.0f, 1000, &out));
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 1.0f, 0.0f, 1499, &out));
    TEST_ASSERT_TRUE(auto_rotate_step(&st, 0.0f, 1.0f, 0.0f, 1500, &out));
    TEST_ASSERT_EQUAL_UINT16(0, out);

    /* 0 -> 180 (ay = -1g) */
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, -1.0f, 0.0f, 2000, &out));
    TEST_ASSERT_TRUE(auto_rotate_step(&st, 0.0f, -1.0f, 0.0f, 2500, &out));
    TEST_ASSERT_EQUAL_UINT16(180, out);

    /* 180 -> 270 (ax = -1g) */
    TEST_ASSERT_FALSE(auto_rotate_step(&st, -1.0f, 0.0f, 0.0f, 3000, &out));
    TEST_ASSERT_TRUE(auto_rotate_step(&st, -1.0f, 0.0f, 0.0f, 3500, &out));
    TEST_ASSERT_EQUAL_UINT16(270, out);

    /* 270 -> 90 (ax = +1g) */
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 1.0f, 0.0f, 0.0f, 4000, &out));
    TEST_ASSERT_TRUE(auto_rotate_step(&st, 1.0f, 0.0f, 0.0f, 4500, &out));
    TEST_ASSERT_EQUAL_UINT16(90, out);
}

TEST_CASE("auto_rotate ignora placa deitada, choques e diagonal 45 graus", "[core][auto_rotate]")
{
    auto_rotate_state_t st;
    uint16_t out = 0;
    auto_rotate_init(&st, 90, 500);

    /* Deitada na mesa (|az| > 0.80) */
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 0.56f, 0.83f, 1000, &out));
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 0.56f, 0.83f, 2000, &out));
    TEST_ASSERT_EQUAL_UINT16(90, st.current_deg);

    /* Choque / aceleracao brusca (mag_sq > 1.55) */
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 1.5f, 0.0f, 3000, &out));
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 1.5f, 0.0f, 4000, &out));
    TEST_ASSERT_EQUAL_UINT16(90, st.current_deg);

    /* Queda livre / baixa gravidade (mag_sq < 0.55) */
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 0.6f, 0.0f, 5000, &out));
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 0.6f, 0.0f, 6000, &out));
    TEST_ASSERT_EQUAL_UINT16(90, st.current_deg);

    /* Zona ambigua ~45 graus (|ay| < |ax| * 1.45) */
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.70f, 0.71f, 0.0f, 7000, &out));
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.70f, 0.71f, 0.0f, 8000, &out));
    TEST_ASSERT_EQUAL_UINT16(90, st.current_deg);
}

TEST_CASE("auto_rotate cancela debounce e resiste a wraparound uint32", "[core][auto_rotate]")
{
    auto_rotate_state_t st;
    uint16_t out = 0;
    auto_rotate_init(&st, 90, 500);

    /* Inicia candidato 0, volta para 90 antes de 500ms, recomeca do zero */
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 1.0f, 0.0f, 1000, &out));
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 1.0f, 0.0f, 1300, &out));
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 1.0f, 0.0f, 0.0f, 1350, &out));
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 1.0f, 0.0f, 1400, &out));
    TEST_ASSERT_FALSE(auto_rotate_step(&st, 0.0f, 1.0f, 0.0f, 1899, &out));
    TEST_ASSERT_TRUE(auto_rotate_step(&st, 0.0f, 1.0f, 0.0f, 1900, &out));
    TEST_ASSERT_EQUAL_UINT16(0, out);

    /* Wraparound uint32_t */
    uint32_t t0 = 0xFFFFFF00U;
    TEST_ASSERT_FALSE(auto_rotate_step(&st, -1.0f, 0.0f, 0.0f, t0, &out));
    TEST_ASSERT_FALSE(auto_rotate_step(&st, -1.0f, 0.0f, 0.0f, t0 + 499U, &out));
    TEST_ASSERT_TRUE(auto_rotate_step(&st, -1.0f, 0.0f, 0.0f, t0 + 500U, &out));
    TEST_ASSERT_EQUAL_UINT16(270, out);
}
