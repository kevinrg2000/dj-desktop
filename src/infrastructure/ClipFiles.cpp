#include "infrastructure/ClipStore.h"

#include "infrastructure/WavReader.h"

#include "infrastructure/MixExport.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>

#if defined(_WIN32)
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace dj::clips
{
namespace
{
namespace fs = std::filesystem;
constexpr auto kRecordBytes = 8U;
constexpr auto kHeaderBytes = 56U;
constexpr auto kMaxFrames = 32U * 48000U;
constexpr auto kSaveError = "No se pudo guardar la toma. Comprueba el acceso y el espacio.";
constexpr auto kReadError = "La toma no está disponible o su archivo WAV está dañado.";

class Staging final
{
  public:
    explicit Staging(fs::path path) : directory(std::move(path)), file(directory / "sound.tmp")
    {
        if (!fs::create_directory(directory))
            throw std::runtime_error(kSaveError);
    }
    ~Staging()
    {
        std::error_code ignored;
        fs::remove(file, ignored);
        fs::remove(directory, ignored);
    }
    Staging(const Staging &) = delete;
    auto operator=(const Staging &) -> Staging & = delete;

    const fs::path directory, file;
};

void put32(char *out, std::uint32_t bits)
{
    for (unsigned i = 0; i < 4; ++i)
        out[i] = static_cast<char>((bits >> (i * 8U)) & 0xffU);
}

auto header(std::uint32_t frames, std::uint32_t rate) -> std::array<char, kHeaderBytes>
{
    // IEEE float, stereo, 32 bits, little endian. Include the frame count in the fact chunk.
    std::array<char, kHeaderBytes> result{};
    std::copy_n("RIFF", 4, result.data());
    put32(result.data() + 4, kHeaderBytes - 8 + frames * kRecordBytes);
    std::copy_n("WAVEfmt ", 8, result.data() + 8);
    put32(result.data() + 16, 16);
    result[20] = 3;
    result[22] = 2;
    put32(result.data() + 24, rate);
    put32(result.data() + 28, rate * kRecordBytes);
    result[32] = kRecordBytes;
    result[34] = 32;
    std::copy_n("fact", 4, result.data() + 36);
    put32(result.data() + 40, 4);
    put32(result.data() + 44, frames);
    std::copy_n("data", 4, result.data() + 48);
    put32(result.data() + 52, frames * kRecordBytes);
    return result;
}

void checkedWrite(std::FILE *out, const char *bytes, std::size_t size)
{
    if (std::fwrite(bytes, 1, size, out) != size)
        throw std::runtime_error(kSaveError);
}

void samples(std::FILE *out, const audio::Track &track, std::stop_token cancel)
{
    static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);
    constexpr std::size_t kChunkFrames = 4096;
    std::array<char, kChunkFrames * kRecordBytes> buffer{};
    for (std::size_t start = 0; start < track.left.size(); start += kChunkFrames)
    {
        if (cancel.stop_requested())
            throw std::runtime_error("Exportación cancelada.");
        const auto count = std::min(kChunkFrames, track.left.size() - start);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto left = track.left[start + i];
            const auto right = track.right[start + i];
            if (!std::isfinite(left) || !std::isfinite(right))
                throw std::runtime_error("La toma contiene muestras de audio no válidas.");
            put32(buffer.data() + i * kRecordBytes, std::bit_cast<std::uint32_t>(left));
            put32(buffer.data() + i * kRecordBytes + 4, std::bit_cast<std::uint32_t>(right));
        }
        checkedWrite(out, buffer.data(), count * kRecordBytes);
    }
}

auto createWav(const fs::path &file) -> std::FILE *
{
#if defined(_WIN32)
    std::FILE *out{};
    const auto opened = _wfopen_s(&out, file.c_str(), L"wbx");
    return opened == 0 ? out : nullptr;
#else
    return std::fopen(file.c_str(), "wbx");
#endif
}

auto syncFile(std::FILE *out) -> bool
{
    if (std::fflush(out) != 0)
        return false;
#if defined(_WIN32)
    return _commit(_fileno(out)) == 0;
#else
    return fsync(fileno(out)) == 0;
#endif
}

void syncDirectory([[maybe_unused]] const fs::path &path)
{
#ifndef _WIN32
    const int descriptor = open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (descriptor < 0)
        throw std::runtime_error(kSaveError);
    const auto synced = fsync(descriptor);
    close(descriptor);
    if (synced != 0)
        throw std::runtime_error(kSaveError);
#endif
}

void writeWav(const fs::path &temporary, const audio::Track &track, std::stop_token cancel = {})
{
    using Output = std::unique_ptr<std::FILE, decltype(&std::fclose)>;
    Output out(createWav(temporary), &std::fclose);
    if (!out)
        throw std::runtime_error(kSaveError);
    const auto bytes = header(static_cast<std::uint32_t>(track.left.size()),
                              static_cast<std::uint32_t>(track.sampleRateHz));
    checkedWrite(out.get(), bytes.data(), bytes.size());
    samples(out.get(), track, cancel);
    if (!syncFile(out.get()) || std::fclose(out.release()) != 0)
        throw std::runtime_error(kSaveError);
}

auto files(const fs::path &folder) -> fs::path
{
    const auto directory = folder / "files";
    if (!fs::is_directory(fs::symlink_status(folder)) ||
        !fs::is_directory(fs::symlink_status(directory)))
        throw std::runtime_error("El almacenamiento de Compases no está disponible.");
    return directory;
}
} // namespace

void exportMix(const fs::path &target, const audio::Track &track, std::stop_token cancel)
{
    if (target.empty() || track.left.empty() || track.left.size() != track.right.size() ||
        (track.sampleRateHz != 44100 && track.sampleRateHz != 48000) ||
        track.left.size() > 4 * kMaxFrames)
        throw std::runtime_error("Revisa la duración y el formato de la mezcla.");
    if (cancel.stop_requested())
        throw std::runtime_error("Exportación cancelada.");
    const auto directory = target.parent_path();
    if (fs::exists(fs::symlink_status(target)))
        throw std::runtime_error("Ese archivo ya existe. Elige otro nombre.");
    const auto space = fs::space(directory);
    if (space.available < kHeaderBytes + track.left.size() * kRecordBytes)
        throw std::runtime_error("Espacio insuficiente para exportar el WAV.");
    auto pending = target;
    pending += ".pending";
    Staging staging(pending);
    writeWav(staging.file, track, cancel);
    if (cancel.stop_requested())
        throw std::runtime_error("Exportación cancelada.");
    fs::create_hard_link(staging.file, target);
    syncDirectory(directory);
}

auto ClipStore::write(const std::string &id, const audio::Track &track) -> fs::path
{
    const auto count = track.left.size();
    if (!validId(id) || count == 0 || count > kMaxFrames || count != track.right.size() ||
        (track.sampleRateHz != 44100 && track.sampleRateHz != 48000))
        throw std::runtime_error("La toma no tiene un identificador o formato válido.");
    try
    {
        const auto directory = files(folder);
        const auto basename = "clip-" + id;
        const auto finished = directory / (basename + ".wav");
        Staging temporary(directory / (basename + ".pending"));
        writeWav(temporary.file, track);
        // Link within one volume publishes complete data without overwriting an existing name.
        fs::create_hard_link(temporary.file, finished);
        syncDirectory(directory);
        return finished;
    }
    catch (const fs::filesystem_error &)
    {
        throw std::runtime_error(kSaveError);
    }
}

auto ClipStore::read(const Clip &clip) -> std::unique_ptr<audio::Track>
{
    if (!validId(clip.id) || clip.frames == 0 || clip.frames > kMaxFrames ||
        (clip.rate != 44100 && clip.rate != 48000))
        throw std::runtime_error(kReadError);
    try
    {
        const auto path = files(folder) / ("clip-" + clip.id + ".wav");
        if (!fs::is_regular_file(fs::symlink_status(path)) ||
            fs::file_size(path) != kHeaderBytes + clip.frames * kRecordBytes)
            throw std::runtime_error(kReadError);
        auto decoded = io::readWav(path, [] { return false; });
        if (!decoded.track || decoded.error != io::ReadError::none ||
            decoded.format != io::TrackFormat::wavFloat || decoded.channels != 2 ||
            decoded.track->sampleRateHz != clip.rate || decoded.track->left.size() != clip.frames)
            throw std::runtime_error(kReadError);
        return std::move(decoded.track);
    }
    catch (const fs::filesystem_error &)
    {
        throw std::runtime_error(kReadError);
    }
}
} // namespace dj::clips
