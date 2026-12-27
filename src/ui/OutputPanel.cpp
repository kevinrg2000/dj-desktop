#include "ui/OutputPanel.h"

#include "app/Text.h"

#include <algorithm>
#include <array>
#include <utility>

namespace dj::ui
{
namespace
{
constexpr int kPanelWidth{492};
constexpr int kPanelHeight{584};
constexpr int kInset{24};
constexpr int kRowHeight{42};
constexpr int kLabelWidth{138};
constexpr int kRefreshHz{4};
constexpr int kUnselected{-1}, kCueOff{1}, kCueShared{2}, kCueExternal{3};

auto cueRoute(const juce::String &name, int first) -> juce::String
{
    return channelPair(first) + tr(" · ") + name;
}

[[nodiscard]] auto selectedChannel(const juce::ComboBox &control) -> int
{
    return control.getSelectedId() - 1;
}

template <typename Value>
[[nodiscard]] auto optionValue(const juce::Array<Value> &values, const juce::ComboBox &control)
    -> Value
{
    const auto id = control.getSelectedId();
    if (id == values.size() + 1)
    {
        return Value{};
    }
    return juce::isPositiveAndBelow(id - 1, values.size()) ? values.getUnchecked(id - 1)
                                                           : static_cast<Value>(kUnselected);
}

template <typename Value, typename Format>
void fillOptions(juce::ComboBox &control, const juce::Array<Value> &values, Value preferred,
                 const juce::String &automaticLabel, Format format)
{
    control.clear(juce::dontSendNotification);
    for (int index = 0; index < values.size(); ++index)
        control.addItem(format(values[index]), index + 1);
    const auto automaticId = values.size() + 1;
    control.addItem(automaticLabel, automaticId);
    const auto selectedId = preferred == Value{} ? automaticId : values.indexOf(preferred) + 1;
    control.setSelectedId(selectedId, juce::dontSendNotification);
}

void configureField(juce::Label &label, juce::ComboBox &field, const juce::String &title)
{
    style::describeLabel(label, style::font(14.0F, true), style::kText,
                         juce::Justification::centredLeft);
    label.setText(title, juce::dontSendNotification);
    field.setTitle(title);
    field.setColour(juce::ComboBox::backgroundColourId, style::kPanel);
    field.setColour(juce::ComboBox::textColourId, style::kText);
    field.setColour(juce::ComboBox::outlineColourId, style::kRail);
    field.setTextWhenNothingSelected(tr("Selecciona una opción"));
    field.setTextWhenNoChoicesAvailable(tr("Sin opciones disponibles"));
}

void layoutField(juce::Rectangle<int> row, juce::Label &label, juce::ComboBox &field)
{
    label.setBounds(row.removeFromLeft(kLabelWidth));
    field.setBounds(row.withHeight(34).withCentre(row.getCentre()));
}
} // namespace

OutputPanel::OutputPanel(audio::StereoOutput &stereoOutput)
    : output(stereoOutput), refresh(tr("Actualizar")), disconnect(tr("Desconectar")),
      cancel(tr("Cancelar")), confirm(tr("Aplicar"))
{
    setLookAndFeel(&look);
    setOpaque(true);
    setTitle(tr("Configurar salida estéreo"));
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    const auto left = juce::Justification::centredLeft;
    style::describeLabel(heading, style::font(23.0F, true), style::kText, left);
    style::describeLabel(activeRoute, style::numberFont(13.0F), style::kSecondary, left);
    style::describeLabel(activeCue, style::numberFont(13.0F), style::kSecondary, left);
    style::describeLabel(warning, style::font(14.0F, true), style::kWarningText, left);
    style::describeLabel(help, style::font(13.0F), style::kSecondary, left);
    help.setMinimumHorizontalScale(1.0F);
    style::describeLabel(error, style::font(13.0F, true), style::kDanger, left);
    heading.setText(tr("Salida estéreo"), juce::dontSendNotification);
    configureField(deviceLabel, device, tr("Dispositivo"));
    configureField(channelLabel, channels, tr("Canales del máster"));
    configureField(frequencyLabel, frequencies, tr("Frecuencia"));
    configureField(bufferLabel, buffers, tr("Búfer"));
    configureField(cueLabel, cue, tr("Preescucha"));
    cue.setComponentID("output-cue");
    activeRoute.setComponentID("output-master-route");
    activeCue.setComponentID("output-cue-route");
    warning.setComponentID("output-warning");
    error.setComponentID("output-error");
    style::describeButton(refresh, tr("Actualizar dispositivos"));
    style::describeButton(disconnect, tr("Desconectar salida"));
    style::describeButton(cancel, tr("Cancelar cambios"));
    style::describeButton(confirm, tr("Aplicar salida seleccionada"), style::kDeckA, style::kWell);
    const std::array<juce::Component *, 20> components{
        &heading,  &activeRoute,    &activeCue,   &deviceLabel, &device,  &refresh,  &channelLabel,
        &channels, &frequencyLabel, &frequencies, &bufferLabel, &buffers, &cueLabel, &cue,
        &warning,  &help,           &error,       &disconnect,  &cancel,  &confirm};
    for (auto *component : components)
        addAndMakeVisible(*component);
    const std::array<juce::Component *, 9> tabOrder{
        &device, &refresh, &channels, &frequencies, &buffers, &cue, &disconnect, &cancel, &confirm};
    for (std::size_t i = 0; i < tabOrder.size(); ++i)
        tabOrder[i]->setExplicitFocusOrder(static_cast<int>(i + 1));
    device.onChange = [this]
    {
        applyError.clear();
        disconnectRequested = false;
        refreshOptions(output.selection(), true);
    };
    frequencies.onChange = buffers.onChange = cue.onChange = [this]
    {
        applyError.clear();
        disconnectRequested = false;
        updateActions();
    };
    channels.onChange = [this]
    {
        if (selectedChannel(channels) != 0 && cue.getSelectedId() == kCueShared)
            cue.setSelectedId(kCueOff, juce::dontSendNotification);
        cue.onChange();
    };
    refresh.onClick = [this]
    {
        applyError.clear();
        refreshDevices(selection());
    };
    disconnect.onClick = [this]
    {
        applyError.clear();
        disconnectRequested = !disconnectRequested;
        updateActions();
    };
    cancel.onClick = [this] { closePanel(); };
    confirm.onClick = [this] { apply(); };
    refreshDevices(output.selection());
    setSize(kPanelWidth, kPanelHeight);
    startTimerHz(kRefreshHz);
}

OutputPanel::~OutputPanel()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void OutputPanel::focusInitialControl()
{
    if (isShowing())
    {
        if (device.isEnabled())
            device.grabKeyboardFocus();
        else
            refresh.grabKeyboardFocus();
    }
}

void OutputPanel::paint(juce::Graphics &graphics)
{
    graphics.fillAll(style::kDeck);
    graphics.setColour(style::kRule);
    graphics.fillRect(kInset, 111, getWidth() - 2 * kInset, 1);
    graphics.fillRect(kInset, getHeight() - 70, getWidth() - 2 * kInset, 1);
    graphics.setColour(pauses ? style::kWarningBackground : style::kPanel);
    graphics.fillRoundedRectangle(warning.getBounds().expanded(8, 1).toFloat(), 5.0F);
}

void OutputPanel::resized()
{
    auto area = getLocalBounds().reduced(kInset);
    heading.setBounds(area.removeFromTop(34));
    activeRoute.setBounds(area.removeFromTop(22));
    activeCue.setBounds(area.removeFromTop(24));
    area.removeFromTop(16);
    auto first = area.removeFromTop(kRowHeight);
    refresh.setBounds(first.removeFromRight(102));
    first.removeFromRight(6);
    layoutField(first, deviceLabel, device);
    layoutField(area.removeFromTop(kRowHeight), channelLabel, channels);
    layoutField(area.removeFromTop(kRowHeight), frequencyLabel, frequencies);
    layoutField(area.removeFromTop(kRowHeight), bufferLabel, buffers);
    layoutField(area.removeFromTop(kRowHeight), cueLabel, cue);
    area.removeFromTop(12);
    warning.setBounds(area.removeFromTop(45).reduced(7, 1));
    area.removeFromTop(8);
    help.setBounds(area.removeFromTop(52));
    auto actions = area.removeFromBottom(40);
    disconnect.setBounds(actions.removeFromLeft(112));
    confirm.setBounds(actions.removeFromRight(118));
    actions.removeFromRight(8);
    cancel.setBounds(actions.removeFromRight(90));
    error.setBounds(area.reduced(0, 3));
}

void OutputPanel::timerCallback()
{
    if (!isShowing())
        return;
    if (output.revision() != revision)
        refreshDevices(selection());
    else
        updateActions();
}

void OutputPanel::refreshDevices(const audio::OutputSettings &preferred)
{
    deviceNames = output.devices();
    device.clear(juce::dontSendNotification);
    device.addItemList(deviceNames, 1);
    device.setSelectedId(deviceNames.indexOf(preferred.name) + 1, juce::dontSendNotification);
    device.setEnabled(!deviceNames.isEmpty());
    revision = output.revision();
    refreshOptions(preferred);
}

void OutputPanel::refreshOptions(const audio::OutputSettings &preferred, bool manualDeviceChoice)
{
    const auto name = device.getSelectedId() == 0 ? juce::String{} : device.getText();
    const auto firstChannel = preferred.firstChannel;
    auto updated = name.isEmpty() ? audio::OutputCapabilities{} : output.capabilities(name);
    const auto sameDevice = name.isNotEmpty() && name == preferred.name;
    const auto proposeDefaults = manualDeviceChoice && name.isNotEmpty() && !sameDevice;
    const auto validPair = sameDevice && firstChannel >= 0 && firstChannel % 2 == 0 &&
                           firstChannel < updated.channels.size() - 1;
    const auto pairRenamed =
        !manualDeviceChoice && validPair && name == optionsDevice &&
        firstChannel < options.channels.size() - 1 &&
        (options.channels[firstChannel] != updated.channels[firstChannel] ||
         options.channels[firstChannel + 1] != updated.channels[firstChannel + 1]);
    optionsDevice = name;
    options = std::move(updated);
    channels.clear(juce::dontSendNotification);
    for (int first = 0; first + 1 < options.channels.size(); first += 2)
    {
        const auto names = options.channels[first] + " / " + options.channels[first + 1];
        const bool numeric = options.channels[first] == juce::String(first + 1) &&
                             options.channels[first + 1] == juce::String(first + 2);
        channels.addItem(numeric ? channelPair(first) : channelPair(first) + tr(" · ") + names,
                         first + 1);
    }
    const auto onlyPair = proposeDefaults && channels.getNumItems() == 1;
    channels.setSelectedId(validPair && !pairRenamed ? firstChannel + 1
                           : onlyPair                ? 1
                                                     : 0,
                           juce::dontSendNotification);
    const auto hasPairs = channels.getNumItems() > 0;
    const auto selectedRate = sameDevice ? preferred.rate : proposeDefaults ? 0.0 : kUnselected;
    const auto selectedFrames = sameDevice ? preferred.frames : proposeDefaults ? 0 : kUnselected;
    fillOptions(frequencies, options.rates, selectedRate, tr("Automática"), frequencyText);
    fillOptions(buffers, options.buffers, selectedFrames, tr("Automático"),
                [](int frames) { return juce::String{frames} + tr(" muestras"); });
    refreshMonitor(sameDevice ? preferred : audio::OutputSettings{},
                   !manualDeviceChoice && cue.getNumItems() > 0 && cue.getSelectedId() == 0);
    channels.setEnabled(hasPairs);
    frequencies.setEnabled(hasPairs);
    buffers.setEnabled(hasPairs);
    updateActions();
}

void OutputPanel::refreshMonitor(const audio::OutputSettings &preferred, bool keepUnselected)
{
    cue.clear(juce::dontSendNotification);
    cue.addItem(tr("Desactivada"), kCueOff);
    cue.addItem(tr("Misma interfaz · Canales 3–4"), kCueShared);
    const auto previous = std::exchange(headphonePairs, {});
    for (int i = 0; i < deviceNames.size(); ++i)
    {
        const auto &name = deviceNames[i];
        if (name.isEmpty() || name == optionsDevice || deviceNames.indexOf(name) != i ||
            deviceNames.indexOf(name, false, i + 1) >= 0)
            continue;
        const auto names = output.capabilities(name).channels;
        for (int first = 0; first + 1 < names.size(); first += 2)
        {
            cue.addItem(cueRoute(name, first),
                        kCueExternal + static_cast<int>(headphonePairs.size()));
            headphonePairs.push_back({name, names[first], names[first + 1], first});
        }
    }
    const auto shared = selectedChannel(channels) == 0 && options.channels.size() >= 4;
    int id = 0;
    if (!keepUnselected && preferred.headphones.isNotEmpty())
    {
        const auto matches = [&preferred](const CuePair &pair)
        {
            return pair.name == preferred.headphones &&
                   pair.first == preferred.headphoneFirstChannel;
        };
        const auto old = std::ranges::find_if(previous, matches);
        const auto current = std::ranges::find_if(headphonePairs, matches);
        if (current != headphonePairs.end() && (old == previous.end() || *old == *current))
            id = kCueExternal + static_cast<int>(current - headphonePairs.begin());
    }
    else if (!keepUnselected)
        id = preferred.monitor ? (shared ? kCueShared : 0) : kCueOff;
    cue.setSelectedId(id, juce::dontSendNotification);
}

void OutputPanel::updateRoutes(const audio::OutputSettings &active)
{
    const auto main = active.name.isEmpty() ? tr("Sin salida activa")
                                            : tr("Máster · ") + active.name + tr(" · ") +
                                                  channelPair(active.firstChannel) + tr(" · ") +
                                                  frequencyText(active.rate) + tr(" · ") +
                                                  juce::String{active.frames} + tr(" muestras");
    const auto headphones = active.monitor ? active.name + tr(" · Canales 3–4")
                            : active.headphones.isNotEmpty()
                                ? cueRoute(active.headphones, active.headphoneFirstChannel)
                                : tr("Desactivada");
    activeRoute.setText(main, juce::dontSendNotification);
    activeRoute.setTooltip(main);
    activeCue.setText(tr("Preescucha · ") + headphones, juce::dontSendNotification);
    activeCue.setTooltip(activeCue.getText());
    activeCue.setTitle(activeCue.getText());
}

void OutputPanel::updateActions()
{
    cue.setItemEnabled(kCueShared, selectedChannel(channels) == 0 && options.channels.size() >= 4);
    const auto active = output.settings();
    const auto candidate = selection();
    const auto connected = active.name.isNotEmpty();
    disconnectRequested = connected && disconnectRequested;
    const auto valid = candidate.name.isNotEmpty() && candidate.rate >= 0.0 &&
                       candidate.frames >= 0 && candidate.firstChannel >= 0 &&
                       cue.isItemEnabled(cue.getSelectedId());
    updateRoutes(active);
    const auto cueDetail = cue.getSelectedId() == 0 ? tr("Elige una ruta de preescucha disponible")
                                                    : tr("Preescucha · ") + cue.getText();
    cue.setTooltip(cueDetail);
    cue.setDescription(cueDetail);
    confirm.setButtonText(connected ? tr("Aplicar") : tr("Conectar"));
    confirm.setTitle(disconnectRequested ? tr("Aplicar desconexión de salida")
                     : connected         ? tr("Aplicar salida seleccionada")
                                         : tr("Conectar salida seleccionada"));
    const auto selected = output.selection();
    const auto confirmWithoutCue = connected && !active.hasMonitor() && output.error().isNotEmpty();
    confirm.setEnabled(disconnectRequested ||
                       (valid && (candidate != selected || confirmWithoutCue)));
    disconnect.setButtonText(disconnectRequested ? tr("Mantener") : tr("Desconectar"));
    disconnect.setTitle(disconnectRequested ? tr("Mantener la salida activa")
                                            : tr("Preparar desconexión de salida"));
    disconnect.setEnabled(connected);
    const auto nextPauses =
        connected && confirm.isEnabled() &&
        (disconnectRequested || (!candidate.sameMaster(selected) && !candidate.sameMaster(active)));
    if (pauses != nextPauses)
    {
        pauses = nextPauses;
        repaint();
    }
    warning.setColour(juce::Label::textColourId, pauses ? style::kWarningText : style::kSecondary);
    warning.setText(
        disconnectRequested ? tr("Pulsa Aplicar para desconectar la salida y pausar ambos decks.")
        : pauses ? tr("Aplicar pausará ambos decks. Vuelve a iniciarlos cuando estés listo.")
        : connected && confirm.isEnabled()
            ? tr("Solo cambia la preescucha. El máster mantiene su estado.")
        : connected ? tr("Selecciona una salida o cambia sus ajustes para aplicar otra ruta.")
                    : tr("Elige un dispositivo y pulsa Conectar. Los decks seguirán en pausa."),
        juce::dontSendNotification);
    help.setText(candidate.monitor ? tr("Conecta los audífonos a la interfaz y usa PFL A o PFL B.")
                 : candidate.headphones.isNotEmpty()
                     ? tr("Solo la preescucha irá al dispositivo de audífonos. Usa PFL A o PFL B.")
                     : tr("Selecciona una ruta de preescucha para usar PFL A o PFL B."),
                 juce::dontSendNotification);
    auto detail = applyError;
    if (detail.isEmpty() && !disconnectRequested)
    {
        if (device.getNumItems() == 0)
            detail = tr("Conecta una salida estéreo y pulsa Actualizar.");
        else if (candidate.name.isEmpty())
            detail = connected ? tr("Selecciona un dispositivo de salida.") : juce::String{};
        else if (options.channels.size() < 2)
            detail = tr("Este dispositivo no ofrece una ruta estéreo válida.");
        else if (cue.getSelectedId() == 0)
            detail = tr("La ruta de preescucha ya no está disponible. Elige otra opción.");
        else if (!valid)
            detail = tr("Selecciona el par estéreo, la frecuencia y el búfer.");
    }
    error.setText(detail.isEmpty() ? output.error() : detail, juce::dontSendNotification);
}

auto OutputPanel::selection() const -> audio::OutputSettings
{
    const auto name = device.getSelectedId() != 0 ? device.getText() : juce::String{};
    if (name != optionsDevice)
    {
        return {name, kUnselected, kUnselected, kUnselected};
    }
    const auto id = cue.getSelectedId();
    const auto index = id - kCueExternal;
    const auto *external = juce::isPositiveAndBelow(index, static_cast<int>(headphonePairs.size()))
                               ? &headphonePairs[static_cast<std::size_t>(index)]
                               : nullptr;
    return {name,
            optionValue(options.rates, frequencies),
            optionValue(options.buffers, buffers),
            selectedChannel(channels),
            id == kCueShared,
            external ? external->name : juce::String{},
            external ? external->first : 0};
}

void OutputPanel::apply()
{
    if (disconnectRequested)
    {
        disconnectRequested = false;
        if (output.settings().name.isNotEmpty())
        {
            output.close();
            complete({});
        }
        else
            refreshDevices(selection());
        return;
    }
    const auto candidate = selection();
    if (!confirm.isEnabled())
        return;
    refreshDevices(candidate);
    if (!confirm.isEnabled() || candidate != selection())
        return;
    applyError = output.open(candidate);
    if (applyError.isEmpty() && output.settings().name.isNotEmpty())
    {
        complete(candidate);
        return;
    }
    refreshDevices(candidate);
}

void OutputPanel::complete(const audio::OutputSettings &choice)
{
    if (onApplied)
        applyError = onApplied(choice);
    if (applyError.isEmpty())
        closePanel();
    else
        refreshDevices(output.selection());
}

void OutputPanel::closePanel()
{
    if (auto *dialog = findParentComponentOfClass<juce::DialogWindow>())
        dialog->exitModalState(0);
}
} // namespace dj::ui
