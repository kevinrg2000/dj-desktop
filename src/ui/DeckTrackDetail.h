#pragma once

#include "app/Session.h"
#include "app/Text.h"
#include "ui/CabinetStyle.h"

#include <algorithm>
#include <cmath>

namespace dj::ui::detail
{
struct EqDetail
{
    juce::String caption, values;
};

inline auto eqDetail(const library::Analysis *analysis) -> EqDetail
{
    if (!analysis || !analysis->eqDb)
        return {tr("EQ sin datos"), {}};
    const auto &cuts = *analysis->eqDb;
    if (!std::ranges::all_of(cuts,
                             [](double db) { return std::isfinite(db) && db >= -2 && db <= 0; }))
        return {tr("EQ sin datos"), {}};
    const auto neutral = std::ranges::all_of(cuts, [](double db) { return db == 0; });
    const auto values = tr("Graves ") + gainText(cuts[0]) + tr(" dB · Medios ") +
                        gainText(cuts[1]) + tr(" dB · Agudos ") + gainText(cuts[2]) + tr(" dB");
    return {neutral ? tr("EQ neutra") : tr("EQ activa"), values};
}

inline auto compactDetail(const library::Analysis *analysis, bool automaticGain) -> juce::String
{
    if (!analysis)
        return {};
    const auto gain =
        automaticGain ? tr("Auto ") + gainText(analysis->gainDb) + tr(" dB") : tr("Manual");
    return tr(" · ") + keyText(analysis->key) + tr(" · ") + gain;
}

inline void showTrackDetail(juce::Label &label, const app::TrackInfo &track, bool adaptive,
                            bool compact)
{
    const auto error = track.error.isNotEmpty();
    auto caption = error                       ? tr("Error de carga. Revisa la unidad.")
                   : track.loading             ? tr("Cargando")
                   : track.detail.isNotEmpty() ? track.detail
                                               : tr("MP3 · M4A · WAV · FLAC");
    auto accessible = error ? track.error : caption;
    if (adaptive && !error)
    {
        const auto *analysis =
            track.source && track.source->analysis ? &*track.source->analysis : nullptr;
        const auto eq = eqDetail(analysis);
        accessible = eq.caption + tr(" · ") + accessible;
        if (eq.values.isNotEmpty())
            accessible += "\n" + eq.values;
        caption = compact ? eq.caption + compactDetail(analysis, track.automaticGain)
                          : eq.caption + tr(" · ") + caption;
    }
    label.setColour(juce::Label::textColourId, error ? style::kDanger : style::kSecondary);
    label.setText(caption, juce::dontSendNotification);
    label.setTooltip(accessible);
    label.setDescription(accessible);
}
} // namespace dj::ui::detail
