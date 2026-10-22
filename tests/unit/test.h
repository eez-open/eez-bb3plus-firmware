/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// A small test runner for the unit tests (test_main.cpp).
//
//     TEST(name) { CHECK(...); CHECK_EQ(a, b); FAIL("text %d", x); }
//
// A failed check is reported and the test goes on; the test fails if any
// check failed.

#pragma once

#include <stdarg.h>

struct TestCase {
    const char *name;
    const char *file;
    void (*function)();
};

void registerTest(const char *name, const char *file, void (*function)());
void testFail(const char *file, int line, const char *format, ...);

struct TestRegistrar {
    TestRegistrar(const char *name, const char *file, void (*function)()) {
        registerTest(name, file, function);
    }
};

#define TEST(name)                                                           \
    static void test_##name();                                               \
    static TestRegistrar test_registrar_##name(#name, __FILE__, test_##name); \
    static void test_##name()

#define CHECK(condition)                                                     \
    do {                                                                     \
        if (!(condition)) {                                                  \
            testFail(__FILE__, __LINE__, "CHECK(%s)", #condition);           \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        long long a_ = (long long)(a);                                       \
        long long b_ = (long long)(b);                                       \
        if (a_ != b_) {                                                      \
            testFail(__FILE__, __LINE__, "CHECK_EQ(%s, %s): %lld != %lld", #a, #b, a_, b_); \
        }                                                                    \
    } while (0)

#define FAIL(...) testFail(__FILE__, __LINE__, __VA_ARGS__)
