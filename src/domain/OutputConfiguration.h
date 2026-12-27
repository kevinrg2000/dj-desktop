#pragma once

namespace dj::domain
{
struct OutputConfiguration
{
    double sampleRateHz{};
    int blockFrames{};
    int activeOutputChannels{};
};

enum class OutputConfigurationError
{
    none,
    invalidSampleRate,
    invalidBlockSize,
    stereoOutputRequired,
};

[[nodiscard]] auto validateOutputConfiguration(const OutputConfiguration &configuration) noexcept
    -> OutputConfigurationError;
} // namespace dj::domain
