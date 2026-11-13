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

// The Python helper process of one script, and the few things of the OS the
// plugin needs. The messages go over the helper's stdin and stdout; its
// stderr is read separately. The processes the helper starts end with it:
// on Linux it is the leader of its own process group, on Windows it is in a
// job object.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <mutex>
#include <string>
#include <vector>

namespace script_python {

struct ExitStatus {
    // the exit code of the process
    int code = 0;
    // Linux: the signal that ended the process, 0 if it exited
    int signal = 0;
};

class HelperProcess {
public:
    HelperProcess();
    ~HelperProcess();

    // Starts argv[0], searched on the PATH if it has no folder. The strings
    // are UTF-8. On an error, the reason in error.
    bool start(const std::vector<std::string> &argv, std::string &error);

    // The messages. write: false if the helper has closed its stdin; read:
    // exactly length bytes, false at the end of its stdout.
    bool write(const void *data, size_t length);
    bool read(void *data, size_t length);

    // Reads stderr. The number of bytes read, 0 at its end, -1 if nothing
    // came in timeoutMs.
    int readStderr(char *buffer, size_t size, uint32_t timeoutMs);

    // Waits until the helper has ended, then ends the processes it started.
    ExitStatus wait();

    // Ends the helper and the processes it started; from any thread, does
    // nothing after wait() has returned.
    void kill();

private:
    // kill() and the end of wait()
    std::mutex m_mutex;
    bool m_ended = false;

#if defined(_WIN32)
    void *m_process = nullptr;
    void *m_job = nullptr;
    void *m_stdin = nullptr;
    void *m_stdout = nullptr;
    void *m_stderr = nullptr;
#else
    int m_pid = -1;
    // stdin and stdout of the helper
    int m_socket = -1;
    int m_stderr = -1;
#endif
};

// the folder of the plugin library
std::string getPluginFolder();

bool fileExists(const std::string &path);

// an environment variable, empty if not set
std::string getEnvironmentVariable(const char *name);

#if defined(_WIN32)
const char PATH_SEPARATOR = '\\';
#else
const char PATH_SEPARATOR = '/';
#endif

} // namespace script_python
