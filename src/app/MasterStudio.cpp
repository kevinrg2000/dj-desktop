#include "MasterStudio.h"
#include "Session.h"
#include "Text.h"
#include "infrastructure/MasterWriter.h"
#include <algorithm>

namespace dj::app
{
namespace
{
namespace fs = std::filesystem;
using recording::Stage;
using namespace std::chrono_literals;
auto pathOf(const juce::File &file) -> fs::path
{
#if JUCE_WINDOWS
    return file.getFullPathName().toWideCharPointer();
#else
    return file.getFullPathName().toRawUTF8();
#endif
}
auto available(const fs::path &path) -> std::uintmax_t
{
    const auto bytes = fs::space(path).available;
    if (bytes == static_cast<std::uintmax_t>(-1))
        throw std::runtime_error("Space unavailable");
    return bytes;
}
auto recoveryName(const fs::path &journal) -> std::string
{
    return "Recuperada-" + journal.stem().string().substr(8) + ".wav";
}
} // namespace
MasterStudio::~MasterStudio() { cancel = true; }
auto MasterStudio::result() const -> const recording::Result &
{
    return session.recording().result();
}
auto MasterStudio::recording() const -> bool { return session.recording().busy(); }
auto MasterStudio::plannedName() const -> juce::String { return "Master-" + nextId + "-0001.wav"; }
auto MasterStudio::rate() const -> unsigned
{
    if (result().rate && result().stage != Stage::cancelled)
        return result().rate;
    const auto hz = session.captureStatus().rate;
    return hz > 0 && hz <= 768000 ? static_cast<unsigned>(hz) : 0;
}
auto MasterStudio::lowSpace() const -> bool
{
    return space && *space < recording::MasterRun::requiredBytes(rate()) * (recording() ? 2U : 1U);
}
auto MasterStudio::canStart() const -> bool
{
    return !busy() && (result().stage == Stage::idle || result().stage == Stage::cancelled) &&
           session.snapshot().connected && (rate() == 44100 || rate() == 48000) && space &&
           !lowSpace() && destination != juce::File{};
}
void MasterStudio::selectFolder(const juce::File &file)
{
    if (busy() || file == juce::File{})
        return;
    nextId = juce::Uuid{}.toString();
    session.recording().reset();
    destination = file;
    scan();
}
void MasterStudio::scan()
{
    space.reset();
    choices.clear();
    message = tr("Comprobando la carpeta y las tomas pendientes…");
    try
    {
        job = std::async(std::launch::async, inspect, pathOf(destination), std::cref(cancel));
    }
    catch (const std::exception &)
    {
        message = tr("No se pudo revisar la carpeta. Vuelve a elegirla.");
    }
}
auto MasterStudio::inspect(const fs::path &path, const std::atomic<bool> &cancelled) -> Inspection
{
    Inspection info;
    if (!fs::is_directory(fs::symlink_status(path)))
        throw std::invalid_argument("Invalid destination");
    info.available = available(path);
    unsigned checked{};
    for (const auto &entry : fs::directory_iterator(path))
    {
        if (cancelled.load())
            break;
        const auto &file = entry.path();
        if (file.extension() != ".journal" ||
            !file.filename().native().starts_with(fs::path(".master-").native()))
            continue;
        if (++checked > 128)
        {
            info.detail =
                tr("Se revisaron los primeros 128 registros. Elige otra carpeta para grabar.");
            info.available.reset();
            break;
        }
        try
        {
            const auto data = io::MasterWriter::inspect(file);
            const auto name = recoveryName(file);
            if (fs::symlink_status(path / name).type() != fs::file_type::not_found)
            {
                info.detail = tr("Ya existe un destino de recuperación. Se ha conservado intacto.");
                continue;
            }
            info.files.push_back({file, juce::String(name), data.frames, data.rate});
        }
        catch (const std::exception &)
        {
            info.detail =
                tr("Hay registros que no se pueden verificar. Los originales siguen intactos.");
        }
    }
    return info;
}
void MasterStudio::start()
{
    if (!canStart())
        return;
    if (!session.recording().begin(pathOf(destination), io::MasterWriter::maxPartBytes,
                                   nextId.toStdString()))
    {
        message = tr("Revisa la salida de audio y el destino antes de iniciar.");
        return;
    }
    wasActive = true;
    message.clear();
    choices.clear();
    nextRefresh = Clock::now() + 3s;
}
void MasterStudio::stop() { session.recording().stop(); }
void MasterStudio::reset()
{
    if (busy())
        return;
    nextId = juce::Uuid{}.toString();
    session.recording().reset();
    if (destination != juce::File{})
        scan();
}
void MasterStudio::recover(const RecoveryChoice &choice)
{
    if (busy() || std::ranges::find(choices, choice) == choices.end())
        return;
    try
    {
        job = std::async(std::launch::async, restore, choice, choices);
        message = tr("Verificando y guardando una copia…");
    }
    catch (const std::exception &)
    {
        message = tr("No se pudo iniciar la copia. Vuelve a intentarlo.");
    }
}
auto MasterStudio::restore(const RecoveryChoice &choice, std::vector<RecoveryChoice> pending)
    -> Inspection
{
    const auto dir = choice.journal.parent_path();
    const auto data = io::MasterWriter::inspect(choice.journal);
    if (data.frames != choice.frames || data.rate != choice.rate)
        throw std::runtime_error("Recording changed");
    const auto bytes = available(dir);
    if (bytes <
        recording::MasterRun::kHeaderBytes + data.frames * recording::MasterRun::kFrameBytes)
        return {std::move(pending), bytes,
                tr("Falta espacio para la copia. Libera espacio y vuelve a elegir la carpeta.")};
    const auto name = recoveryName(choice.journal);
    io::MasterWriter::recover(choice.journal, dir / name);
    std::error_code error;
    const auto remaining = fs::space(dir, error).available;
    Inspection info;
    std::erase(pending, choice);
    info.files = std::move(pending);
    if (!error && remaining != static_cast<std::uintmax_t>(-1))
        info.available = remaining;
    info.detail = tr("Copia guardada · ") + juce::String(name);
    return info;
}
void MasterStudio::collect()
{
    if (!job.valid() || job.wait_for(0s) != std::future_status::ready)
        return;
    try
    {
        auto reply = job.get();
        choices = std::move(reply.files);
        message = reply.detail;
        space = reply.available;
    }
    catch (const std::exception &)
    {
        space.reset();
        choices.clear();
        message = tr("Revisa el espacio, la carpeta y los permisos. Vuelve a elegir el destino.");
    }
}
void MasterStudio::refreshSpace()
{
    try
    {
        if (refresh.valid() && refresh.wait_for(0s) == std::future_status::ready)
        {
            const auto bytes = refresh.get();
            if (wasActive && nextId == refreshId)
                space = bytes;
        }
        if (wasActive && !refresh.valid() && Clock::now() >= nextRefresh)
        {
            nextRefresh = Clock::now() + 3s;
            refreshId = nextId;
            refresh = std::async(std::launch::async, available, pathOf(destination));
        }
    }
    catch (const std::exception &)
    {
        if (wasActive && nextId == refreshId)
            space.reset();
    }
}
void MasterStudio::update()
{
    collect();
    if (wasActive && !recording())
    {
        wasActive = false;
        if (result().stage == Stage::interrupted || result().stage == Stage::fault ||
            result().stage == Stage::cancelled)
            scan();
    }
    refreshSpace();
}
} // namespace dj::app
