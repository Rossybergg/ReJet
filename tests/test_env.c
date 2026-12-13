/* The REJET_* switch helpers (loader/core/env.c), on real environment variables of this process. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include "test.h"
#include "env.h"

#define NAME "REJET_TEST_ENV_SWITCH"

void test_env(void)
{
    char buf[8];
    SetEnvironmentVariableA(NAME, NULL);
    CHECK(!env_present(NAME));
    CHECK(env_char(NAME) == 0);
    CHECK(!env_flag(NAME));
    CHECK(env_long(NAME, -7) == -7);           /* unset: the fallback */
    buf[0] = 'x';
    CHECK(!env_get(NAME, buf, sizeof buf) && buf[0] == 0);

    SetEnvironmentVariableA(NAME, "1");
    CHECK(env_present(NAME));
    CHECK(env_flag(NAME));
    CHECK(env_long(NAME, -7) == 1);

    SetEnvironmentVariableA(NAME, "0");
    CHECK(env_present(NAME) && !env_flag(NAME)); /* set but off */
    CHECK(env_char(NAME) == '0');
    CHECK(env_long(NAME, -7) == 0);

    SetEnvironmentVariableA(NAME, "300");
    CHECK(env_long(NAME, 0) == 300);
    CHECK(env_get(NAME, buf, sizeof buf) && !strcmp(buf, "300"));

    SetEnvironmentVariableA(NAME, "abc");
    CHECK(env_long(NAME, 5) == 0);             /* set but not a number: atol's 0, not the fallback */
    CHECK(env_char(NAME) == 'a' && !env_flag(NAME));

    SetEnvironmentVariableA(NAME, "12345678"); /* 9 bytes with the terminator: doesn't fit in 8 */
    CHECK(!env_get(NAME, buf, sizeof buf) && buf[0] == 0);
    {
        char big[9];
        CHECK(env_get(NAME, big, sizeof big) && !strcmp(big, "12345678")); /* exactly fits */
    }
    CHECK(env_long(NAME, 0) == 12345678);

    SetEnvironmentVariableA(NAME, NULL);
}
