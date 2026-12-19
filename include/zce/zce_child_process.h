#pragma once
// ***************************************************************
//  zce_child_process  -  a program this process starts, reads and stops, with what it starts
// ***************************************************************
// zce::Process is a HostVM worker: the host's own program, talking to its host through a pipe of
// zdp packets and restarted by it. A ChildProcess is any other program a process runs and waits
// for: a task a module starts per run (ymwang78/KeelTask), a solver run headless. libuv cannot be
// used for that from outside libzce: a module links the shared libzce, which exports no libuv.
// ***************************************************************
#include <zce/zce_config.h>
#include <zce/zce_object.h>
#include <zce/zce_object_counter.h>

#include <csignal>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace zce {

class Reactor;
class TaskQueue;

/**
 * @brief A program this process starts as a child and watches on a Reactor, together with the
 * processes the child starts in turn (its tree).
 *
 * - argv reaches the program as it is: no shell parses it, so no argument is ever taken for shell
 *   syntax. A program name without a directory is looked up in PATH. Strings are UTF-8.
 * - The child inherits this process's environment with Options::env set over it, and starts in
 *   Options::cwd. By default its stdin is the null device; when Options::stdin_pipe is true its
 *   stdin is a writable pipe driven by write() and closeStdin(). Its stdout and stderr are pipes
 *   read here.
 * - kill() reaches the whole tree. On POSIX the child leads a new session, and so a process group
 *   of its own (setsid()), which kill() signals. On Windows the child is put in a job object of its
 *   own, which kill() terminates and which can enforce Options::job_memory_limit_bytes and
 *   Options::job_cpu_rate; a process it starts in its first microseconds, before start() has put it
 *   in the job, is not in it. A process that leaves the group (a daemon calling setsid()) or the
 *   job (CREATE_BREAKAWAY_FROM_JOB) is out of reach.
 * - When the child exits, whatever it left running in its tree is killed. The exit is delivered
 *   after the output: once both pipes are closed, or Options::exit_drain_msec after the exit when
 *   a process out of reach still holds them.
 * - When this process dies, on Windows the job goes with it and the tree is killed. On POSIX
 *   nothing kills the child: a program that must not outlive this process watches for it itself
 *   (prctl(PR_SET_PDEATHSIG), as HostVM workers do), since libuv runs no code between fork() and
 *   exec().
 * - The callbacks run on the Reactor's thread or, when a TaskQueue is given, are delegated to it
 *   in the order they come. The exit callback is the last one. Dropping the last reference to the
 *   ChildProcess kills the tree, and no callback starts after that.
 *
 * start(), write(), closeStdin() and kill() may be called from any thread. Called from another
 * thread, they run on the Reactor's thread and wait for it there, so they must not be called from
 * a thread the Reactor's thread waits for. The destructor does not wait.
 */
class ZCE_API ChildProcess : public zce::Object {
    ZCE_OBJECT_DECLARE;
    struct Impl;
    zce::SmartPtr<Impl> impl_;

  public:
    /// Called when pendingStdinBytes() drops to 0 after queued stdin writes finish flushing.
    using WriteDrainedCallback = std::function<void()>;

    struct Options {
        /// The program and its arguments. argv[0] is a path, or a name looked up in PATH.
        std::vector<std::string> argv;
        /// Variables set over the inherited environment, as name and value. Names cannot be
        /// empty or contain '='; on Windows they are not case sensitive.
        std::vector<std::pair<std::string, std::string>> env;
        /// The working directory; empty for this process's.
        std::string cwd;
        /// How long, in milliseconds, output is still waited for after the exit, while a process
        /// out of the tree's reach holds the pipes open. Then they are closed.
        unsigned exit_drain_msec = 1000;
        /// When true, child stdio[0] is a pipe writable via write() / closeStdin() instead of the
        /// null device. On POSIX, processes using stdin_pipe MUST ignore SIGPIPE (e.g.
        /// signal(SIGPIPE, SIG_IGN), which zce::Service installs automatically) so writes after the
        /// child closes stdin fail cleanly with UV_EPIPE instead of terminating the parent.
        bool stdin_pipe = false;
        /// When > 0 on Windows, sets JOB_OBJECT_LIMIT_JOB_MEMORY on the child's Job Object (nested
        /// jobs are supported on Windows 8+). start() fails closed (terminates the child and
        /// returns a negative error) if the requested limit cannot be enforced. On POSIX, memory
        /// limits are enforced externally via cgroup v2 / systemd scope (never RLIMIT_AS).
        uint64_t job_memory_limit_bytes = 0;
        /// When > 0 (1..10000 in 0.01% units, 10000 = 100%), sets a hard CPU cap
        /// (JOB_OBJECT_CPU_RATE_CONTROL_ENABLE | JOB_OBJECT_CPU_RATE_CONTROL_HARD_CAP) on the
        /// child's Windows Job Object (nested job CPU rate control requires Windows 10 1709+ /
        /// Server 2019+). Values > 10000 are rejected with UV_EINVAL on all platforms; on Windows,
        /// start() fails closed if the requested cap cannot be applied. On POSIX, CPU limits are
        /// enforced externally via cgroup v2 / systemd scope.
        uint32_t job_cpu_rate = 0;
        /// Maximum bytes allowed to wait in the stdin write queue (including the write in flight)
        /// before write() refuses new data with UV_EAGAIN (a single write larger than this cap is
        /// rejected immediately with UV_E2BIG). 0 disables the cap.
        size_t max_pending_stdin_bytes = 4 * 1024 * 1024;
        /// Optional callback invoked when pendingStdinBytes() drops to 0 after queued stdin writes
        /// complete (not invoked when the pipe is closing or errored), matching ABI-6
        /// IStream::on_write_drained() semantics.
        WriteDrainedCallback on_stdin_drained;
    };

    /// The pipe output came from.
    enum Stream { STREAM_STDOUT = 1, STREAM_STDERR = 2 };

    /// Output as it arrives, in pieces of any size. stream is a Stream.
    using OutputCallback = std::function<void(int stream, const char* data, size_t len)>;

    /// The exit: the exit status, and the signal that ended the child, 0 if none. Windows has no
    /// signals: there term_signal is the signal kill() was called with, when the child ended
    /// after that call, and the exit status is that signal too.
    using ExitCallback = std::function<void(int64_t exit_status, int term_signal)>;

    /// syncque, when given, runs the callbacks instead of the Reactor's thread.
    explicit ChildProcess(const zce::SmartPtr<Reactor>& reactor,
                          const zce::SmartPtr<TaskQueue>& syncque = zce::SmartPtr<TaskQueue>());

    /// Kills the tree if the child still runs, without waiting for the Reactor's thread, even past
    /// its delegate cap. No callback starts after it. The handles are closed without waiting for
    /// the exit, and a POSIX child is reaped: a Reactor that is stopping, or that is destroyed
    /// after it stopped, finishes closing them without a restart. Called after the Reactor has
    /// stopped, it does that work here and does not hold the Reactor any more.
    ~ChildProcess();

    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;

    /**
     * @brief Starts the program. A ChildProcess starts once: any later call returns -1, after a
     * failed one too. To try another program, use another ChildProcess.
     * @return 0, or a negative error: libuv's (UV_ENOENT when there is no such program, UV_EINVAL
     * for an empty argv, bad variable name, or job_cpu_rate > 10000), or -1 when start() was
     * called before, or the Reactor does not run or refused the call.
     */
    int start(const Options& options, const OutputCallback& on_output, const ExitCallback& on_exit);

    /**
     * @brief Queues data to be written to the child's stdin pipe (requires Options::stdin_pipe).
     * @return 0 when queued; UV_EINVAL if data is null with len > 0, or after start() when
     * Options::stdin_pipe was false; UV_EPIPE before start() is called, once the child exits or
     * closeStdin() is called, or when the Reactor is not running; UV_E2BIG if len alone exceeds
     * Options::max_pending_stdin_bytes; UV_EAGAIN if queuing len bytes on top of currently pending
     * data would exceed Options::max_pending_stdin_bytes; or a negative libuv/reactor error.
     *
     * On POSIX, callers MUST ensure SIGPIPE is ignored (SIG_IGN) so writing to a broken child
     * pipe returns UV_EPIPE rather than terminating the process.
     */
    int write(const char* data, size_t len);

    /// Bytes currently queued for writing to stdin, including the write in flight. Safe from any
    /// thread.
    size_t pendingStdinBytes() const;

    /**
     * @brief Gracefully closes the child's stdin pipe to deliver EOF once all previously queued
     * writes have flushed. Further write() calls fail with UV_EPIPE. No-op if stdin is not open or
     * already closing.
     */
    void closeStdin();

    /**
     * @brief Sends signum to the tree: to its process group on POSIX. On Windows any signum
     * terminates the job's processes at once, with signum as their exit status.
     * @return 0 when sent; a negative error when the child does not run (UV_ESRCH) or the signal
     * could not be sent.
     */
    int kill(int signum = SIGTERM);

    /// The child's pid while it runs; 0 before start() and once its exit is delivered.
    int pid() const;

    /// Started, and the exit not delivered yet.
    bool isRunning() const;
};

using ChildProcessPtr = zce::SmartPtr<ChildProcess>;

}  // namespace zce
