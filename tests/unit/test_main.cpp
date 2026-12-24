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

// Runs the unit tests: unit-tests [filter...] runs the tests whose name
// contains one of the filters (all without filters). Exit code 1 if a test
// failed.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

#include <string>
#include <vector>

#include "test.h"

static std::vector<TestCase> &testCases() {
    static std::vector<TestCase> cases;
    return cases;
}

void registerTest(const char *name, const char *file, void (*function)()) {
    testCases().push_back({ name, file, function });
}

static int g_checksFailed;
static std::string g_output;

void testFail(const char *file, int line, const char *format, ...) {
    // at most a few reports per test, a loop can fail many times
    if (++g_checksFailed > 10) {
        return;
    }
    const char *name = strrchr(file, '/');
    const char *name2 = strrchr(file, '\\');
    if (name2 > name) {
        name = name2;
    }
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    char line_text[700];
    snprintf(line_text, sizeof(line_text), "      %s:%d: %s\n", name ? name + 1 : file, line, text);
    g_output += line_text;
}

int main(int argc, char **argv) {
#ifdef _MSC_VER
    // a failed assertion of the library ends the tests, no message box waits for a click
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif

    int passed = 0;
    int failed = 0;
    for (const TestCase &test : testCases()) {
        bool selected = argc < 2;
        for (int i = 1; i < argc; i++) {
            if (strstr(test.name, argv[i])) {
                selected = true;
            }
        }
        if (!selected) {
            continue;
        }

        g_checksFailed = 0;
        g_output.clear();
        test.function();
        if (g_checksFailed == 0) {
            printf("PASS  %s\n", test.name);
            passed++;
        } else {
            printf("FAIL  %s\n%s", test.name, g_output.c_str());
            if (g_checksFailed > 10) {
                printf("      ... %d failed checks\n", g_checksFailed);
            }
            failed++;
        }
    }
    printf("\n%d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
