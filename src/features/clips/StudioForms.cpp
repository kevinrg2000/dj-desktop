#include "features/clips/StudioForms.h"

#include "app/ClipStudio.h"
#include "features/clips/ClipForm.h"

namespace dj::ui
{
auto studioRangeDuration(clips::BarRange range, int bpm100) -> juce::String
{
    constexpr auto kDisplayRate = 48000;
    const auto begin = clips::framesAt((range.first - 1) * clips::kBar, kDisplayRate, bpm100);
    const auto end = clips::framesAt(range.last * clips::kBar, kDisplayRate, bpm100);
    const auto seconds = static_cast<double>(end - begin) / kDisplayRate;
    const auto count = range.last - range.first + 1;
    return juce::String(count) + (count == 1 ? tr(" compás · ") : tr(" compases · ")) +
           juce::String(seconds, 2).replaceCharacter('.', ',') + tr(" s · ") +
           juce::String(static_cast<double>(bpm100) / 100.0, 2).replaceCharacter('.', ',') +
           tr(" BPM");
}

void populateStudioRange(juce::ComboBox &first, juce::ComboBox &last, int bars,
                         clips::BarRange defaults)
{
    first.setComponentID("clips-send-first");
    last.setComponentID("clips-send-last");
    for (int bar = 1; bar <= bars; ++bar)
        for (auto *choice : {&first, &last})
            choice->addItem(juce::String(bar), bar);
    first.setSelectedId(defaults.first, juce::dontSendNotification);
    last.setSelectedId(defaults.last, juce::dontSendNotification);
}
namespace
{
using Safe = juce::Component::SafePointer<juce::Component>;
enum class Output
{
    a,
    b,
    unused,
    wav
};

auto titleFor(Output output) -> juce::String
{
    if (output == Output::wav)
        return tr("Exportar WAV");
    return tr("Enviar mezcla al deck ") + style::deckLetter(static_cast<audio::Deck>(output));
}

auto actionFor(Output output) -> juce::String
{
    if (output == Output::wav)
        return tr("Elegir archivo…");
    return tr("Cargar en pausa");
}

auto detailFor(Output output) -> juce::String
{
    if (output == Output::wav)
        return tr("WAV estéreo de 32 bits flotantes. Se creará un archivo nuevo.");
    return tr("Se conservan los huecos. El deck quedará en pausa desde el inicio.");
}

auto selectedBars(const ClipForm &form) -> clips::BarRange
{
    return {form.choices[0].getSelectedId(), form.choices[1].getSelectedId()};
}

struct OutputReview
{
    Safe owner;
    app::ClipStudio &studio;
    app::Session &session;
    Output output;
    bool sequence;
    std::uint64_t revision, generation{}, activity{};
    std::unique_ptr<juce::FileChooser> picker{};

    [[nodiscard]] auto deck() const -> audio::Deck { return static_cast<audio::Deck>(output); }

    [[nodiscard]] auto available() const -> juce::String
    {
        if (output == Output::wav)
            return {};
        if (!session.canRestore(deck()))
            return tr("El deck está ocupado. Vacíalo en la cabina antes de enviar.");
        if (session.loadGeneration(deck()) != generation || session.activity(deck()) != activity)
            return tr("El destino cambió. Cierra y vuelve a revisar el deck.");
        return {};
    }

    [[nodiscard]] auto issue(clips::BarRange range) const -> juce::String
    {
        if (!owner)
            return tr("El editor de Compases se cerró.");
        if (studio.busy() || studio.version() != revision)
            return tr("El montaje cambió. Vuelve a revisar el tramo.");
        if (range.first < 1 || range.last < range.first || range.last > studio.outputBars(sequence))
            return tr("El último compás debe ser igual o posterior al primero.");
        if (!studio.outputRange(sequence, range.first, range.last))
            return tr("El tramo está vacío o silenciado. Elige compases con algún clip audible.");
        if (!studio.outputReady(sequence, range.first, range.last))
            return tr("Falta una toma de ese tramo. Revisa los clips guardados.");
        return available();
    }

    void refresh(ClipForm &form) const
    {
        const auto range = selectedBars(form);
        const auto reason = issue(range);
        form.setConfirmEnabled(reason.isEmpty() && !picker);
        if (reason.isNotEmpty())
            return form.setMessage(reason);
        form.setMessage(studioRangeDuration(range, studio.project().bpm100) + "\n" +
                        detailFor(output));
    }

    auto accept(clips::BarRange range) -> juce::String
    {
        if (const auto reason = issue(range); reason.isNotEmpty())
            return reason;
        studio.send(deck(), range.first, range.last, sequence);
        return {};
    }

    void exportTo(ClipForm &form, juce::File file, clips::BarRange range)
    {
        picker.reset();
        refresh(form);
        if (file == juce::File{})
            return;
        if (const auto reason = issue(range); reason.isNotEmpty())
            return form.setError(reason);
        if (!file.hasFileExtension("wav"))
            file = juce::File(file.getFullPathName() + ".wav");
        if (file.exists())
            return form.setError(tr("Ese nombre ya existe. Elige un archivo nuevo."));
#if JUCE_WINDOWS
        const std::filesystem::path path(file.getFullPathName().toWideCharPointer());
#else
        const std::filesystem::path path(file.getFullPathName().toRawUTF8());
#endif
        studio.exportWav(path, range.first, range.last, sequence);
        form.dismiss();
    }
};

void chooseWav(ClipForm &form, const std::shared_ptr<OutputReview> &review)
{
    const auto range = selectedBars(form);
    if (review->picker)
        return;
    if (const auto reason = review->issue(range); reason.isNotEmpty())
        return form.setError(reason);

    review->picker = std::make_unique<juce::FileChooser>(tr("Guardar montaje como WAV"),
                                                         juce::File{}, "*.wav", true, false, &form);
    form.setConfirmEnabled(false);
    const juce::Component::SafePointer<ClipForm> safe{&form};
    const std::weak_ptr<OutputReview> state{review};
    review->picker->launchAsync(juce::FileBrowserComponent::saveMode |
                                    juce::FileBrowserComponent::canSelectFiles,
                                [safe, state, range](const juce::FileChooser &chooser)
                                {
                                    juce::MessageManager::callAsync(
                                        [safe, state, range, file = chooser.getResult()]
                                        {
                                            if (const auto locked = state.lock(); safe && locked)
                                                locked->exportTo(*safe, file, range);
                                        });
                                });
}

void rangeFields(ClipForm &form, int bars, clips::BarRange defaults)
{
    auto &first = form.choices[0];
    auto &last = form.choices[1];
    populateStudioRange(first, last, bars, defaults);
    form.field(first, tr("Primer compás"));
    form.field(last, tr("Último compás"));
}
} // namespace

void showOutputForm(juce::Component &parent, app::ClipStudio &studio, app::Session &session,
                    int target, bool sequence)
{
    if (!studio.ready() || studio.busy() || target < 0 ||
        target == static_cast<int>(Output::unused) || target > static_cast<int>(Output::wav))
        return;
    const auto bars = studio.outputBars(sequence);
    if (bars < 1)
        return;

    const auto output = static_cast<Output>(target);
    const auto title = titleFor(output);
    auto form = std::make_unique<ClipForm>(title, "", actionFor(output));
    auto *content = form.get();
    const auto review = std::make_shared<OutputReview>(
        OutputReview{Safe{&parent}, studio, session, output, sequence, studio.version()});
    if (target < static_cast<int>(audio::kDeckCount))
    {
        review->generation = session.loadGeneration(review->deck());
        review->activity = session.activity(review->deck());
    }
    const auto initial = studio.outputRange(sequence).value_or(clips::BarRange{1, bars});
    rangeFields(*form, bars, initial);
    const auto refresh = [review, content] { review->refresh(*content); };
    form->choices[0].onChange = form->choices[1].onChange = refresh;
    if (output == Output::wav)
        form->confirmAction = [review, content] { chooseWav(*content, review); };
    else
        form->accepted = [review, content] { return review->accept(selectedBars(*content)); };
    refresh();
    openForm(parent, title, std::move(form));
}
void showPreviewRangeForm(juce::Component &parent, app::ClipStudio &studio, bool sequence,
                          std::optional<clips::BarRange> requested,
                          std::function<juce::String(std::optional<clips::BarRange>)> accepted)
{
    const auto natural = studio.outputRange(sequence);
    if (!natural)
        return;
    const auto title = tr("Rango de escucha");
    auto form = std::make_unique<ClipForm>(title, juce::String{}, tr("Guardar rango"));
    auto *content = form.get();
    rangeFields(*content, studio.outputBars(sequence), requested.value_or(*natural));
    const auto revision = studio.version();
    const auto validate = [&, safe = Safe{&parent}, revision, sequence](clips::BarRange range)
    {
        if (!safe || studio.busy() || studio.version() != revision)
            return tr("El montaje cambió. Vuelve a revisar el rango.");
        if (range.first > range.last)
            return tr("El último compás debe ser igual o posterior al primero.");
        if (!studio.outputReady(sequence, range.first, range.last))
            return tr("El tramo está vacío o falta una toma audible.");
        return juce::String{};
    };
    const auto refresh = [content, validate, bpm = studio.project().bpm100]
    {
        const auto range = selectedBars(*content);
        const auto issue = validate(range);
        content->setConfirmEnabled(issue.isEmpty());
        content->setMessage(issue.isEmpty() ? studioRangeDuration(range, bpm) : issue);
    };
    content->choices[0].onChange = content->choices[1].onChange = refresh;
    content->accepted = [content, accepted, validate]
    {
        const auto range = selectedBars(*content);
        const auto issue = validate(range);
        return issue.isEmpty() ? accepted(range) : issue;
    };
    content->setSecondaryAction(tr("Compases usados"),
                                [content, accepted, validate, natural]
                                {
                                    auto issue = validate(*natural);
                                    if (issue.isEmpty())
                                        issue = accepted(std::nullopt);
                                    if (issue.isEmpty())
                                        content->dismiss();
                                    else
                                        content->setError(issue);
                                });
    refresh();
    openForm(parent, title, std::move(form));
}
} // namespace dj::ui
