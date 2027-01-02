#include "PluginProcess.h"
#include "plugins/SharedExchange.h"

#include <array>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <new>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <uuid/uuid.h>

namespace dj::app
{
PluginProcess::PluginProcess()
{
    uuid_t id{};
    uuid_generate_random(id);
    uuid_string_t name{};
    uuid_unparse(id, name);
    name[0] = '/';
    name[30] = 0;
    descriptor = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (descriptor < 0)
        return;
    // Only the inherited descriptor can reopen this region. No audio file or
    // persistent name remains, even if the parent or auxiliary process crashes.
    if (shm_unlink(name) || ftruncate(descriptor, sizeof(audio::PluginExchange)))
        return;
    // Darwin keeps FD_CLOEXEC on a spawn dup2 from a descriptor to itself.
    // Make sure the child action always duplicates to a different number.
    if (descriptor == plugins::kSharedDescriptor)
    {
        const int duplicate = fcntl(descriptor, F_DUPFD_CLOEXEC, descriptor + 1);
        close(descriptor);
        descriptor = duplicate;
    }
    link = plugins::mapExchange(descriptor);
    if (link)
        new (link) audio::PluginExchange{};
}

PluginProcess::~PluginProcess()
{
    if (link)
    {
        link->quit.store(1);
        for (int i = 0; i < 30 && running(); ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            poll();
        }
        if (running())
        {
            kill(child, SIGKILL);
            while (waitpid(child, nullptr, 0) < 0 && errno == EINTR)
            {
            }
        }
        munmap(link, sizeof(*link));
    }
    if (descriptor >= 0)
        close(descriptor);
}

auto PluginProcess::poll() -> bool
{
    int status{};
    if (!running())
        return true;
    const auto result = waitpid(child, &status, WNOHANG);
    if (!result || (result < 0 && errno == EINTR))
        return true;
    child = 0;
    link->token.store(0);
    return result > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

auto PluginProcess::open(const std::string &executable, const std::string &command) -> bool
{
    poll();
    if (!link || running())
        return false;
    // A locally chosen effect does not need credentials from the launching shell.
    std::array<std::string, 6> values{};
    std::array<char *, 7> environment{};
    std::size_t count{};
    for (const auto *name :
         {"HOME", "TMPDIR", "USER", "LANG", "LOGNAME", "__CF_USER_TEXT_ENCODING"})
        if (const auto *value = std::getenv(name))
        {
            values[count] = std::string(name) + "=" + value;
            environment[count] = values[count].data();
            ++count;
        }
    posix_spawn_file_actions_t actions{};
    posix_spawnattr_t attr{};
    if (posix_spawn_file_actions_init(&actions))
        return false;
    if (posix_spawnattr_init(&attr))
    {
        posix_spawn_file_actions_destroy(&actions);
        return false;
    }
    link->quit.store(0);
    std::string path = executable, argument = command;
    std::array<char *, 3> args{path.data(), argument.data(), nullptr};
    pid_t pid{};
    const bool ok =
        !posix_spawnattr_setflags(&attr, POSIX_SPAWN_CLOEXEC_DEFAULT) &&
        !posix_spawn_file_actions_adddup2(&actions, descriptor, plugins::kSharedDescriptor) &&
        !posix_spawn(&pid, path.data(), &actions, &attr, args.data(), environment.data());
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&actions);
    if (ok)
        child = pid;
    return ok;
}
} // namespace dj::app
