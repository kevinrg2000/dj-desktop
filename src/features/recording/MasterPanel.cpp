#include "features/recording/MasterPanel.h"

#include "app/MasterStudio.h"
#include "app/Text.h"

#include <algorithm>
#include <system_error>

namespace dj::ui
{
namespace
{
using recording::Stage;
constexpr auto kFrameBytes = recording::MasterRun::kFrameBytes;
constexpr auto kHeaderBytes = recording::MasterRun::kHeaderBytes;

auto preparing(Stage stage) -> bool { return stage == Stage::opening || stage == Stage::starting; }

auto finished(Stage stage) -> bool
{
    return stage == Stage::saved || stage == Stage::interrupted || stage == Stage::fault;
}

auto routeOk(unsigned rate) -> bool { return rate == 44100 || rate == 48000; }

auto filename(const std::filesystem::path &path) -> juce::String
{
#if JUCE_WINDOWS
    return juce::String(path.filename().c_str());
#else
    return juce::String::fromUTF8(path.filename().c_str());
#endif
}

auto expectedFile(const recording::Result &result, std::size_t index) -> juce::String
{
    return "Master-" + juce::String(result.id) + "-" + juce::String(index + 1).paddedLeft('0', 4) +
           ".wav";
}

void show(juce::Label &label, const juce::String &value)
{
    if (label.getText() == value)
        return;
    label.setText(value, juce::dontSendNotification);
    label.setTooltip(value);
}

auto statusTitle(Stage stage, const app::MasterStudio &studio) -> juce::String
{
    if (preparing(stage))
        return tr("Preparando");
    switch (stage)
    {
    case Stage::recording:
        return studio.lowSpace() ? tr("Grabando · Poco espacio") : tr("Grabando");
    case Stage::closing:
        return tr("Finalizando");
    case Stage::saved:
        return tr("Grabación guardada");
    case Stage::interrupted:
        return tr("Grabación interrumpida");
    case Stage::fault:
        return tr("Error de grabación");
    case Stage::cancelled:
        return tr("Inicio cancelado");
    default:
        break;
    }
    if (studio.busy())
        return tr("Revisando destino");
    if (studio.rate() == 0)
        return tr("Sin salida de audio");
    if (!routeOk(studio.rate()))
        return tr("Frecuencia no compatible");
    if (studio.folder() == juce::File{})
        return tr("Elige un destino");
    if (studio.lowSpace())
        return tr("Espacio insuficiente");
    return studio.canStart() ? tr("Todo listo") : tr("Destino no disponible");
}

auto failureHint(const recording::Result &result) -> juce::String
{
    const auto error = result.error;
    if (error == std::errc::no_space_on_device)
        return tr("El disco se llenó. Libera espacio para recuperar el audio confirmado.");
    if (error == std::errc::permission_denied || error == std::errc::operation_not_permitted ||
        error == std::errc::read_only_file_system)
        return tr("La carpeta no permite escribir. Elige otra ubicación.");
    if (error == std::errc::operation_not_supported || error == std::errc::cross_device_link)
        return tr("El volumen no admite guardar las partes. Elige otro disco local.");
    switch (result.reason)
    {
    case audio::MasterState::disconnected:
        return tr("Cambió la salida de audio. Puedes revisar el prefijo confirmado.");
    case audio::MasterState::overflow:
        return tr("La escritura no siguió el ritmo de la mezcla. Revisa lo guardado.");
    case audio::MasterState::discontinuity:
        return tr("Se interrumpió la continuidad del audio. Revisa las partes confirmadas.");
    default:
        return tr("No se pudo escribir el WAV. Revisa el destino y las partes confirmadas.");
    }
}

auto statusHint(const recording::Result &result, const app::MasterStudio &studio) -> juce::String
{
    const auto stage = result.stage;
    if (preparing(stage))
        return tr("Comprobando el destino y esperando al primer bloque.");
    switch (stage)
    {
    case Stage::recording:
        return studio.lowSpace() ? tr("Detén la grabación antes de que se llene el disco.")
                                 : tr("Puedes plegar el panel y seguir mezclando.");
    case Stage::closing:
        return tr("Espera a que termine la escritura antes de retirar el disco.");
    case Stage::saved:
        return tr("Las partes se guardaron. Los decks conservan su estado.");
    case Stage::interrupted:
    case Stage::fault:
        return failureHint(result);
    case Stage::cancelled:
        return tr("Puedes iniciar otra grabación cuando quieras.");
    default:
        if (!routeOk(studio.rate()))
            return tr("Configura una salida estéreo a 44,1 o 48 kHz.");
        if (studio.lowSpace())
            return tr("Libera espacio o elige otra carpeta para grabar.");
        if (studio.folder() == juce::File{})
            return tr("Elige la carpeta donde guardarás los archivos WAV.");
        return studio.canStart() ? tr("La grabación conserva el silencio entre pistas.")
                                 : tr("Revisa la carpeta y el espacio libre.");
    }
}

auto elapsedSeconds(std::uint64_t frames, unsigned rate) -> std::uint64_t
{
    return rate ? frames / rate : 0;
}
} // namespace

MasterPanel::MasterPanel(app::MasterStudio &model) : studio(model)
{
    setComponentID("recording-panel");
    setTitle(tr("Grabación del máster"));
    setOpaque(true);
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setLookAndFeel(&look);
    configureControls();
    configureParts();
    collapse.onClick = [this]
    {
        if (onCollapse)
            onCollapse();
    };
    choose.onClick = [this] { chooseFolder(); };
    recover.onClick = [this] { requestRecovery(); };
    begin.onClick = [this]
    {
        studio.start();
        update();
    };
    stop.onClick = [this]
    {
        studio.stop();
        update();
    };
    reset.onClick = [this]
    {
        studio.reset();
        update();
    };
    update();
}

MasterPanel::~MasterPanel()
{
    parts.setModel(nullptr);
    setLookAndFeel(nullptr);
}

auto MasterPanel::ink(Tone value) -> juce::Colour
{
    switch (value)
    {
    case Tone::active:
        return style::kDanger;
    case Tone::saved:
        return style::kDeckA;
    case Tone::warning:
        return style::kDeckB;
    case Tone::neutral:
        return style::kSecondary;
    }
    return style::kText;
}

auto MasterPanel::clockText(std::uint64_t seconds) -> juce::String
{
    const auto part = [](std::uint64_t n) { return juce::String(n).paddedLeft('0', 2); };
    return part(seconds / 3600) + ":" + part(seconds / 60 % 60) + ":" + part(seconds % 60);
}

auto MasterPanel::storageText(std::uint64_t bytes) -> juce::String
{
    constexpr std::uint64_t kGb = 1000000000;
    constexpr std::uint64_t kMb = 1000000;
    if (bytes >= kGb)
        return juce::String(static_cast<double>(bytes) / kGb, 2).replaceCharacter('.', ',') + " GB";
    if (bytes >= kMb)
        return juce::String(static_cast<double>(bytes) / kMb, 1).replaceCharacter('.', ',') + " MB";
    return juce::String(bytes / 1000) + " kB";
}

void MasterPanel::update()
{
    const auto &result = studio.result();
    refreshControls(result);
    refreshDestination();
    refreshParts(result);
}

void MasterPanel::refreshControls(const recording::Result &result)
{
    const auto stage = result.stage;
    const auto low = studio.lowSpace();
    const auto alert = studio.notice();
    show(state, statusTitle(stage, studio));
    auto detail = statusHint(result, studio);
    if (detail != alert && alert.isNotEmpty())
        detail =
            stage == Stage::fault || stage == Stage::interrupted ? detail + "\n" + alert : alert;
    show(notice, detail);
    show(elapsed, clockText(elapsedSeconds(result.frames, result.rate)));

    const auto tone = low || stage == Stage::fault || stage == Stage::interrupted ? Tone::warning
                      : stage == Stage::recording                                 ? Tone::active
                      : stage == Stage::saved                                     ? Tone::saved
                                                                                  : Tone::neutral;
    if (state.findColour(juce::Label::textColourId) != ink(tone))
        state.setColour(juce::Label::textColourId, ink(tone));
    const auto showBegin = stage == Stage::idle || stage == Stage::cancelled;
    const auto showReset = finished(stage) && !studio.busy();
    recoveryAllowed = !studio.busy() && !studio.recoveries().empty();
    const auto layoutChanged = recover.isVisible() != recoveryAllowed ||
                               reset.isVisible() != showReset || begin.isVisible() != showBegin;
    choose.setEnabled(!studio.busy() && !chooser);
    begin.setEnabled(studio.canStart());
    begin.setVisible(showBegin);
    stop.setVisible(preparing(stage) || stage == Stage::recording);
    const auto stopText = preparing(stage) ? tr("Cancelar inicio") : tr("Detener y guardar");
    if (stop.getButtonText() != stopText)
    {
        stop.setButtonText(stopText);
        stop.setTitle(stopText);
    }
    recover.setVisible(recoveryAllowed);
    reset.setVisible(showReset);
    refreshRecovery();
    if (layoutChanged)
        resized();
}

void MasterPanel::refreshDestination()
{
    const auto folder = studio.folder();
    const auto leaf = folder.getFileName();
    show(folderName, folder == juce::File{} ? tr("Sin carpeta seleccionada")
                     : leaf.isNotEmpty()    ? leaf
                                            : folder.getFullPathName());
    folderName.setTooltip(folder.getFullPathName());
    const auto name = studio.plannedName();
    show(sessionName, name);
    sessionName.setTooltip(name);
    const auto hz = studio.rate();
    show(rate, hz > 0 ? frequencyText(hz) : tr("Sin salida"));
    const auto free = studio.freeBytes();
    show(space, free ? storageText(*free) : tr("—"));
    const auto spaceInk = studio.lowSpace() ? style::kDeckB : style::kText;
    if (space.findColour(juce::Label::textColourId) != spaceInk)
        space.setColour(juce::Label::textColourId, spaceInk);
    if (!free || !routeOk(hz))
        show(remaining, tr("—"));
    else
    {
        const auto seconds = *free / (static_cast<std::uint64_t>(hz) * kFrameBytes);
        show(remaining, seconds < 60 ? tr("Menos de 1 min") : clockText(seconds / 60 * 60));
    }
}

auto MasterPanel::makePart(const juce::String &name, const recording::Result &result,
                           std::uint64_t beginFrame, std::uint64_t count, Tone tone) const
    -> PartRow
{
    const auto label = tone == Tone::saved              ? tr("Guardada")
                       : tone == Tone::warning          ? tr("Incompleta")
                       : result.stage == Stage::closing ? tr("Finalizando")
                                                        : tr("En captura");
    return {name,
            clockText(elapsedSeconds(beginFrame, result.rate)),
            clockText(elapsedSeconds(count, result.rate)),
            storageText(count * kFrameBytes + kHeaderBytes),
            label,
            tone,
            count,
            {}};
}

auto MasterPanel::makeRecovery(const app::RecoveryChoice &choice) const -> PartRow
{
    return {choice.label,
            tr("—"),
            clockText(elapsedSeconds(choice.frames, choice.rate)),
            storageText(choice.frames * kFrameBytes + kHeaderBytes),
            tr("Recuperable"),
            Tone::warning,
            choice.frames,
            choice.journal};
}

void MasterPanel::refreshParts(const recording::Result &result)
{
    std::uint64_t start = 0;
    std::vector<PartRow> ordered;
    if (result.partFrameLimit != 0)
        for (std::size_t index = 0; index < result.publishedCount && start < result.frames; ++index)
        {
            const auto count = std::min(result.partFrameLimit, result.frames - start);
            const auto name = index < result.published.size() ? filename(result.published[index])
                                                              : expectedFile(result, index);
            ordered.push_back(makePart(name, result, start, count, Tone::saved));
            start += count;
        }
    if (start < result.frames)
    {
        const auto active = result.stage == Stage::recording || result.stage == Stage::closing;
        const auto count = result.frames - start;
        const auto name = !active ? tr("Prefijo confirmado")
                          : result.id.empty() || count > result.partFrameLimit
                              ? tr("Bloques pendientes")
                              : expectedFile(result, result.publishedCount);
        ordered.push_back(
            makePart(name, result, start, count, active ? Tone::active : Tone::warning));
    }
    show(partCount,
         juce::String(ordered.size()) + (ordered.size() == 1 ? tr(" parte") : tr(" partes")));
    emptyTimeline.setVisible(ordered.empty());
    for (const auto &item : studio.recoveries())
        ordered.push_back(makeRecovery(item));
    showRows(std::move(ordered));
}

void MasterPanel::showRows(std::vector<PartRow> ordered)
{
    if (rows == ordered)
        return;
    const auto *selected = selectedPart();
    const auto journal = selected ? selected->journal : std::filesystem::path{};
    const auto changedCount = rows.size() != ordered.size();
    rows = std::move(ordered);
    if (changedCount)
        parts.updateContent();
    if (!journal.empty())
    {
        const auto same = std::ranges::find(rows, journal, &PartRow::journal);
        if (same != rows.end())
            parts.selectRow(static_cast<int>(same - rows.begin()));
        else
            parts.deselectAllRows();
    }
    if (recoveryAllowed && journal.empty())
    {
        const auto &id = studio.result().id;
        const auto current = std::ranges::find_if(
            rows,
            [&](const PartRow &row)
            {
                if (row.journal.empty())
                    return false;
                return id.empty() || studio.result().stage == Stage::cancelled
                           ? studio.recoveries().size() == 1
                           : row.journal.filename().string().starts_with(".master-" + id + "-");
            });
        if (current != rows.end())
            parts.selectRow(static_cast<int>(current - rows.begin()));
        else
            parts.deselectAllRows();
    }
    emptyParts.setVisible(rows.empty());
    refreshRecovery();
    parts.repaint();
    repaint(timelineArea);
}
} // namespace dj::ui
