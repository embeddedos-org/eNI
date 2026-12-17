// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Portable scratch-file paths for tests

#ifndef ENI_TESTS_SUPPORT_TMP_PATH_H
#define ENI_TESTS_SUPPORT_TMP_PATH_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#include <process.h>
#define ENI_TEST_GETPID() ((long)_getpid())
#define ENI_TEST_TMP_FALLBACK "."
#else
#include <unistd.h>
#define ENI_TEST_GETPID() ((long)getpid())
#define ENI_TEST_TMP_FALLBACK "/tmp"
#endif

/* Large enough for any temp directory a CI runner or developer machine uses;
 * eni_test_tmp_path() aborts rather than truncate if it is not. */
#define ENI_TEST_PATH_MAX 1024

/*
 * Write "<tmpdir>/p<pid>_<name>" into buf and return buf.
 *
 * <tmpdir> is the first non-empty of TMPDIR, TEMP, TMP, falling back to /tmp
 * (POSIX) or the working directory (Windows), so the suite does not depend on
 * a writable /tmp. The process id keeps two concurrent runs of the same test
 * binary from sharing a fixture file.
 *
 * A path that does not fit is a broken test environment, not a condition for
 * the test to tolerate: writing a truncated path could touch an unrelated file,
 * so this aborts instead.
 */
static inline const char *eni_test_tmp_path(char *buf, size_t size, const char *name)
{
    static const char *const vars[] = { "TMPDIR", "TEMP", "TMP" };
    const char *dir = NULL;
    for (size_t i = 0; i < sizeof(vars) / sizeof(vars[0]); i++) {
        const char *v = getenv(vars[i]);
        if (v && v[0] != '\0') { dir = v; break; }
    }
    if (!dir) dir = ENI_TEST_TMP_FALLBACK;

    /* TMPDIR on macOS ends in '/'; avoid producing "dir//name". */
    size_t dlen = 0;
    while (dir[dlen] != '\0') dlen++;
    while (dlen > 1 && (dir[dlen - 1] == '/' || dir[dlen - 1] == '\\')) dlen--;

    int n = snprintf(buf, size, "%.*s/p%ld_%s", (int)dlen, dir, ENI_TEST_GETPID(), name);
    if (n < 0 || (size_t)n >= size) {
        fprintf(stderr, "eni_test_tmp_path: path for '%s' does not fit in %zu bytes\n",
                name, size);
        abort();
    }
    return buf;
}

#endif /* ENI_TESTS_SUPPORT_TMP_PATH_H */
