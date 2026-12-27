#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "unity.h"
#include "supermini_bench_proto.h"

TEST_CASE("supermini_bench parse_cmd cobre comandos, case-insensitive e fronteiras", "[supermini_bench]")
{
    char arg[64];

    TEST_ASSERT_EQUAL(BENCH_CMD_NONE, bench_proto_parse_cmd(NULL, arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_NONE, bench_proto_parse_cmd("   \r\n", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_HELP, bench_proto_parse_cmd("help", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_HELP, bench_proto_parse_cmd(" ? \r\n", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_STATUS, bench_proto_parse_cmd("Status\n", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_WAKE, bench_proto_parse_cmd("  WAKE  ", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_SIM_ON, bench_proto_parse_cmd("SiM   oN", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_SIM_OFF, bench_proto_parse_cmd("sim off\r\n", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_MODE_OTA, bench_proto_parse_cmd("ota", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_MODE_BLE, bench_proto_parse_cmd("BLE", arg, sizeof(arg)));

    TEST_ASSERT_EQUAL(BENCH_CMD_OBD_CSV,
                      bench_proto_parse_cmd("obd 14.50,14.1,90.0,32.0,42.0,65.0\r\n",
                                            arg, sizeof(arg)));
    TEST_ASSERT_EQUAL_STRING("14.50,14.1,90.0,32.0,42.0,65.0", arg);

    /* Fronteiras invalidas / truncamento */
    TEST_ASSERT_EQUAL(BENCH_CMD_UNKNOWN, bench_proto_parse_cmd("obd   ", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_UNKNOWN, bench_proto_parse_cmd("obd1,2,3", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_UNKNOWN, bench_proto_parse_cmd("sim", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_UNKNOWN, bench_proto_parse_cmd("simx on", arg, sizeof(arg)));
    TEST_ASSERT_EQUAL(BENCH_CMD_UNKNOWN, bench_proto_parse_cmd("foobar", arg, sizeof(arg)));

    char tiny[6];
    TEST_ASSERT_EQUAL(BENCH_CMD_OBD_CSV,
                      bench_proto_parse_cmd("obd 12.34,14.0,90.0,30.0,40.0,50.0", tiny, sizeof(tiny)));
    TEST_ASSERT_EQUAL_STRING("12.34", tiny);
}

TEST_CASE("supermini_bench parse_event e format round-trip com fronteiras", "[supermini_bench]")
{
    bench_bridge_event_t ev;
    char line[128];

    TEST_ASSERT_FALSE(bench_proto_parse_event(NULL, &ev));
    TEST_ASSERT_FALSE(bench_proto_parse_event("@BRIDGE CONN 1", NULL));
    TEST_ASSERT_FALSE(bench_proto_parse_event("I (123) main: ordinary log line", &ev));
    TEST_ASSERT_FALSE(bench_proto_parse_event("@BRIDGE CONN 2", &ev));
    TEST_ASSERT_FALSE(bench_proto_parse_event("@BRIDGE TIME abc", &ev));
    TEST_ASSERT_FALSE(bench_proto_parse_event("@BRIDGE TIME 0", &ev));
    TEST_ASSERT_FALSE(bench_proto_parse_event("@BRIDGE GPS ", &ev));

    TEST_ASSERT_TRUE(bench_proto_format_conn(true, line, sizeof(line)) > 0);
    TEST_ASSERT_TRUE(bench_proto_parse_event(line, &ev));
    TEST_ASSERT_EQUAL(BENCH_EV_CONN, ev.type);
    TEST_ASSERT_TRUE(ev.connected);

    TEST_ASSERT_TRUE(bench_proto_format_conn(false, line, sizeof(line)) > 0);
    TEST_ASSERT_TRUE(bench_proto_parse_event(line, &ev));
    TEST_ASSERT_EQUAL(BENCH_EV_CONN, ev.type);
    TEST_ASSERT_FALSE(ev.connected);

    TEST_ASSERT_TRUE(bench_proto_format_time(1735264512U, line, sizeof(line)) > 0);
    TEST_ASSERT_TRUE(bench_proto_parse_event(line, &ev));
    TEST_ASSERT_EQUAL(BENCH_EV_TIME, ev.type);
    TEST_ASSERT_EQUAL_UINT32(1735264512U, ev.epoch_sec);

    TEST_ASSERT_TRUE(bench_proto_format_gps("-23.5505,-46.6333,72.5,4.0", line, sizeof(line)) > 0);
    TEST_ASSERT_TRUE(bench_proto_parse_event(line, &ev));
    TEST_ASSERT_EQUAL(BENCH_EV_GPS, ev.type);
    TEST_ASSERT_EQUAL_STRING("-23.5505,-46.6333,72.5,4.0", ev.payload);

    TEST_ASSERT_TRUE(bench_proto_format_state("ble", true, true, line, sizeof(line)) > 0);
    TEST_ASSERT_TRUE(bench_proto_parse_event(line, &ev));
    TEST_ASSERT_EQUAL(BENCH_EV_STATE, ev.type);
    TEST_ASSERT_EQUAL_STRING("mode=ble conn=1 sim=1", ev.payload);

    /* Buffer pequeno nao deve estourar */
    char small[8];
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)bench_proto_format_conn(true, small, 0));
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)bench_proto_format_gps("", line, sizeof(line)));
    TEST_ASSERT_EQUAL_UINT32(7U, (uint32_t)bench_proto_format_state("ble", true, true, small, sizeof(small)));
}

TEST_CASE("supermini_bench format_sim_obd_csv gera 6 campos plausiveis Civic LX 2005", "[supermini_bench]")
{
    char csv[96];
    size_t n = bench_proto_format_sim_obd_csv(4U, 64.5f, csv, sizeof(csv));
    TEST_ASSERT_TRUE(n > 0);

    float fuel = 0, vbat = 0, clt = 0, iat = 0, map_kpa = 0, spd = 0;
    TEST_ASSERT_EQUAL_INT(6, sscanf(csv, "%f,%f,%f,%f,%f,%f",
                                    &fuel, &vbat, &clt, &iat, &map_kpa, &spd));
    TEST_ASSERT_TRUE(fuel >= 8.0f && fuel <= 19.0f);
    TEST_ASSERT_TRUE(vbat >= 13.7f && vbat <= 14.3f);
    TEST_ASSERT_TRUE(clt >= 85.0f && clt <= 93.0f);
    TEST_ASSERT_TRUE(iat >= 31.0f && iat <= 39.0f);
    TEST_ASSERT_TRUE(map_kpa >= 27.0f && map_kpa <= 63.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 64.5f, spd);

    /* Velocidade negativa usa curva simulada 0..90 km/h */
    TEST_ASSERT_TRUE(bench_proto_format_sim_obd_csv(0U, -1.0f, csv, sizeof(csv)) > 0);
    TEST_ASSERT_EQUAL_INT(6, sscanf(csv, "%f,%f,%f,%f,%f,%f",
                                    &fuel, &vbat, &clt, &iat, &map_kpa, &spd));
    TEST_ASSERT_TRUE(spd >= 0.0f && spd <= 90.0f);
}
