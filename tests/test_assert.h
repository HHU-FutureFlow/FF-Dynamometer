#ifndef TEST_ASSERT_H
#define TEST_ASSERT_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define TEST_ASSERT(cond)                                                     \
  do {                                                                        \
    g_tests_run++;                                                            \
    if (!(cond)) {                                                            \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
      g_tests_failed++;                                                       \
    }                                                                         \
  } while (0)

#define TEST_ASSERT_EQ_U32(actual, expected)                                  \
  do {                                                                        \
    uint32_t _a = (uint32_t)(actual);                                         \
    uint32_t _e = (uint32_t)(expected);                                       \
    g_tests_run++;                                                            \
    if (_a != _e) {                                                           \
      fprintf(stderr, "FAIL %s:%d: got 0x%08X (%u), expected 0x%08X (%u)\n",  \
              __FILE__, __LINE__, _a, _a, _e, _e);                            \
      g_tests_failed++;                                                       \
    }                                                                         \
  } while (0)

#define TEST_ASSERT_EQ_I32(actual, expected)                                  \
  do {                                                                        \
    int32_t _a = (int32_t)(actual);                                           \
    int32_t _e = (int32_t)(expected);                                         \
    g_tests_run++;                                                            \
    if (_a != _e) {                                                           \
      fprintf(stderr, "FAIL %s:%d: got %d, expected %d\n",                    \
              __FILE__, __LINE__, _a, _e);                                    \
      g_tests_failed++;                                                       \
    }                                                                         \
  } while (0)

#define TEST_ASSERT_EQ_STR(actual, expected)                                  \
  do {                                                                        \
    const char *_a = (actual);                                                \
    const char *_e = (expected);                                              \
    g_tests_run++;                                                            \
    if (strcmp(_a, _e) != 0) {                                                \
      fprintf(stderr, "FAIL %s:%d: got \"%s\", expected \"%s\"\n",            \
              __FILE__, __LINE__, _a, _e);                                    \
      g_tests_failed++;                                                       \
    }                                                                         \
  } while (0)

#define TEST_SUMMARY(name)                                                    \
  do {                                                                        \
    if (g_tests_failed == 0) {                                                \
      printf("[PASS] %s (%d assertions)\n", (name), g_tests_run);             \
      return 0;                                                               \
    }                                                                         \
    fprintf(stderr, "[FAIL] %s (%d/%d failed)\n", (name), g_tests_failed,     \
            g_tests_run);                                                     \
    return 1;                                                                 \
  } while (0)

#endif /* TEST_ASSERT_H */
