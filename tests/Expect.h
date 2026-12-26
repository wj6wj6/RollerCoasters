// What a check says and counts: expect(true or false, what it was) prints a
// line for it and counts it when it failed; main() then returns whether
// `failures` is still 0.
#pragma once

#include <cstdio>

inline int failures = 0;

inline void expect(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        ++failures;
}
