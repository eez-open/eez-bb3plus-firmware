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

#include "helper_process.h"

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#else

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#endif

namespace script_python {

#if defined(_WIN32)

////////////////////////////////////////////////////////////////////////////////
// Windows

static std::wstring toWide(const std::string &text) {
    if (text.empty()) {
        return std::wstring();
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    std::wstring result(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), &result[0], n);
    return result;
}

static std::string toUtf8(const wchar_t *text, size_t length) {
    if (length == 0) {
        return std::string();
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, text, (int)length, nullptr, 0, nullptr, nullptr);
    std::string result(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, (int)length, &result[0], n, nullptr, nullptr);
    return result;
}

static std::string errorText(DWORD error) {
    wchar_t *text = nullptr;
    DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                  nullptr, error, 0, (LPWSTR)&text, 0, nullptr);
    std::string result;
    if (length > 0 && text) {
        result = toUtf8(text, length);
        while (!result.empty() && (result.back() == '\n' || result.back() == '\r' || result.back() == '.' || result.back() == ' ')) {
            result.pop_back();
        }
    } else {
        result = "error " + std::to_string(error);
    }
    if (text) {
        LocalFree(text);
    }
    return result;
}

// an argument of the command line, quoted as CommandLineToArgvW reads it
static void appendArgument(std::wstring &commandLine, const std::wstring &argument) {
    if (!commandLine.empty()) {
        commandLine += L' ';
    }
    if (!argument.empty() && argument.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        commandLine += argument;
        return;
    }
    commandLine += L'"';
    for (auto it = argument.begin();; ++it) {
        size_t backslashes = 0;
        while (it != argument.end() && *it == L'\\') {
            ++it;
            ++backslashes;
        }
        if (it == argument.end()) {
            commandLine.append(backslashes * 2, L'\\');
            break;
        }
        if (*it == L'"') {
            commandLine.append(backslashes * 2 + 1, L'\\');
        } else {
            commandLine.append(backslashes, L'\\');
        }
        commandLine += *it;
    }
    commandLine += L'"';
}

static void closeHandle(void *&handle) {
    if (handle) {
        CloseHandle((HANDLE)handle);
        handle = nullptr;
    }
}

HelperProcess::HelperProcess() {}

HelperProcess::~HelperProcess() {
    closeHandle(m_stdin);
    closeHandle(m_stdout);
    closeHandle(m_stderr);
    closeHandle(m_process);
    // JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    closeHandle(m_job);
}

bool HelperProcess::start(const std::vector<std::string> &argv, std::string &error) {
    // the ends of the pipes the helper gets are inherited, ours aren't
    SECURITY_ATTRIBUTES inherit = { sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
    HANDLE stdinRead = nullptr, stdinWrite = nullptr;
    HANDLE stdoutRead = nullptr, stdoutWrite = nullptr;
    HANDLE stderrRead = nullptr, stderrWrite = nullptr;
    if (!CreatePipe(&stdinRead, &stdinWrite, &inherit, 0) || !CreatePipe(&stdoutRead, &stdoutWrite, &inherit, 0) ||
        !CreatePipe(&stderrRead, &stderrWrite, &inherit, 0)) {
        error = errorText(GetLastError());
        for (HANDLE handle : { stdinRead, stdinWrite, stdoutRead, stdoutWrite, stderrRead, stderrWrite }) {
            if (handle) {
                CloseHandle(handle);
            }
        }
        return false;
    }
    SetHandleInformation(stdinWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(stdoutRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(stderrRead, HANDLE_FLAG_INHERIT, 0);

    // the helper inherits only these three handles, not the other
    // inheritable handles of BB3+ (the sockets)
    HANDLE inherited[3] = { stdinRead, stdoutWrite, stderrWrite };
    SIZE_T attributeListSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeListSize);
    std::vector<char> attributeListData(attributeListSize);
    auto attributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)attributeListData.data();
    InitializeProcThreadAttributeList(attributeList, 1, 0, &attributeListSize);
    UpdateProcThreadAttribute(attributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited), nullptr, nullptr);

    STARTUPINFOEXW startupInfo = {};
    startupInfo.StartupInfo.cb = sizeof(startupInfo);
    startupInfo.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startupInfo.StartupInfo.hStdInput = stdinRead;
    startupInfo.StartupInfo.hStdOutput = stdoutWrite;
    startupInfo.StartupInfo.hStdError = stderrWrite;
    startupInfo.lpAttributeList = attributeList;

    std::wstring commandLine;
    for (auto &argument : argv) {
        appendArgument(commandLine, toWide(argument));
    }

    // suspended until it is in the job; no console window
    PROCESS_INFORMATION processInfo = {};
    BOOL created = CreateProcessW(nullptr, &commandLine[0], nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                                  &startupInfo.StartupInfo, &processInfo);
    DWORD createError = GetLastError();

    DeleteProcThreadAttributeList(attributeList);
    CloseHandle(stdinRead);
    CloseHandle(stdoutWrite);
    CloseHandle(stderrWrite);

    if (!created) {
        error = errorText(createError);
        CloseHandle(stdinWrite);
        CloseHandle(stdoutRead);
        CloseHandle(stderrRead);
        return false;
    }

    // the processes the helper starts are in the job too, and all of them
    // end when the job is closed
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
            !AssignProcessToJobObject(job, processInfo.hProcess)) {
            CloseHandle(job);
            job = nullptr;
        }
    }
    ResumeThread(processInfo.hThread);
    CloseHandle(processInfo.hThread);

    m_process = processInfo.hProcess;
    m_job = job;
    m_stdin = stdinWrite;
    m_stdout = stdoutRead;
    m_stderr = stderrRead;
    return true;
}

bool HelperProcess::write(const void *data, size_t length) {
    const char *p = (const char *)data;
    while (length > 0) {
        DWORD written = 0;
        if (!WriteFile((HANDLE)m_stdin, p, (DWORD)length, &written, nullptr)) {
            return false;
        }
        p += written;
        length -= written;
    }
    return true;
}

bool HelperProcess::read(void *data, size_t length) {
    char *p = (char *)data;
    while (length > 0) {
        DWORD n = 0;
        if (!ReadFile((HANDLE)m_stdout, p, (DWORD)length, &n, nullptr) || n == 0) {
            return false;
        }
        p += n;
        length -= n;
    }
    return true;
}

int HelperProcess::readStderr(char *buffer, size_t size, uint32_t timeoutMs) {
    // anonymous pipes have no wait with a timeout: look every 10 ms
    ULONGLONG deadline = GetTickCount64() + timeoutMs;
    for (;;) {
        DWORD available = 0;
        if (!PeekNamedPipe((HANDLE)m_stderr, nullptr, 0, nullptr, &available, nullptr)) {
            return 0;
        }
        if (available > 0) {
            DWORD n = 0;
            if (!ReadFile((HANDLE)m_stderr, buffer, (DWORD)(available < size ? available : size), &n, nullptr) || n == 0) {
                return 0;
            }
            return (int)n;
        }
        if (GetTickCount64() >= deadline) {
            return -1;
        }
        Sleep(10);
    }
}

ExitStatus HelperProcess::wait() {
    WaitForSingleObject((HANDLE)m_process, INFINITE);

    std::lock_guard<std::mutex> lock(m_mutex);
    ExitStatus status;
    DWORD code = 0;
    GetExitCodeProcess((HANDLE)m_process, &code);
    status.code = (int)code;
    if (m_job) {
        TerminateJobObject((HANDLE)m_job, 1);
    }
    m_ended = true;
    return status;
}

void HelperProcess::kill() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_ended || !m_process) {
        return;
    }
    if (m_job) {
        TerminateJobObject((HANDLE)m_job, 1);
    } else {
        TerminateProcess((HANDLE)m_process, 1);
    }
}

std::string getPluginFolder() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)&getPluginFolder, &module);
    std::vector<wchar_t> path(MAX_PATH);
    for (;;) {
        DWORD n = GetModuleFileNameW(module, path.data(), (DWORD)path.size());
        if (n < path.size()) {
            std::string result = toUtf8(path.data(), n);
            size_t slash = result.find_last_of("\\/");
            return slash == std::string::npos ? std::string(".") : result.substr(0, slash);
        }
        path.resize(path.size() * 2);
    }
}

bool fileExists(const std::string &path) {
    DWORD attributes = GetFileAttributesW(toWide(path).c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::string getEnvironmentVariable(const char *name) {
    std::wstring wideName = toWide(name);
    DWORD n = GetEnvironmentVariableW(wideName.c_str(), nullptr, 0);
    if (n == 0) {
        return std::string();
    }
    std::vector<wchar_t> value(n);
    n = GetEnvironmentVariableW(wideName.c_str(), value.data(), n);
    return toUtf8(value.data(), n);
}

#else

////////////////////////////////////////////////////////////////////////////////
// Linux (POSIX)

static void closeFd(int &fd) {
    if (fd >= 0) {
        close(fd);
        fd = -1;
    }
}

static void setCloseOnExec(int fd) {
    fcntl(fd, F_SETFD, fcntl(fd, F_GETFD) | FD_CLOEXEC);
}

HelperProcess::HelperProcess() {}

HelperProcess::~HelperProcess() {
    closeFd(m_socket);
    closeFd(m_stderr);
}

bool HelperProcess::start(const std::vector<std::string> &argv, std::string &error) {
    // one socket for stdin and stdout: a write to it never raises SIGPIPE
    // (MSG_NOSIGNAL)
    int sockets[2];
    int stderrPipe[2];
#if defined(SOCK_CLOEXEC)
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) != 0) {
#else
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != 0) {
#endif
        error = strerror(errno);
        return false;
    }
    if (pipe(stderrPipe) != 0) {
        error = strerror(errno);
        close(sockets[0]);
        close(sockets[1]);
        return false;
    }
    setCloseOnExec(sockets[0]);
    setCloseOnExec(sockets[1]);
    setCloseOnExec(stderrPipe[0]);
    setCloseOnExec(stderrPipe[1]);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, sockets[1], 0);
    posix_spawn_file_actions_adddup2(&actions, sockets[1], 1);
    posix_spawn_file_actions_adddup2(&actions, stderrPipe[1], 2);
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 34))
    // the descriptors of BB3+ opened without FD_CLOEXEC
    posix_spawn_file_actions_addclosefrom_np(&actions, 3);
#endif

    // Its own process group (kill ends the processes it started too), no
    // blocked signals (BB3+ blocks the stop signals in its threads), and the
    // default action of the signals BB3+ ignores (SIGPIPE): an ignored
    // signal stays ignored after exec, and Python doesn't raise
    // KeyboardInterrupt for SIGINT if it was ignored at its start.
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    sigset_t noSignals;
    sigemptyset(&noSignals);
    posix_spawnattr_setsigmask(&attributes, &noSignals);
    sigset_t defaultSignals;
    sigemptyset(&defaultSignals);
    for (int signalNumber : { SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGPIPE, SIGCHLD, SIGALRM, SIGUSR1, SIGUSR2 }) {
        sigaddset(&defaultSignals, signalNumber);
    }
    posix_spawnattr_setsigdefault(&attributes, &defaultSignals);
    posix_spawnattr_setpgroup(&attributes, 0);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);

    std::vector<char *> args;
    for (auto &argument : argv) {
        args.push_back(const_cast<char *>(argument.c_str()));
    }
    args.push_back(nullptr);

    pid_t pid;
    int result = posix_spawnp(&pid, argv[0].c_str(), &actions, &attributes, args.data(), environ);

    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    close(sockets[1]);
    close(stderrPipe[1]);

    if (result != 0) {
        error = strerror(result);
        close(sockets[0]);
        close(stderrPipe[0]);
        return false;
    }

    m_pid = pid;
    m_socket = sockets[0];
    m_stderr = stderrPipe[0];
    return true;
}

bool HelperProcess::write(const void *data, size_t length) {
    const char *p = (const char *)data;
    while (length > 0) {
#if defined(MSG_NOSIGNAL)
        ssize_t n = send(m_socket, p, length, MSG_NOSIGNAL);
#else
        ssize_t n = send(m_socket, p, length, 0);
#endif
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        p += n;
        length -= n;
    }
    return true;
}

bool HelperProcess::read(void *data, size_t length) {
    char *p = (char *)data;
    while (length > 0) {
        ssize_t n = recv(m_socket, p, length, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        p += n;
        length -= n;
    }
    return true;
}

int HelperProcess::readStderr(char *buffer, size_t size, uint32_t timeoutMs) {
    for (;;) {
        pollfd fd = { m_stderr, POLLIN, 0 };
        int result = poll(&fd, 1, (int)timeoutMs);
        if (result < 0 && errno == EINTR) {
            continue;
        }
        if (result == 0) {
            return -1;
        }
        if (result < 0) {
            return 0;
        }
        ssize_t n = ::read(m_stderr, buffer, size);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return n > 0 ? (int)n : 0;
    }
}

ExitStatus HelperProcess::wait() {
    ExitStatus status;

    // Until the helper is reaped, its process ID stays its own and the ID of
    // its process group. So wait without reaping, end the processes it
    // started, then reap it.
    siginfo_t info;
    while (waitid(P_PID, (id_t)m_pid, &info, WEXITED | WNOWAIT) != 0 && errno == EINTR) {
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    ::kill(-m_pid, SIGKILL);
    int result;
    int waitStatus = 0;
    while ((result = waitpid(m_pid, &waitStatus, 0)) < 0 && errno == EINTR) {
    }
    if (result == m_pid) {
        if (WIFEXITED(waitStatus)) {
            status.code = WEXITSTATUS(waitStatus);
        } else if (WIFSIGNALED(waitStatus)) {
            status.signal = WTERMSIG(waitStatus);
        }
    }
    m_ended = true;
    return status;
}

void HelperProcess::kill() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_ended && m_pid > 0) {
        ::kill(-m_pid, SIGKILL);
    }
}

std::string getPluginFolder() {
    Dl_info info;
    if (dladdr((void *)&getPluginFolder, &info) && info.dli_fname) {
        std::string path = info.dli_fname;
        size_t slash = path.find_last_of('/');
        if (slash != std::string::npos) {
            return path.substr(0, slash);
        }
    }
    return ".";
}

bool fileExists(const std::string &path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

std::string getEnvironmentVariable(const char *name) {
    const char *value = getenv(name);
    return value ? value : "";
}

#endif

} // namespace script_python
