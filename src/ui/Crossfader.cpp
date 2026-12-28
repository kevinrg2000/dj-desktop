#include "app/LiveControls.h"
#include "app/Text.h"
#include "ui/MixerView.h"

namespace dj::ui
{
namespace
{
auto labels() -> std::array<juce::String, 3>
{
    return {tr("Lineal"), tr("Potencia constante"), tr("Corte")};
}
} // namespace
void MixerView::Crossfader::mouseDown(const juce::MouseEvent &event)
{
    menuGesture = event.mods.isPopupMenu();
    if (menuGesture)
        return onMenu();
    CabinSlider::mouseDown(event);
}
void MixerView::Crossfader::mouseDrag(const juce::MouseEvent &event)
{
    if (!menuGesture)
        CabinSlider::mouseDrag(event);
}
void MixerView::Crossfader::mouseUp(const juce::MouseEvent &event)
{
    if (!menuGesture)
        CabinSlider::mouseUp(event);
}
void MixerView::Crossfader::mouseDoubleClick(const juce::MouseEvent &event)
{
    if (!menuGesture && !event.mods.isPopupMenu())
        CabinSlider::mouseDoubleClick(event);
}
auto MixerView::Crossfader::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.getModifiers().isShiftDown() && key.isKeyCode(juce::KeyPress::F10Key))
    {
        onMenu();
        return true;
    }
    return CabinSlider::keyPressed(key);
}
void MixerView::describeCurve(audio::CrossfaderCurve selected)
{
    curve = selected;
    const auto name = tr("Crossfader A a B · ") + labels().at(static_cast<std::size_t>(curve)) +
                      tr(" · Mayús + F10 para elegir curva");
    crossfader.setTitle(name);
    auto help = name;
    if (curve != audio::CrossfaderCurve::linear)
        help += tr(". Dos pistas simultáneas pueden subir el nivel del máster.");
    crossfader.setTooltip(help);
    crossfader.setDescription(help);
}
void MixerView::selectCurve()
{
    juce::PopupMenu menu;
    menu.addSectionHeader(tr("Curva del crossfader"));
    const auto options = labels();
    for (std::size_t i = 0; i < options.size(); ++i)
        menu.addItem(static_cast<int>(i + 1), options[i], true,
                     i == static_cast<std::size_t>(curve));
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&crossfader),
                       [safe = SafePointer<MixerView>{this}](int id)
                       {
                           if (!safe || !safe->isVisible())
                               return;
                           if (id >= 1 && id <= 3)
                               safe->live.setCrossfaderCurve(
                                   static_cast<audio::CrossfaderCurve>(id - 1));
                           if (safe->crossfader.isShowing())
                               safe->crossfader.grabKeyboardFocus();
                       });
}
} // namespace dj::ui
