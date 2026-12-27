#pragma once

#include "app/Session.h"
#include "app/SessionText.h"
#include "app/Text.h"
#include "infrastructure/DeckLoader.h"

#include <utility>

namespace dj::app::detail
{
// The current track stays public until audio acknowledges the replacement.
class PlayingReplacement
{
  public:
    struct Origin
    {
        std::uint64_t generation{}, activity{}, epoch{};
        auto operator==(const Origin &) const -> bool = default;
    };

    [[nodiscard]] auto active() const -> bool { return request.has_value(); }
    [[nodiscard]] auto preparing() const -> bool { return request && !request->submitted; }
    [[nodiscard]] auto receipt() const -> ReplacementReceipt { return outcome; }
    [[nodiscard]] auto matches(Origin origin) const -> bool
    {
        return request && request->origin == origin;
    }

    void begin(TrackInfo next, Origin origin) { request.emplace(std::move(next), origin); }

    void cancel(io::DeckLoader &loader)
    {
        if (!preparing())
            return;
        loader.cancel();
        resolve(tr("Reemplazo cancelado. Vuelve a pulsar Load dos veces."));
    }

    void submit(audio::Engine &engine, audio::Deck id, io::DecodeResult decoded)
    {
        if (!decoded.track)
        {
            auto error = trackError(decoded.error);
            return resolve(error.isNotEmpty() ? error : tr("No se pudo leer la pista."));
        }

        auto &next = request->next;
        next.detail = trackDetail(decoded, next.automaticGain);
        next.channels = decoded.channels;
        next.sampleRate = decoded.track->sampleRateHz;
        next.frames = decoded.track->left.size();
        next.waveform = std::move(decoded.waveform);
        next.source = std::move(decoded.source);
        if (!engine.load(id, std::move(decoded.track), {next.generation, {}, true}))
            return resolve(tr("El deck cambió antes de confirmar el reemplazo."));
        request->submitted = true;
    }

    auto confirm(const audio::DeckSnapshot &deck, TrackInfo &current) -> bool
    {
        if (!request || !request->submitted || deck.commandPending)
            return false;
        if (deck.loadGeneration != request->next.generation)
        {
            resolve(tr("No se confirmó el reemplazo. Revisa el deck."));
            return false;
        }
        outcome = {request->next.generation, {}};
        current = std::move(request->next);
        request.reset();
        return true;
    }

  private:
    void resolve(juce::String error)
    {
        outcome = {request->next.generation, std::move(error)};
        request.reset();
    }

    struct Request
    {
        TrackInfo next;
        Origin origin;
        bool submitted{};
    };
    std::optional<Request> request;
    ReplacementReceipt outcome;
};
} // namespace dj::app::detail
