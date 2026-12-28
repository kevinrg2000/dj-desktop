#pragma once

#include "Session.h"
#include "infrastructure/WavReader.h"

namespace dj::app::detail
{
auto restorationMessage(const std::array<int, 2> &states) -> juce::String;
auto retrySummary(int incomplete, int errors) -> juce::String;
auto trackError(io::ReadError error) -> juce::String;
auto trackDetail(const io::DecodeResult &result, bool automaticGain) -> juce::String;
auto sessionView(const audio::StereoOutput &output, const audio::Snapshot &snapshot,
                 const std::array<TrackInfo, 2> &tracks, std::array<bool, 2> replacing,
                 const juce::String &warning) -> ViewState;
} // namespace dj::app::detail
