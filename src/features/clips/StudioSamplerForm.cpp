#include "features/clips/StudioForms.h"

#include "app/ClipStudio.h"
#include "app/PadShelf.h"
#include "features/clips/ClipForm.h"
#include "features/clips/ClipTimeline.h"
#include "features/library/BrowserDialog.h"

namespace dj::ui
{
namespace
{
class PadButtons final : public juce::Component
{
  public:
    PadButtons()
    {
        setFocusContainerType(FocusContainerType::focusContainer);
        for (std::size_t i = 0; i < decks.size(); ++i)
        {
            auto &button = decks[i];
            button.setComponentID(i ? "clips-sampler-deck-b" : "clips-sampler-deck-a");
            button.setExplicitFocusOrder(static_cast<int>(i + 1));
            addAndMakeVisible(button);
        }
        for (std::size_t i = 0; i < pads.size(); ++i)
        {
            auto &button = pads[i];
            button.setComponentID("clips-sampler-pad-" + juce::String(static_cast<int>(i + 1)));
            button.setExplicitFocusOrder(static_cast<int>(i + 3));
            addAndMakeVisible(button);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto deckRow = area.removeFromTop(30);
        decks[0].setBounds(deckRow.removeFromLeft(70).withTrimmedRight(4));
        decks[1].setBounds(deckRow.removeFromLeft(70));
        area.removeFromTop(4);
        for (int row = 0; row < 2; ++row)
        {
            auto line = area.removeFromTop(area.getHeight() / (2 - row));
            for (int col = 0; col < 4; ++col)
                pads[static_cast<std::size_t>(row * 4 + col)].setBounds(
                    line.removeFromLeft(line.getWidth() / (4 - col)).reduced(2));
        }
    }

    auto keyPressed(const juce::KeyPress &key) -> bool override
    {
        const auto delta = key.isKeyCode(juce::KeyPress::leftKey)    ? -1
                           : key.isKeyCode(juce::KeyPress::rightKey) ? 1
                           : key.isKeyCode(juce::KeyPress::upKey)    ? -4
                           : key.isKeyCode(juce::KeyPress::downKey)  ? 4
                                                                     : 0;
        if (!delta)
            return false;
        const auto focused =
            std::ranges::find_if(pads, [](const auto &pad) { return pad.hasKeyboardFocus(false); });
        if (focused == pads.end())
            return false;
        const auto next = static_cast<int>(focused - pads.begin()) + delta;
        if (juce::isPositiveAndBelow(next, static_cast<int>(pads.size())) &&
            pads[static_cast<std::size_t>(next)].isEnabled())
            pads[static_cast<std::size_t>(next)].grabKeyboardFocus();
        return true;
    }

    std::array<CabinButton, 2> decks{CabinButton{"A"}, CabinButton{"B"}};
    std::array<CabinButton, audio::kSampleSlotCount> pads;
};

struct PadTarget
{
    audio::Deck deck{};
    unsigned slot{};
    std::uint64_t revision{};
    clips::BarRange range;
};

class SamplerReview final : public std::enable_shared_from_this<SamplerReview>, private juce::Timer
{
  public:
    SamplerReview(juce::Component &parent, ClipForm &view, app::ClipStudio &target,
                  app::Session &control, bool order, std::function<void(juce::String)> success)
        : owner(&parent), form(&view), studio(target), session(control), sequence(order),
          project(target.project().id), projectVersion(target.version()),
          assigned(std::move(success))
    {
    }

    void configure()
    {
        const auto natural = studio.outputRange(sequence).value();
        populateStudioRange(form->choices[0], form->choices[1], studio.outputBars(sequence),
                            natural);
        form->field(form->choices[0], tr("Primer compás"));
        form->field(form->choices[1], tr("Último compás"));
        form->field(buttons, tr("Deck y pad"), 116);
        const std::weak_ptr<SamplerReview> weak{shared_from_this()};
        const auto refresh = [weak]
        {
            if (const auto self = weak.lock())
                self->refresh();
        };
        form->choices[0].onChange = form->choices[1].onChange = refresh;
        form->confirmAction = [weak]
        {
            if (const auto self = weak.lock())
                self->confirm();
        };
        for (std::size_t i = 0; i < buttons.decks.size(); ++i)
            buttons.decks[i].onClick = [weak, i]
            {
                if (const auto self = weak.lock())
                {
                    self->deck = static_cast<audio::Deck>(i);
                    self->slot.reset();
                    self->refresh();
                }
            };
        for (unsigned i = 0; i < buttons.pads.size(); ++i)
            buttons.pads[i].onClick = [weak, i]
            {
                if (const auto self = weak.lock())
                {
                    self->slot = i;
                    self->slotRevision = self->session.pads().state(self->deck, i).revision;
                    self->refresh();
                }
            };
        refresh();
        startTimerHz(style::kTimerHz);
    }

    void close()
    {
        stopTimer();
        if (rendering && owner)
            studio.cancelSamplerRender();
    }

  private:
    auto range() const -> clips::BarRange
    {
        return {form->choices[0].getSelectedId(), form->choices[1].getSelectedId()};
    }

    auto active(audio::Deck side, unsigned pad) const -> bool
    {
        return session.pads().active(side, pad);
    }

    static auto padName(audio::Deck side, unsigned index) -> juce::String
    {
        return style::deckLetter(side) + tr(" · Pad ") + juce::String(static_cast<int>(index + 1));
    }

    auto issue() const -> juce::String
    {
        if (!owner || !owner->isVisible() || studio.project().id != project ||
            studio.version() != projectVersion)
            return tr("El proyecto cambió. Vuelve a abrir Enviar a Sampler.");
        const auto chosen = range();
        if (chosen.last < chosen.first || chosen.last - chosen.first >= clips::kMaxBars)
            return tr("Elige de uno a ocho compases.");
        if (!studio.outputReady(sequence, chosen.first, chosen.last))
            return tr("El tramo está vacío o falta una toma.");
        if (!slot)
            return tr("Elige un pad.");
        if (active(deck, *slot))
            return tr("Suelta el pad para reemplazarlo.");
        if (session.pads().state(deck, *slot).revision != slotRevision)
            return tr("El pad cambió. Selecciona el destino de nuevo.");
        if (studio.busy() || session.pads().busy())
            return tr("Espera a que termine la operación.");
        return {};
    }

    void refreshPads()
    {
        const auto accent = style::deckColour(deck, session.deckColours());
        for (std::size_t i = 0; i < buttons.decks.size(); ++i)
        {
            auto &button = buttons.decks[i];
            const auto label = tr("Deck ") + style::deckLetter(static_cast<audio::Deck>(i));
            style::describeButton(
                button, label, i == static_cast<std::size_t>(deck) ? accent : style::kPanel,
                i == static_cast<std::size_t>(deck) ? style::textOnDeckColour(accent)
                                                    : style::kText);
        }
        for (unsigned i = 0; i < buttons.pads.size(); ++i)
        {
            auto &button = buttons.pads[i];
            const auto &pad = session.pads().state(deck, i);
            const auto status = active(deck, i) ? tr("En uso")
                                : pad.used()    ? tr("Ocupado")
                                                : tr("Libre");
            const auto label = juce::String(static_cast<int>(i + 1)) + " " + status;
            const auto title = padName(deck, i) + tr(" · ") + status +
                               (pad.name.isNotEmpty() ? tr(" · ") + pad.name : juce::String{});
            if (button.getTitle() != title || button.getToggleState() != (slot == i))
            {
                button.setButtonText(label);
                button.setColour(juce::TextButton::buttonOnColourId, accent);
                button.setColour(juce::TextButton::textColourOnId, style::textOnDeckColour(accent));
                button.setToggleState(slot == i, juce::dontSendNotification);
                style::describeButton(button, title, slot == i ? accent : style::kPanel,
                                      slot == i ? style::textOnDeckColour(accent) : style::kText);
                button.setTooltip(title);
            }
        }
    }

    void refresh()
    {
        if (!owner || !form || rendering || saving)
            return;
        refreshPads();
        const auto reason = issue();
        const auto chosen = range();
        auto text = (sequence ? tr("Secuencia · ") : tr("Patrón actual · ")) +
                    clipText(studio.project().title) + " · " +
                    studioRangeDuration(chosen, studio.project().bpm100);
        const bool replace = slot && session.pads().state(deck, *slot).used();
        if (slot)
        {
            const auto &pad = session.pads().state(deck, *slot);
            text += "\n" + padName(deck, *slot);
            if (pad.used())
                text += tr(" · ") + (pad.name.isNotEmpty() ? pad.name : tr("Toma de la pista"));
        }
        text += tr(" · Se conserva al cerrar");
        form->setMessage(text);
        form->setError(failure.isEmpty() ? reason : failure);
        form->setConfirmLabel(replace ? tr("Reemplazar…")
                              : slot  ? tr("Asignar a ") + padName(deck, *slot)
                                      : tr("Asignar"));
        form->setConfirmEnabled(reason.isEmpty());
    }

    void lockFields(bool locked)
    {
        for (auto &choice : {&form->choices[0], &form->choices[1]})
            choice->setEnabled(!locked);
        buttons.setEnabled(!locked);
        form->setConfirmEnabled(!locked);
    }

    void confirm()
    {
        if (!slot || issue().isNotEmpty() || rendering || saving)
            return;
        failure.clear();
        const PadTarget target{deck, *slot, slotRevision, range()};
        if (!session.pads().state(deck, *slot).used())
            return begin(target);
        const auto prompt = tr("¿Reemplazar la muestra de ") + padName(deck, *slot) + "?";
        const std::weak_ptr<SamplerReview> weak{shared_from_this()};
        browserDialog::confirm(*form, prompt, tr("Se conserva al cerrar."), tr("Reemplazar"),
                               [weak, target]
                               {
                                   if (const auto self = weak.lock())
                                       self->begin(target);
                               });
    }

    auto isOpen() const -> bool
    {
        auto *dialog = form ? form->findParentComponentOfClass<juce::DialogWindow>() : nullptr;
        return owner && dialog && dialog->isCurrentlyModal(false);
    }

    void begin(PadTarget target)
    {
        if (!isOpen() || !slot || issue().isNotEmpty() || target.deck != deck ||
            target.slot != *slot || target.revision != slotRevision || rendering || saving)
            return;
        const std::weak_ptr<SamplerReview> weak{shared_from_this()};
        rendering = studio.renderSampler(
            target.range.first, target.range.last, sequence,
            [weak, target](std::unique_ptr<audio::Track> pcm, juce::String error)
            {
                if (const auto self = weak.lock())
                    self->accept(target, std::move(pcm), std::move(error));
            });
        if (rendering)
        {
            projectVersion = studio.version();
            routeEpoch = session.clipPreviewEpoch();
            lockFields(true);
            form->setMessage(tr("Preparando muestra…"));
        }
        else
        {
            failure = tr("No se pudo preparar la muestra. Reintenta.");
            refresh();
        }
    }

    void accept(PadTarget target, std::unique_ptr<audio::Track> pcm, juce::String error)
    {
        rendering = false;
        if (!isOpen())
            return;
        const bool rendered = pcm != nullptr;
        const auto fail = [&](juce::String message)
        {
            projectVersion = studio.version() + (rendered ? 1U : 0U);
            failure = std::move(message);
            lockFields(false);
            refresh();
        };
        if (!pcm)
            return fail(error.isEmpty() ? tr("No se pudo preparar la muestra.") : error);
        if (!owner->isVisible() || routeEpoch != session.clipPreviewEpoch() ||
            issue().isNotEmpty() || target.revision != slotRevision || target.slot != slot ||
            target.deck != deck)
            return fail(
                tr("El montaje, el destino o la salida cambió. Revisa antes de reintentar."));
        auto name = tr("Compases · ") +
                    (sequence ? clipText(studio.project().name) : clipText(studio.project().title));
        while (name.getNumBytesAsUTF8() > 120)
            name = name.dropLastCharacters(1);
        saving = session.pads().save(deck, target.slot, target.revision, name, std::move(pcm));
        if (!saving)
            return fail(tr("No se pudo guardar la muestra. Revisa el destino."));
        projectVersion = studio.version() + 1;
        form->setCancelEnabled(false);
        form->setMessage(tr("Guardando muestra…"));
    }

    void timerCallback() override
    {
        if (!owner || !form)
            return close();
        if (rendering)
            return;
        if (!saving)
            return refresh();
        if (session.pads().busy())
            return;
        if (slot && session.pads().error().isEmpty() &&
            session.pads().state(deck, *slot).revision != slotRevision)
        {
            if (assigned)
                assigned(tr("Asignado a ") + padName(deck, *slot) +
                         tr(". Elige Sampler y mantén el pad."));
            form->dismiss();
            stopTimer();
            return;
        }
        saving = false;
        failure = session.pads().error().isEmpty() ? tr("No se guardó la muestra. Reintenta.")
                                                   : session.pads().error();
        lockFields(false);
        form->setCancelEnabled(true);
        refresh();
    }

    juce::Component::SafePointer<juce::Component> owner;
    juce::Component::SafePointer<ClipForm> form;
    app::ClipStudio &studio;
    app::Session &session;
    const bool sequence;
    const std::string project;
    std::uint64_t projectVersion, slotRevision{}, routeEpoch{};
    audio::Deck deck{audio::Deck::a};
    std::optional<unsigned> slot;
    std::function<void(juce::String)> assigned;
    PadButtons buttons;
    juce::String failure;
    bool rendering{}, saving{};
};
} // namespace

void showSamplerForm(juce::Component &parent, app::ClipStudio &studio, app::Session &session,
                     bool sequence, std::function<void(juce::String)> assigned)
{
    if (!studio.ready() || studio.busy() || !studio.outputRange(sequence))
        return;
    const auto title = tr("Enviar a Sampler");
    auto form = std::make_unique<ClipForm>(title, juce::String{}, tr("Asignar"));
    auto review = std::make_shared<SamplerReview>(parent, *form, studio, session, sequence,
                                                  std::move(assigned));
    review->configure();
    openForm(parent, title, std::move(form), [review] { review->close(); });
}
} // namespace dj::ui
