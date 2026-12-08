/* Host tests for the wire format checks and the text status. */
#include <stdio.h>
#include <string.h>

#include "dm_proto.h"

static int failures;

#define CHECK(c)                                                     \
    do {                                                             \
        if (!(c)) {                                                  \
            printf("FAIL line %d: %s\n", __LINE__, #c);              \
            failures++;                                              \
        }                                                            \
    } while (0)

int main(void)
{
    char name[DM_NAME_MAX];
    deadman_register_t m;
    static dm_supervisor s;
    char buf[2048];
    size_t n;

    /* message checks */
    memset(&m, 0, sizeof(m));
    strcpy(m.name, "motor");
    m.interval_ms = 100;
    CHECK(dm_proto_check_register(&m, name) == DM_OK);
    CHECK(strcmp(name, "motor") == 0);
    m.flags = DM_REG_REQUIRED;
    CHECK(dm_proto_check_register(&m, name) == DM_OK);
    m.flags = 0x80;
    CHECK(dm_proto_check_register(&m, name) == DM_E_INVALID);
    m.flags = 0;
    m.interval_ms = 0;
    CHECK(dm_proto_check_register(&m, name) == DM_E_INVALID);
    memset(&m, 'x', sizeof(m)); /* name not terminated */
    m.interval_ms = 10;
    m.flags = 0;
    CHECK(dm_proto_check_register(&m, name) == DM_E_INVALID);
    memset(&m, 0, sizeof(m));
    m.interval_ms = 10; /* empty name */
    CHECK(dm_proto_check_register(&m, name) == DM_E_INVALID);
    CHECK(dm_result_errno(DM_OK) == 0);
    CHECK(dm_result_errno(DM_E_DUPLICATE) != 0);

    /* L1: the interval has an upper bound */
    memset(&m, 0, sizeof(m));
    strcpy(m.name, "motor");
    m.interval_ms = DM_INTERVAL_MAX;
    CHECK(dm_proto_check_register(&m, name) == DM_OK);
    m.interval_ms = DM_INTERVAL_MAX + 1;
    CHECK(dm_proto_check_register(&m, name) == DM_E_INVALID);
    m.interval_ms = UINT32_MAX;
    CHECK(dm_proto_check_register(&m, name) == DM_E_INVALID);

    /* M3: a payload counts only if it really arrived. header 16, need 40 */
    CHECK(dm_proto_payload_ok(40, 56, 16, 40) == 1);   /* exact */
    CHECK(dm_proto_payload_ok(40, 100, 16, 40) == 1);  /* extra bytes arrived */
    CHECK(dm_proto_payload_ok(40, 16, 16, 40) == 0);   /* header only */
    CHECK(dm_proto_payload_ok(40, 55, 16, 40) == 0);   /* one byte short */
    CHECK(dm_proto_payload_ok(39, 56, 16, 40) == 0);   /* claims too little */
    CHECK(dm_proto_payload_ok(0, 16, 16, 40) == 0);
    CHECK(dm_proto_payload_ok(40, 10, 16, 40) == 0);   /* less than a header */
    CHECK(dm_proto_payload_ok(0xffffffffu, 56, 16, 40) == 0); /* huge claim */
    CHECK(dm_proto_payload_ok(UINT64_MAX, UINT64_MAX, 16, 40) == 0);
    CHECK(dm_proto_payload_ok(0, 0, 0, 0) == 1);

    /* M4: numbers on the command line */
    {
        uint32_t v = 7;
        CHECK(dm_parse_u32("5000", 10, UINT32_MAX, &v) == 0 && v == 5000);
        CHECK(dm_parse_u32("0", 10, UINT32_MAX, &v) == 0 && v == 0);
        CHECK(dm_parse_u32("4294967295", 10, UINT32_MAX, &v) == 0 &&
              v == 4294967295u);
        v = 7;
        CHECK(dm_parse_u32("4294967296", 10, UINT32_MAX, &v) == -1 && v == 7);
        CHECK(dm_parse_u32("99999999999999999999999", 10, UINT32_MAX, &v) == -1);
        CHECK(dm_parse_u32("", 10, UINT32_MAX, &v) == -1);
        CHECK(dm_parse_u32("abc", 10, UINT32_MAX, &v) == -1);
        CHECK(dm_parse_u32("5000x", 10, UINT32_MAX, &v) == -1);
        CHECK(dm_parse_u32("x5000", 10, UINT32_MAX, &v) == -1);
        CHECK(dm_parse_u32(" 5", 10, UINT32_MAX, &v) == -1);
        CHECK(dm_parse_u32("5 ", 10, UINT32_MAX, &v) == -1);
        CHECK(dm_parse_u32("-1", 10, UINT32_MAX, &v) == -1);
        CHECK(dm_parse_u32("+1", 10, UINT32_MAX, &v) == -1);
        CHECK(dm_parse_u32("1e3", 10, UINT32_MAX, &v) == -1);
        CHECK(dm_parse_u32("0x10", 10, UINT32_MAX, &v) == -1);
        CHECK(dm_parse_u32("660", 8, 0777, &v) == 0 && v == 0660);
        CHECK(dm_parse_u32("0660", 8, 0777, &v) == 0 && v == 0660);
        CHECK(dm_parse_u32("777", 8, 0777, &v) == 0 && v == 0777);
        CHECK(dm_parse_u32("1000", 8, 0777, &v) == -1); /* above 0777 */
        CHECK(dm_parse_u32("680", 8, 0777, &v) == -1);  /* 8 is no octal digit */
        CHECK(dm_parse_u32("5", 7, 100, &v) == -1);     /* base not offered */
        CHECK(dm_parse_u32(NULL, 10, 100, &v) == -1);
        CHECK(dm_parse_u32("5", 10, 100, NULL) == -1);
        CHECK(dm_parse_u32("101", 10, 100, &v) == -1);
        /* the rule "timeout at least 4 times tick" must not wrap in 32 bits */
        CHECK(dm_timing_ok(4000, 100) == 1);
        CHECK(dm_timing_ok(399, 100) == 0);
        CHECK(dm_timing_ok(400, 100) == 1);
        CHECK(dm_timing_ok(5000, 0) == 0);
        CHECK(dm_timing_ok(UINT32_MAX, 1100000000u) == 0); /* 4 x tick > 2^32 */
        CHECK(dm_timing_ok(UINT32_MAX, 1073741823u) == 1);
    }

    /* status text */
    dm_init(&s, 0, 500);
    dm_require(&s, "planner");
    dm_register(&s, "motor", 100, 0);
    dm_register(&s, "logger", 1000, 0);
    dm_beat(&s, "motor", 40);
    dm_check(&s, 60);
    n = dm_status_format(&s, 60, buf, sizeof(buf));
    CHECK(n == strlen(buf));
    CHECK(strstr(buf, "OK, feeding") != NULL);
    CHECK(strstr(buf, "motor") != NULL && strstr(buf, "logger") != NULL);
    CHECK(strstr(buf, "required, not yet registered") != NULL);
    printf("%s", buf);

    dm_check(&s, 141); /* motor's deadline was 140 */
    n = dm_status_format(&s, 141, buf, sizeof(buf));
    CHECK(strstr(buf, "STARVING, 'motor' missed its deadline") != NULL);
    CHECK(strstr(buf, "FAILED") != NULL);
    printf("%s", buf);

    /* truncation never overruns */
    n = dm_status_format(&s, 141, buf, 20);
    CHECK(n == 19 && buf[19] == '\0');
    n = dm_status_format(&s, 141, buf, 1);
    CHECK(n == 0 && buf[0] == '\0');
    CHECK(dm_status_format(&s, 141, NULL, 0) == 0);

    printf(failures ? "test_proto: %d FAILED\n" : "test_proto: all passed\n",
           failures);
    return failures != 0;
}
