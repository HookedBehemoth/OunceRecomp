#pragma once

#include <cerrno>
#include <cstdio>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

/// How a child process ended that ran a part of a test which ends the process
struct ChildEnd {
    int status = -1;    ///< waitpid's
    std::string said;   ///< its stderr

    bool HasExited(int code) const { return WIFEXITED(status) && WEXITSTATUS(status) == code; }
    bool HasSaid(const char* pText) const { return said.find(pText) != std::string::npos; }
};

/// Runs run() in a child of this process, for 20 s at most; the calling thread alone goes on in it
template <typename F>
ChildEnd RunInChild(F&& run) {
    ChildEnd end;
    int ends[2];
    if (pipe(ends) != 0) return end;
    std::fflush(nullptr);
    const pid_t child = fork();
    if (child == 0) {
        dup2(ends[1], STDERR_FILENO);
        close(ends[0]), close(ends[1]);
        alarm(20);
        run();
        _exit(0);
    }
    close(ends[1]);
    char part[512];
    for (ssize_t count; (count = read(ends[0], part, sizeof(part))) > 0 || (count < 0 && errno == EINTR);) {
        if (count > 0) end.said.append(part, static_cast<size_t>(count));
    }
    close(ends[0]);
    if (child < 0 || waitpid(child, &end.status, 0) != child) end.status = -1;
    return end;
}
