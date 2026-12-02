/* -*- mode: c; -*- */

#ifndef LIBFAXTIFF_TEST_TEST_H
#define LIBFAXTIFF_TEST_TEST_H

#include <stdio.h>
#include <stdlib.h>

struct test_t {
        unsigned passed, failed, warned;
        const char *name;
};

static struct test_t *g_test = 0;

static void
summarize_test(void)
{
        const struct test_t *p = g_test;

        if (0 == p)
                return;

        printf("\n# Summary for %s:\n", p->name);
        printf("#   Passed : %u\n", p->passed);
        printf("#   Failed : %u\n", p->failed);
        printf("#   Warned : %u\n", p->warned);
        printf("#   Total  : %u\n", p->passed + p->failed + p->warned);

        fflush(stdout);
}

static void
make_test(struct test_t *p, const char *name)
{
        p->passed = p->failed = p->warned = 0;
        p->name = name;
        g_test = p;
        atexit(summarize_test);
        printf("# Starting test suite: %s\n", name);
}

#define TEST_DETAIL(t, expr, line, msg)                                 \
        do {                                                            \
                if (!(expr)) {                                          \
                        printf("# FAIL [%s:%d]\n#   Expression: %s\n",  \
                               (t)->name, line, #expr);                 \
                        if ((msg) && (msg)[0])                          \
                                printf("#   %s\n", (msg));              \
                        printf("\n");                                   \
                        ++(t)->failed;                                  \
                } else {                                                \
                        ++(t)->passed;                                  \
                }                                                       \
        } while (0)

#define WARN_DETAIL(t, expr, line, msg)                                \
        do {                                                           \
                if (!(expr)) {                                         \
                        printf("# WARN [%s:%d]\n#   Expression: %s\n", \
                               (t)->name, line, #expr);                \
                        if ((msg) && (msg)[0])                         \
                                printf("#   %s\n", (msg));             \
                        printf("\n");                                  \
                        ++(t)->warned;                                 \
                }                                                      \
        } while (0)

#define TEST(t, expr, msg) TEST_DETAIL(t, expr, __LINE__, msg)
#define WARN(t, expr, msg) WARN_DETAIL(t, expr, __LINE__, msg)

#define NOTE(x)                       \
        do {                          \
                printf("\n# Note: "); \
                printf x;             \
                printf("\n");         \
        } while (0)

#define STEP(x)                       \
        do {                          \
                printf("\n# Step: "); \
                printf x;             \
                printf("\n");         \
        } while (0)

static void
dump_buffer(const char *buf, size_t n)
{
        size_t i;
        printf("## buffer dump:\n## ");
        for (i = 0; i < n; i++) {
                if (i && 0 == i % 16)
                        printf("\n## ");
                printf(" %02X ", ((const unsigned char *)buf)[i]);
        }
        printf("\n## \n");
}

#endif /* LIBFAXTIFF_TEST_TEST_H */
