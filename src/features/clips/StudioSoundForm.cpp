#include "features/clips/StudioForms.h"

#include "app/ClipStudio.h"
#include "features/clips/ClipForm.h"
#include "ui/WaveDrawing.h"

namespace dj::ui
{
namespace
{
constexpr std::array kDurations{1, 2, 4, 8, 16};
constexpr int kCustom = clips::kEnd + 1;

auto stepsFor(const ClipForm &form) -> int
{
    const auto value = form.choices[0].getSelectedId();
    if (value != kCustom)
        return value;
    const auto input = form.edits[1].getText().trim();
    if (input.isEmpty() || input.length() > 3 || !input.containsOnly("0123456789"))
        return 0;
    const auto steps = input.getIntValue();
    return clips::validSteps(steps, true) ? steps : 0;
}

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
    if (fromDeck)
    {
        length.addItem(tr("32 pasos · 2 compases"), 32);
        length.addItem(tr("64 pasos · 4 compases"), 64);
        length.addItem(tr("Otra cantidad…"), kCustom);
    }
    length.setSelectedId(fromDeck ? 4 : 1, juce::dontSendNotification);
    form.field(length, tr("Duración"));
    if (fromDeck)
    {
        auto &input = form.edits[1];
        input.setComponentID("clips-custom-steps");
        input.setText("4", false);
        form.field(input, tr("Pasos · 1 a 128"));
        form.setFieldVisible(input, false);
        return;
    }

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

    void refresh(ClipForm &form)
    {
        stop(&form);
        if (!owner || !source.deck)
            return;
        const auto &p = studio.project();
        const auto steps = stepsFor(form);
        const auto length = session.sliceLength(*source.deck, steps, p.bpm100);
        auto message = tr("Desde ") + waveDrawing::secondsText(source.position) +
                       tr(" del original · Deck en pausa");
        if (steps && length.seconds > 0)
            message += "\n" + juce::String(steps) +
                       (steps == 1 ? tr(" paso · ") : tr(" pasos · ")) +
                       juce::String(length.seconds, 2).replaceCharacter('.', ',') + tr(" s a ") +
                       juce::String(p.bpm100 / 100., 2).replaceCharacter('.', ',') + " BPM";
        if (steps > p.bars * clips::kBar)
            message += tr("\nPara colocarlo, amplía el patrón a ") +
                       juce::String((steps + clips::kBar - 1) / clips::kBar) + tr(" compases.");
        form.setMessage(message);
        const auto issue = validation(form);
        form.setError(issue);
        form.setConfirmEnabled(issue.isEmpty());
        form.setSecondaryEnabled(issue.isEmpty());
    }

    void listen(ClipForm &form)
    {
        if (audition)
            return stop(&form);
        if (const auto issue = validation(form); issue.isNotEmpty())
            return form.setError(issue);
        if (!studio.previewAvailable())
            return form.setError(tr("Configura la preescucha en Salida."));
        const auto issue = studio.previewSound(stepsFor(form), soundSettings(form, source));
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
        if (const auto issue = validation(form); issue.isNotEmpty())
            return issue;
        stop(&form);
        return studio.saveSound(form.edits[0].getText(), stepsFor(form),
                                soundSettings(form, source));
    }

  private:
    [[nodiscard]] auto validation(const ClipForm &form) const -> juce::String
    {
        if (!owner || studio.project().id != project)
            return tr("El proyecto cambió. Vuelve a abrir el formulario.");
        if (source.deck && session.activity(*source.deck) != activity)
            return tr("Cambió el deck. Vuelve a abrir el formulario desde la posición deseada.");
        if (source.deck)
        {
            const auto steps = stepsFor(form);
            if (!steps)
                return tr("Escribe un número entero de 1 a 128.");
            const auto length = session.sliceLength(*source.deck, steps, studio.project().bpm100);
            if (length.seconds == 0)
                return tr("Usa una pista a 44,1 o 48 kHz.");
            if (!length.fits)
                return tr("No queda audio suficiente. Elige menos pasos o retrocede el deck.");
        }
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
    if (sound.deck)
    {
        auto &custom = content->edits[1];
        custom.onTextChange = [review, content] { review->refresh(*content); };
        custom.onReturnKey = [content] { content->submit(); };
        custom.onEscapeKey = [content] { content->dismiss(); };
        form->choices[0].onChange = [content, review]
        {
            auto &input = content->edits[1];
            const auto id = content->choices[0].getSelectedId();
            content->setFieldVisible(input, id == kCustom);
            if (id == kCustom)
            {
                if (input.isShowing())
                    input.grabKeyboardFocus();
                input.selectAll();
            }
            else
                input.setText(juce::String(id), false);
            review->refresh(*content);
        };
        review->refresh(*content);
    }
    openForm(parent, title, std::move(form), [review] { review->stop(); });
}
} // namespace dj::ui
