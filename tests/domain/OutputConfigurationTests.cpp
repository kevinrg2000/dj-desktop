#include "domain/OutputConfiguration.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <limits>

namespace dj::domain
{
namespace
{
constexpr OutputConfiguration kReferenceOutput{
    .sampleRateHz = 48000.0,
    .blockFrames = 256,
    .activeOutputChannels = 2,
};
}

TEST_CASE("Valid negotiated output configurations are accepted")
{
    const auto configuration =
        GENERATE(kReferenceOutput,
                 (OutputConfiguration{
                     .sampleRateHz = 44100.0, .blockFrames = 128, .activeOutputChannels = 2}),
                 (OutputConfiguration{
                     .sampleRateHz = 96000.0, .blockFrames = 192, .activeOutputChannels = 4}),
                 (OutputConfiguration{
                     .sampleRateHz = 48000.0, .blockFrames = 1, .activeOutputChannels = 2}));

    CHECK(validateOutputConfiguration(configuration) == OutputConfigurationError::none);
}

TEST_CASE("Non-positive and non-finite sample rates are rejected")
{
    const auto rate = GENERATE(0.0, -1.0, std::numeric_limits<double>::infinity(),
                               -std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN());
    auto configuration = kReferenceOutput;
    configuration.sampleRateHz = rate;

    CHECK(validateOutputConfiguration(configuration) ==
          OutputConfigurationError::invalidSampleRate);
}

TEST_CASE("Non-positive block sizes are rejected")
{
    auto configuration = kReferenceOutput;
    configuration.blockFrames = GENERATE(0, -1);

    CHECK(validateOutputConfiguration(configuration) == OutputConfigurationError::invalidBlockSize);
}

TEST_CASE("Routes with fewer than two active output channels are rejected")
{
    auto configuration = kReferenceOutput;
    configuration.activeOutputChannels = GENERATE(1, 0, -1);

    CHECK(validateOutputConfiguration(configuration) ==
          OutputConfigurationError::stereoOutputRequired);
}

TEST_CASE("Invalid output configuration reports the first failing field")
{
    CHECK(validateOutputConfiguration({}) == OutputConfigurationError::invalidSampleRate);
    auto configuration = OutputConfiguration{.sampleRateHz = kReferenceOutput.sampleRateHz};

    CHECK(validateOutputConfiguration(configuration) == OutputConfigurationError::invalidBlockSize);
}
} // namespace dj::domain
