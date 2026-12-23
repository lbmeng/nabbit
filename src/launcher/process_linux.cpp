#include "process.h"

#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/prctl.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace launcher {

static void checked(int error)
{
    if (error)
        throw std::system_error(error, std::generic_category());
}

struct Child::State {
    pid_t pid = -1;
    int output = -1;
    int writer = -1;

    ~State()
    {
        if (writer >= 0)
            close(writer);
        if (output >= 0) {
            close(output);
            if (pid > 0) {
                kill(-pid, SIGKILL);
                // A cancellation can race setsid() in a newly forked child
                kill(pid, SIGKILL);
                while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
                }
            }
        }
    }
};

struct Spawn {
    posix_spawn_file_actions_t files;
    posix_spawnattr_t attr;

    Spawn()
    {
        checked(posix_spawn_file_actions_init(&files));
        if (int rc = posix_spawnattr_init(&attr)) {
            posix_spawn_file_actions_destroy(&files);
            checked(rc);
        }
    }
    ~Spawn()
    {
        posix_spawn_file_actions_destroy(&files);
        posix_spawnattr_destroy(&attr);
    }
};

Child::Child(const Command &cmd, bool supervised) : state(std::make_unique<State>())
{
    std::vector<std::string> args{cmd.program.native()};
    args.insert(args.end(), cmd.args.begin(), cmd.args.end());
    std::vector<char *> argv, env;
    for (auto &arg : args)
        argv.push_back(arg.data());
    argv.push_back(nullptr);
    for (char **p = environ; *p; ++p) {
        std::string_view var(*p);
        if (replaced_variable(!cmd.user.empty(), [&](auto key) { return var.starts_with(key); }))
            continue;
        env.push_back(*p);
    }
    std::string user = user_prefix + cmd.user.native();
    if (!cmd.user.empty())
        env.push_back(user.data());
    std::string site = no_site, bytecode = no_bytecode;
    env.insert(env.end(), {site.data(), bytecode.data(), nullptr});
    if (!supervised) {
        Spawn spawn;
        auto files = &spawn.files;
        checked(posix_spawnattr_setflags(&spawn.attr, POSIX_SPAWN_SETSID));
        checked(posix_spawn_file_actions_addchdir_np(files, cmd.directory.c_str()));
        checked(posix_spawn_file_actions_addopen(files, STDIN_FILENO, "/dev/null", O_RDONLY, 0));
        checked(posix_spawn_file_actions_addopen(files, STDOUT_FILENO, "/dev/null", O_WRONLY, 0));
        checked(posix_spawn_file_actions_adddup2(files, STDOUT_FILENO, STDERR_FILENO));
        checked(posix_spawn(&state->pid, cmd.program.c_str(), files, &spawn.attr, argv.data(),
                            env.data()));
        return;
    }

    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0)
        checked(errno);
    state->output = fds[0];
    state->writer = fds[1];
    if (fcntl(fds[0], F_SETFL, O_NONBLOCK) < 0)
        checked(errno);
    if (state->writer <= STDERR_FILENO) {
        int copy = fcntl(state->writer, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
        if (copy < 0)
            checked(errno);
        close(state->writer);
        state->writer = copy;
    }

    // No allocations or library locks in the child of a multithreaded GUI.
    // Only supervised workers die with their owner, never a launched game.
    auto parent = getpid();
    auto directory = cmd.directory.c_str();
    auto program = cmd.program.c_str();
    auto arguments = argv.data();
    auto environment = env.data();
    int writer = state->writer;
    auto pid = fork();
    if (pid < 0)
        checked(errno);
    if (pid == 0) {
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent || setsid() < 0
            || chdir(directory) || dup2(writer, STDOUT_FILENO) < 0
            || dup2(writer, STDERR_FILENO) < 0)
            _exit(126);
        int input = open("/dev/null", O_RDONLY);
        if (input < 0 || dup2(input, STDIN_FILENO) < 0)
            _exit(126);
        if (input != STDIN_FILENO)
            close(input);
        execve(program, arguments, environment);
        _exit(127);
    }
    state->pid = pid;
    close(state->writer);
    state->writer = -1;
}

Child::Child(Child &&) noexcept = default;
Child &Child::operator=(Child &&) noexcept = default;
Child::~Child() = default;

std::optional<int> Child::poll()
{
    if (state->pid <= 0)
        return std::nullopt;
    if (state->output >= 0) {
        // Reap only after signalling the group so the leader's PID cannot be reused
        siginfo_t info{};
        if (waitid(P_PID, state->pid, &info, WEXITED | WNOHANG | WNOWAIT) < 0 && errno != EINTR)
            checked(errno);
        if (!info.si_pid)
            return std::nullopt;
        kill(-state->pid, SIGKILL);
    }
    int status;
    auto rc = waitpid(state->pid, &status, WNOHANG);
    if (rc < 0 && errno != EINTR)
        checked(errno);
    if (rc <= 0)
        return std::nullopt;
    state->pid = -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -WTERMSIG(status);
}

size_t Child::read(char *buffer, size_t capacity)
{
    auto bytes = ::read(state->output, buffer, capacity);
    if (bytes < 0 && errno != EAGAIN && errno != EINTR)
        checked(errno);
    return bytes > 0 ? size_t(bytes) : 0;
}

Path executable_path()
{
    return fs::read_symlink("/proc/self/exe");
}

bool running_in(const Path &directory)
{
    for (auto &entry : fs::directory_iterator("/proc")) {
        std::error_code ec;
        auto file = fs::read_symlink(entry.path() / "exe", ec);
        if (!ec && within(file, directory))
            return true;
    }
    return false;
}

bool executable(const Path &path)
{
    return fs::is_regular_file(path) && access(path.c_str(), X_OK) == 0;
}

void open_directory(const Path &path)
{
    make_dirs(path);
    std::string absolute = fs::absolute(path).native();
    char tool[] = "xdg-open";
    char *args[] = {tool, absolute.data(), nullptr};
    pid_t pid;
    checked(posix_spawnp(&pid, tool, nullptr, nullptr, args, environ));
    std::thread([pid] {
        while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
        }
    }).detach();
}

std::string platform_version()
{
    struct utsname info{};
    return uname(&info) == 0 ? info.release : "unknown";
}

} // namespace launcher
