#include "ui/MidiPanel.h"

#include "app/Text.h"

namespace dj::ui
{
namespace
{
constexpr int kWidth = 540, kHeight = 450;
constexpr int kStandard = 1, kCentred = 2, kPulse = 3;

void updateLabel(juce::Label &label, const juce::String &text)
{
    if (label.getText() != text)
    {
        label.setText(text, juce::dontSendNotification);
        label.setTooltip(text);
        label.setTitle(text);
    }
}

class MonitorWindow final : public juce::DialogWindow
{
  public:
    MonitorWindow(midi::MixtrackInput &input, juce::Component &button)
        : juce::DialogWindow(tr("Controlador MIDI"), style::kDeck, true), source(input),
          owner(&button)
    {
        setUsingNativeTitleBar(true);
        setResizable(false, false);
        auto panel = std::make_unique<MidiPanel>(input);
        setContentOwned(panel.release(), true);
        centreAroundComponent(button.getTopLevelComponent(), getWidth(), getHeight());
    }
    void closeButtonPressed() override
    {
        source.cancel();
        setVisible(false);
        if (owner && owner->isShowing() && !owner->isCurrentlyBlockedByAnotherModalComponent())
        {
            owner->getTopLevelComponent()->toFront(true);
            owner->grabKeyboardFocus();
        }
    }

  private:
    midi::MixtrackInput &source;
    juce::Component::SafePointer<juce::Component> owner;
};
} // namespace

MidiPanel::MidiPanel(midi::MixtrackInput &input)
    : source(input), invert(tr("Invertir")), guide(tr("Configurar Browse y Load")),
      learn(tr("Aprender")), cancel(tr("Cancelar")), assign(tr("Asignar")), load(tr("Abrir mapa…")),
      save(tr("Guardar mapa…"))
{
    setLookAndFeel(&look);
    setTitle(tr("Monitor y asignación MIDI"));
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setOpaque(true);
    setupControls();
    selectGroup();
    guide.onClick = [this]
    {
        feedback.clear();
        source.configureBrowse();
        focusInitialControl();
    };
    learn.onClick = [this] { beginLearning(); };
    cancel.onClick = [this]
    {
        source.cancel();
        focusInitialControl();
    };
    assign.onClick = [this]
    {
        const bool guided = source.guided();
        if (source.confirm())
        {
            selectAction();
            feedback = guided ? tr("Browse y Load activos. Pulsa Guardar mapa para conservarlos.")
                              : tr("Asignación activa. Guarda el mapa para volver a usarla.");
            if (isShowing())
                save.grabKeyboardFocus();
        }
        timerCallback();
    };
    load.onClick = [this] { chooseProfile(false); };
    save.onClick = [this] { chooseProfile(true); };
    setSize(kWidth, kHeight);
    startTimerHz(20);
}

MidiPanel::~MidiPanel()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void MidiPanel::setupControls()
{
    for (auto *label : {&heading, &port, &message, &profile, &destination, &mapping, &preview})
    {
        style::describeLabel(*label, style::font(15), style::kSecondary,
                             juce::Justification::centredLeft);
        label->setMinimumHorizontalScale(1.0F);
        label->setInterceptsMouseClicks(true, false);
        addAndMakeVisible(*label);
    }
    heading.setFont(style::font(20, true));
    heading.setColour(juce::Label::textColourId, style::kText);
    message.setFont(style::numberFont(13));
    message.setColour(juce::Label::textColourId, style::kText);
    preview.setColour(juce::Label::textColourId, style::kFocus);
    updateLabel(heading, tr("Entrada MIDI"));
    destination.setColour(juce::Label::textColourId, style::kText);
    for (auto *field : {&group, &action, &mode})
    {
        field->setColour(juce::ComboBox::backgroundColourId, style::kPanel);
        field->setColour(juce::ComboBox::textColourId, style::kText);
        field->setColour(juce::ComboBox::outlineColourId, style::kRail);
    }
    group.setTitle(tr("Sección de la cabina"));
    action.setTitle(tr("Acción de destino"));
    mode.setTitle(tr("Interpretación del mensaje MIDI"));
    invert.setTitle(tr("Invertir dirección"));
    group.addItemList({tr("General"), tr("Deck A"), tr("Deck B")}, 1);
    group.setSelectedId(1, juce::dontSendNotification);
    group.onChange = [this] { selectGroup(); };
    action.onChange = [this] { selectAction(); };
    for (auto *button : {&guide, &learn, &cancel, &load, &save})
        style::describeButton(*button, button->getButtonText());
    style::describeButton(assign, tr("Confirmar asignación MIDI"), style::kDeckA, style::kWell);
    const std::array<juce::Component *, 10> controls{&guide, &group,  &action, &mode, &invert,
                                                     &learn, &cancel, &assign, &load, &save};
    int order = 1;
    for (auto *item : controls)
    {
        item->setExplicitFocusOrder(order++);
        addAndMakeVisible(*item);
    }
}

void MidiPanel::beginLearning()
{
    feedback.clear();
    if (source.guided())
        source.configureBrowse();
    else
    {
        const auto encoding = mode.getSelectedId() == kCentred ? midi::Encoding::centred
                              : mode.getSelectedId() == kPulse ? midi::Encoding::pulse
                                                               : midi::Encoding::standard;
        source.learn(selected().id, encoding, invert.getToggleState());
    }
    focusInitialControl();
}

void MidiPanel::selectGroup()
{
    action.clear(juce::dontSendNotification);
    int id = 0;
    for (const auto &item : source.actions())
    {
        ++id;
        const int section = item.id.startsWith("a.") ? 2 : item.id.startsWith("b.") ? 3 : 1;
        if (section == group.getSelectedId())
            action.addItem(item.label, id);
    }
    action.setSelectedItemIndex(0, juce::dontSendNotification);
    selectAction();
}

auto MidiPanel::selected() const -> const midi::Action &
{
    return source.actions().at(static_cast<size_t>(action.getSelectedId() - 1));
}

void MidiPanel::selectAction()
{
    feedback.clear();
    const auto &item = selected();
    const auto type = item.type;
    mode.clear(juce::dontSendNotification);
    mode.addItem(type == midi::Control::relative ? tr("Relativo · +1 / −1 = 1 / 127")
                 : type == midi::Control::button ? tr("Botón · nota o CC")
                                                 : tr("Absoluto · CC de 0 a 127"),
                 kStandard);
    if (type == midi::Control::relative)
        mode.addItem(tr("Relativo · +1 / −1 = 65 / 63"), kCentred);
    if (type == midi::Control::button)
        mode.addItem(tr("Un pulso por mensaje CC"), kPulse);
    const auto encoding = item.mapping ? item.mapping->encoding : midi::Encoding::standard;
    mode.setSelectedId(encoding == midi::Encoding::centred ? kCentred
                       : encoding == midi::Encoding::pulse ? kPulse
                                                           : kStandard,
                       juce::dontSendNotification);
    invert.setToggleState(item.mapping && item.mapping->invert, juce::dontSendNotification);
    timerCallback();
}

void MidiPanel::updateGuide()
{
    const bool guided = source.guided();
    if (group.isVisible() == guided)
    {
        for (auto *field : {&group, &action, &mode})
            field->setVisible(!guided);
        mapping.setVisible(!guided);
        invert.setVisible(!guided);
        resized();
    }
    updateLabel(destination, source.instruction());
    learn.setButtonText(guided ? tr("Reiniciar") : tr("Aprender"));
    learn.setTitle(learn.getButtonText());
    assign.setButtonText(guided ? tr("Confirmar mapa") : tr("Asignar"));
    assign.setTitle(assign.getButtonText());
    guide.setEnabled(source.connected() && !source.learning());
    learn.setEnabled(source.connected() && (!source.learning() || guided));
}

void MidiPanel::timerCallback()
{
    updateGuide();
    const bool online = source.connected();
    const bool active = source.learning();
    updateLabel(port, online ? source.port() : tr("Sin conexión · Conecta una Mixtrack Pro FX"));
    updateLabel(profile, tr("Mapa · ") + source.profile());
    const auto activity = source.activity();
    updateLabel(message, activity.isNotEmpty() ? activity : tr("Sin mensajes MIDI"));
    const auto &item = selected();
    updateLabel(mapping, item.mapping ? tr("Asignación · ") + item.mapping->address.text()
                                      : tr("Sin asignar"));
    updateLabel(preview, active                  ? (source.guided() || source.canAssign()
                                                        ? source.preview()
                                                        : tr("Mueve un control. Las acciones MIDI están en pausa."))
                         : feedback.isNotEmpty() ? feedback
                         : !online
                             ? tr("Conecta la controladora para aprender una asignación.")
                             : tr("Elige un destino y pulsa Aprender para cambiar su asignación."));
    group.setEnabled(!active);
    action.setEnabled(!active);
    mode.setEnabled(!active && mode.getNumItems() > 1);
    invert.setEnabled(!active && item.type != midi::Control::button);
    assign.setEnabled(active && source.canAssign());
    cancel.setEnabled(active);
    load.setEnabled(!active);
    save.setEnabled(!active);
}

void MidiPanel::chooseProfile(bool saving)
{
    using Browser = juce::FileBrowserComponent;
    chooser = std::make_unique<juce::FileChooser>(
        saving ? tr("Guardar mapa MIDI") : tr("Abrir mapa MIDI"), juce::File{}, "*.djmap");
    const int flags =
        saving ? Browser::saveMode | Browser::warnAboutOverwriting : Browser::openMode;
    chooser->launchAsync(flags | Browser::canSelectFiles,
                         [safe = juce::Component::SafePointer<MidiPanel>(this),
                          saving](const juce::FileChooser &selection)
                         {
                             const auto file = selection.getResult();
                             if (safe && file != juce::File{})
                                 safe->applyProfile(file, saving);
                         });
}

void MidiPanel::applyProfile(const juce::File &file, bool saving)
{
    if (saving)
        feedback = source.save(file)
                       ? tr("Mapa guardado.")
                       : tr("No se pudo guardar. Usa un archivo .djmap con permiso de escritura.");
    else if (source.load(file))
    {
        selectAction();
        feedback = tr("Mapa cargado.");
    }
    else
        feedback = tr("Mapa inválido o inaccesible. Elige otro archivo .djmap.");
    timerCallback();
}

void MidiPanel::focusInitialControl()
{
    timerCallback();
    if (isShowing())
        (source.learning() ? static_cast<juce::Component &>(cancel)
                           : static_cast<juce::Component &>(group))
            .grabKeyboardFocus();
}

void MidiPanel::resized()
{
    heading.setBounds(24, 15, 212, 28);
    guide.setBounds(246, 8, 276, 42);
    port.setBounds(24, 44, 492, 23);
    message.setBounds(24, 68, 492, 28);
    profile.setBounds(24, 98, 492, 22);
    destination.setBounds(24, 136, 492, 23);
    group.setBounds(24, 164, 128, 34);
    action.setBounds(162, 164, 354, 34);
    mode.setBounds(24, 206, 355, 34);
    invert.setBounds(393, 206, 123, 34);
    mapping.setBounds(24, 248, 492, 22);
    if (source.guided())
        preview.setBounds(24, 161, 492, 150);
    else
        preview.setBounds(24, 270, 492, 44);
    learn.setBounds(24, 320, 156, 38);
    cancel.setBounds(192, 320, 156, 38);
    assign.setBounds(360, 320, 156, 38);
    load.setBounds(24, 389, 240, 38);
    save.setBounds(276, 389, 240, 38);
}

void MidiPanel::paintOverChildren(juce::Graphics &graphics)
{
    if (invert.hasKeyboardFocus(false) && invert.isEnabled())
        style::drawFocus(graphics, invert.getBounds().toFloat());
}

void MidiPanel::paint(juce::Graphics &graphics)
{
    graphics.fillAll(style::kDeck);
    graphics.setColour(style::kRule);
    for (int y : {127, 373})
        graphics.fillRect(24, y, 492, 1);
}
} // namespace dj::ui

void dj::midi::MixtrackInput::showPanel(juce::Component &returnFocus)
{
    if (!panel)
        panel = std::make_unique<ui::MonitorWindow>(*this, returnFocus);
    panel->setVisible(true);
    panel->toFront(true);
    if (auto *content = dynamic_cast<ui::MidiPanel *>(panel->getContentComponent()))
        content->focusInitialControl();
}
