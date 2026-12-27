#include "features/clips/StudioForms.h"

#include "app/ClipStudio.h"
#include "features/clips/ClipForm.h"
#include "ui/WaveDrawing.h"

namespace dj::ui
{
namespace
{
constexpr std::array kDurations{1, 2, 4, 8, 16};

auto soundSettings(const ClipForm &form, app::SoundSource source) -> app::SoundSource
{
    if (!source.deck)
    {
        source.hit = {static_cast<clips::Drum>(form.choices[1].getSelectedId() - 1),
                      static_cast<int>(form.sliders[0].getValue()),
                      static_cast<int>(form.sliders[1].getValue())};
    }
    return source;
}

void soundFields(ClipForm &form, bool fromDeck)
{
    auto &name = form.edits[0];
    auto &length = form.choices[0];
    name.setComponentID("clips-sound-name");
    name.setInputRestrictions(30);
    name.setText(fromDeck ? tr("Recorte") : tr("Sonido"));
    name.selectAll();
    form.field(name, tr("Nombre"));
    length.setComponentID("clips-sound-steps");
    for (const auto value : kDurations)
        length.addItem(juce::String(value) + (value == 1 ? tr(" paso") : tr(" pasos")), value);
    length.setSelectedId(fromDeck ? 4 : 1, juce::dontSendNotification);
    form.field(length, tr("Duración"));
    if (fromDeck)
        return;

    auto &kind = form.choices[1];
    kind.setComponentID("clips-sound-kind");
    kind.addItem(tr("Bombo"), static_cast<int>(clips::Drum::kick) + 1);
    kind.addItem(tr("Caja"), static_cast<int>(clips::Drum::snare) + 1);
    kind.addItem(tr("Hi-hat"), static_cast<int>(clips::Drum::hat) + 1);
    kind.setSelectedId(1, juce::dontSendNotification);
    form.field(kind, tr("Percusión"));
    constexpr clips::Hit defaults;
    const auto slider = [&form](std::size_t i, const char *id, const char *label, int value)
    {
        auto &control = form.sliders[i];
        control.setComponentID(id);
        control.setRange(0, 100, 1);
        control.setSliderStyle(juce::Slider::LinearHorizontal);
        control.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 24);
        control.setValue(value, juce::dontSendNotification);
        form.field(control, tr(label));
    };
    slider(0, "clips-sound-tone", "Tono", defaults.tone);
    slider(1, "clips-sound-decay", "Caída", defaults.decay);
}

using Safe = juce::Component::SafePointer<juce::Component>;
class SoundReview final : private juce::Timer
{
  public:
    SoundReview(Safe parent, app::ClipStudio &target, app::Session &cab, app::SoundSource input)
        : owner(std::move(parent)), studio(target), session(cab), source(input),
          project(target.project().id), activity(input.deck ? cab.activity(*input.deck) : 0)
    {
    }

    void stop(ClipForm *form = nullptr)
    {
        if (audition && owner && studio.previewing())
            studio.stopPreview();
        audition = nullptr;
        stopTimer();
        if (form)
            form->setSecondaryLabel(tr("Probar en PFL"));
    }

    void listen(ClipForm &form)
    {
        if (audition)
            return stop(&form);
        if (const auto issue = check(); issue.isNotEmpty())
            return form.setError(issue);
        if (!studio.previewAvailable())
            return form.setError(tr("Configura la preescucha en Salida."));
        const auto issue =
            studio.previewSound(form.choices[0].getSelectedId(), soundSettings(form, source));
        form.setError(issue);
        if (issue.isEmpty())
        {
            audition = &form;
            form.setSecondaryLabel(tr("Detener PFL"));
            startTimerHz(style::kTimerHz);
        }
    }

    auto save(ClipForm &form) -> juce::String
    {
        if (!owner)
            return {};
        if (const auto issue = check(); issue.isNotEmpty())
            return issue;
        stop(&form);
        return studio.saveSound(form.edits[0].getText(), form.choices[0].getSelectedId(),
                                soundSettings(form, source));
    }

  private:
    [[nodiscard]] auto check() const -> juce::String
    {
        if (!owner || studio.project().id != project)
            return tr("El proyecto cambió. Vuelve a abrir el formulario.");
        if (source.deck && session.activity(*source.deck) != activity)
            return tr("Cambió el deck. Vuelve a abrir el formulario desde la posición deseada.");
        return {};
    }

    void timerCallback() override
    {
        if (owner && studio.previewing())
            return;
        if (audition && owner && !studio.previewAvailable())
            audition->setError(tr("Configura la preescucha en Salida."));
        stop(audition.getComponent());
    }

    Safe owner;
    app::ClipStudio &studio;
    app::Session &session;
    app::SoundSource source;
    std::string project;
    std::uint64_t activity;
    juce::Component::SafePointer<ClipForm> audition;
};
} // namespace

void showSoundForm(juce::Component &parent, app::ClipStudio &studio, app::Session &session,
                   int source)
{
    if (!studio.ready() || studio.busy() || source < -1 ||
        source >= static_cast<int>(audio::kDeckCount))
        return;

    app::SoundSource sound;
    auto title = tr("Crear sonido");
    auto message = tr("Ajusta el golpe y guárdalo en el banco. Puedes probarlo en los audífonos.");
    if (source >= 0)
    {
        const auto deck = static_cast<audio::Deck>(source);
        const auto info = session.snapshot().decks[static_cast<std::size_t>(deck)];
        sound.deck = deck;
        sound.position = info.positionSeconds;
        sound.generation = session.loadGeneration(deck);
        title = tr("Tomar del deck ") + style::deckLetter(deck);
        message = tr("Desde ") + waveDrawing::secondsText(info.positionSeconds) +
                  tr(" del audio original. Para tomar un recorte, el deck debe estar en pausa.");
    }

    auto form = std::make_unique<ClipForm>(title, message, tr("Añadir al banco"));
    soundFields(*form, sound.deck.has_value());
    auto review = std::make_shared<SoundReview>(Safe{&parent}, studio, session, sound);
    auto *content = form.get();
    form->setSecondaryAction(tr("Probar en PFL"), [review, content] { review->listen(*content); });
    form->accepted = [review, content] { return review->save(*content); };
    openForm(parent, title, std::move(form), [review] { review->stop(); });
}
} // namespace dj::ui
