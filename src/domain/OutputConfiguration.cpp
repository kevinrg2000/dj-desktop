#include "domain/OutputConfiguration.h"

#include <cmath>

namespace dj::domain
{
namespace
{
constexpr int kStereoChannelCount = 2;
}

auto validateOutputConfiguration(const OutputConfiguration &configuration) noexcept
    -> OutputConfigurationError
{
    if (!std::isfinite(configuration.sampleRateHz) || configuration.sampleRateHz <= 0.0)
    {
        return OutputConfigurationError::invalidSampleRate;
    }

    if (configuration.blockFrames <= 0)
    {
        return OutputConfigurationError::invalidBlockSize;
    }

    if (configuration.activeOutputChannels < kStereoChannelCount)
    {
        return OutputConfigurationError::stereoOutputRequired;
    }

    return OutputConfigurationError::none;
}
} // namespace dj::domain
