#include "features/library/TrackBrowser.h"

#include "app/Text.h"
#include "features/library/BrowserDialog.h"

#include <algorithm>
#include <utility>

namespace dj::ui
{
namespace
{
using library::CatalogAction;
using library::SmartRule;

auto bpm(const juce::String &raw) -> std::optional<int>
{
    const auto text = raw.trim().replaceCharacter(',', '.');
    if (text.isEmpty())
        return {};
    const auto whole = text.upToFirstOccurrenceOf(".", false, false);
    const auto fraction = text.fromFirstOccurrenceOf(".", false, false);
    if (whole.isEmpty() || !whole.containsOnly("0123456789") || whole.length() > 3 ||
        !fraction.containsOnly("0123456789") || fraction.length() > 2)
        return -1;
    const auto value = whole.getIntValue() * 100 + fraction.paddedRight('0', 2).getIntValue();
    return value >= 3000 && value <= 30000 ? value : -1;
}

auto bpmText(std::optional<int> value) -> juce::String
{
    return value ? juce::String(*value / 100., 2).replaceCharacter('.', ',') : juce::String{};
}

class SmartEditor final : public juce::Component, private juce::Timer
{
  public:
    SmartEditor(library::SmartList existing, const std::vector<std::string> &genres)
        : id(existing.id), cancel(tr("Cancelar")), save(tr("Guardar"))
    {
        setLookAndFeel(&look);
        setFocusContainerType(juce::Component::FocusContainerType::keyboardFocusContainer);
        field(name, "library-smart-name", tr("Nombre"),
              juce::String::fromUTF8(existing.name.c_str()), 80);
        field(minimum, "library-smart-min-bpm", tr("Desde BPM"), bpmText(existing.rule.minBpm100),
              6);
        field(maximum, "library-smart-max-bpm", tr("Hasta BPM"), bpmText(existing.rule.maxBpm100),
              6);
        initializeLists(genres, existing.rule);
        favorites.setButtonText(tr("Solo favoritas"));
        available.setButtonText(tr("Solo disponibles"));
        favorites.setComponentID("library-smart-favorites");
        available.setComponentID("library-smart-available");
        favorites.setToggleState(existing.rule.favorites, juce::dontSendNotification);
        available.setToggleState(id ? existing.rule.available : true, juce::dontSendNotification);
        favorites.onClick = available.onClick = [this] { changed(); };
        style::describeLabel(feedback, style::font(14.F), style::kSecondary,
                             juce::Justification::centredLeft);
        feedback.setComponentID("library-smart-feedback");
        feedback.setMinimumHorizontalScale(.9F);
        style::describeButton(cancel, tr("Cancelar"));
        style::describeButton(save, tr("Guardar"), style::kText, style::kWell);
        cancel.setComponentID("library-smart-cancel");
        save.setComponentID("library-smart-save");
        cancel.addShortcut({juce::KeyPress::escapeKey, {}, 0});
        cancel.onClick = [this] { close(); };
        save.onClick = [this] { submit(); };
        for (auto *part : std::array<juce::Component *, 7>{&key, &genre, &favorites, &available,
                                                           &feedback, &cancel, &save})
            addAndMakeVisible(*part);
        constexpr std::array labels{"Nombre", "BPM", "Tono", "Género"};
        for (std::size_t index = 0; index < labels.size(); ++index)
        {
            auto &label = rowLabels[index];
            style::describeLabel(label, style::font(14.F), style::kText,
                                 juce::Justification::centredLeft);
            label.setText(tr(labels[index]), juce::dontSendNotification);
            addAndMakeVisible(label);
        }
        style::describeLabel(to, style::font(14.F), style::kSecondary,
                             juce::Justification::centred);
        to.setText(tr("a"), juce::dontSendNotification);
        addAndMakeVisible(to);
        setSize(440, 340);
        changed();
        startTimer(70);
    }

    ~SmartEditor() override { setLookAndFeel(nullptr); }

    std::function<std::uint64_t(SmartRule)> count;
    std::function<std::uint64_t(library::Id, juce::String, SmartRule)> store;
    std::function<library::ActionReceipt(CatalogAction)> receipt;
    std::function<bool()> ready;
    void focusName()
    {
        if (name.isShowing())
            name.grabKeyboardFocus();
    }

  private:
    void field(juce::TextEditor &editor, const char *idText, const juce::String &label,
               const juce::String &value, int limit)
    {
        editor.setTitle(label);
        editor.setComponentID(idText);
        editor.setTextToShowWhenEmpty(label, style::kSecondary);
        editor.setColour(juce::TextEditor::backgroundColourId, style::kPanel);
        editor.setColour(juce::TextEditor::textColourId, style::kText);
        editor.setColour(juce::TextEditor::focusedOutlineColourId, style::kFocus);
        editor.setInputRestrictions(limit);
        editor.setText(value, false);
        editor.onTextChange = [this] { changed(); };
        editor.onReturnKey = [this] { submit(); };
        editor.onEscapeKey = [this] { close(); };
        addAndMakeVisible(editor);
    }

    void initializeLists(const std::vector<std::string> &genres, const SmartRule &rule)
    {
        key.setTitle(tr("Tono"));
        key.setComponentID("library-smart-key");
        key.addItem(tr("Cualquier tono"), 1);
        for (int tone = 0; tone < 24; ++tone)
            key.addItem(keyText(tone), tone + 2);
        key.setSelectedId(rule.key ? *rule.key + 2 : 1, juce::dontSendNotification);
        genre.setTitle(tr("Género"));
        genre.setComponentID("library-smart-genre");
        genre.setEditableText(true);
        genre.setTextWhenNothingSelected(tr("Cualquier género"));
        for (std::size_t i = 0; i < genres.size(); ++i)
            genre.addItem(juce::String::fromUTF8(genres[i].c_str()), static_cast<int>(i + 1));
        genre.setText(juce::String::fromUTF8(rule.genre.c_str()), juce::dontSendNotification);
        key.onChange = genre.onChange = [this] { changed(); };
    }

    auto draft() const -> std::optional<SmartRule>
    {
        SmartRule rule{.minBpm100 = bpm(minimum.getText()),
                       .maxBpm100 = bpm(maximum.getText()),
                       .genre = genre.getText().trim().toStdString(),
                       .favorites = favorites.getToggleState(),
                       .available = available.getToggleState()};
        if (key.getSelectedId() >= 2)
            rule.key = key.getSelectedId() - 2;
        if (rule.minBpm100 == -1 || rule.maxBpm100 == -1 ||
            (rule.minBpm100 && rule.maxBpm100 && *rule.minBpm100 > *rule.maxBpm100))
            return {};
        if (!rule.minBpm100 && !rule.maxBpm100 && !rule.key && rule.genre.empty() &&
            !rule.favorites && !rule.available)
            return {};
        return rule;
    }

    void message(const juce::String &text)
    {
        feedback.setText(text, juce::dontSendNotification);
        feedback.setTitle(text);
    }

    void changed()
    {
        if (saveTicket)
            return;
        countTicket = 0;
        dirty = false;
        auto rule = draft();
        save.setEnabled(!saveTicket && rule.has_value() && name.getText().trim().isNotEmpty());
        if (rule && rule == lastRule)
            return message(lastCount);
        countDue = juce::Time::getMillisecondCounterHiRes() + 180.;
        dirty = rule.has_value();
        message(rule ? tr("Contando…") : tr("Revisa el intervalo y elige una condición."));
    }

    void submit()
    {
        if (!save.isEnabled() || !store)
            return;
        if (auto rule = draft())
            saveTicket = store(id, name.getText().trim(), std::move(*rule));
        if (!saveTicket)
            return message(tr("No se pudo guardar. Reintenta."));
        message(tr("Guardando…"));
        enableEditing(false);
    }

    void enableEditing(bool enabled)
    {
        for (auto *control : std::array<juce::Component *, 9>{
                 &name, &minimum, &maximum, &key, &genre, &favorites, &available, &save, &cancel})
            control->setEnabled(enabled);
        if (auto *dialog = findParentComponentOfClass<juce::DialogWindow>())
            if (auto *button = dialog->getCloseButton())
                button->setEnabled(enabled);
    }

    void finishSave(bool ok)
    {
        saveTicket = 0;
        if (ok)
            return close();
        enableEditing(true);
        changed();
        message(tr("No se pudo guardar. Revisa el nombre o reintenta."));
    }

    void timerCallback() override
    {
        if (!receipt)
            return;
        if (saveTicket)
        {
            const auto result = receipt(CatalogAction::smartEdit);
            if (result.ticket == saveTicket || (ready && !ready()))
                finishSave(result.ticket == saveTicket && result.saved);
            return;
        }
        if (dirty && count && juce::Time::getMillisecondCounterHiRes() >= countDue)
        {
            dirty = false;
            countingRule = draft();
            if (countingRule)
                countTicket = count(*countingRule);
            if (!countTicket)
                message(tr("No se pudo contar. Revisa las condiciones."));
        }
        if (!countTicket)
            return;
        const auto result = receipt(CatalogAction::smartCount);
        if (result.ticket != countTicket)
            return;
        countTicket = 0;
        lastRule = result.saved ? countingRule : std::nullopt;
        lastCount = result.saved ? juce::String(result.value) + tr(" coincidencias")
                                 : tr("No se pudo contar. Revisa las condiciones.");
        message(lastCount);
    }

    void close()
    {
        if (saveTicket)
            return;
        stopTimer();
        if (auto *window = findParentComponentOfClass<juce::DialogWindow>())
            window->exitModalState(0);
    }

    void paint(juce::Graphics &g) override { g.fillAll(style::kWell); }

    void resized() override
    {
        auto body = getLocalBounds().reduced(16, 12);
        auto named = body.removeFromTop(40);
        rowLabels[0].setBounds(named.removeFromLeft(72));
        name.setBounds(named);
        body.removeFromTop(8);
        auto limits = body.removeFromTop(40);
        rowLabels[1].setBounds(limits.removeFromLeft(72));
        minimum.setBounds(limits.removeFromLeft(limits.getWidth() / 2 - 10));
        to.setBounds(limits.removeFromLeft(20));
        maximum.setBounds(limits);
        body.removeFromTop(8);
        auto tone = body.removeFromTop(40);
        rowLabels[2].setBounds(tone.removeFromLeft(72));
        key.setBounds(tone);
        body.removeFromTop(8);
        auto category = body.removeFromTop(40);
        rowLabels[3].setBounds(category.removeFromLeft(72));
        genre.setBounds(category);
        body.removeFromTop(8);
        favorites.setBounds(body.removeFromTop(26));
        available.setBounds(body.removeFromTop(26));
        auto footer = body.removeFromBottom(38);
        save.setBounds(footer.removeFromRight(94));
        cancel.setBounds(footer.removeFromRight(98));
        feedback.setBounds(footer);
    }

    library::Id id{};
    CabinLookAndFeel look;
    juce::TextEditor name, minimum, maximum;
    juce::ComboBox key, genre;
    juce::ToggleButton favorites, available;
    std::array<juce::Label, 4> rowLabels;
    juce::Label feedback, to;
    CabinButton cancel, save;
    bool dirty{};
    double countDue{};
    std::uint64_t countTicket{}, saveTicket{};
    std::optional<SmartRule> countingRule, lastRule;
    juce::String lastCount;
};
} // namespace

void TrackBrowser::editSmartList(bool existing)
{
    if (!libraryModel.ready || smartDialog)
        return;
    const auto &rules = libraryModel.sources.smartLists;
    const auto found = std::ranges::find(rules, source.id, &library::SmartList::id);
    if (existing && (source.kind != Origin::smart || found == rules.end()))
        return;
    auto editor = std::make_unique<SmartEditor>(existing ? *found : library::SmartList{},
                                                libraryModel.sources.genres);
    const SafePointer<TrackBrowser> safe{this};
    editor->count = [safe](auto rule)
    { return safe ? safe->libraryModel.countSmart(std::move(rule)) : 0; };
    editor->store = [safe](auto id, auto name, auto rule)
    { return safe ? safe->libraryModel.saveSmart(id, std::move(name), std::move(rule)) : 0; };
    editor->receipt = [safe](auto kind)
    { return safe ? safe->libraryModel.receipt(kind) : library::ActionReceipt{}; };
    editor->ready = [safe] { return safe && safe->libraryModel.ready; };
    const juce::Component::SafePointer<SmartEditor> content{editor.get()};
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = existing ? tr("Editar lista inteligente") : tr("Nueva lista inteligente");
    options.dialogBackgroundColour = style::kWell;
    options.content.setOwned(editor.release());
    options.componentToCentreAround = getTopLevelComponent();
    options.escapeKeyTriggersCloseButton = false;
    options.resizable = false;
    smartDialog = options.launchAsync();
    juce::ModalComponentManager::getInstance()->attachCallback(
        smartDialog.getComponent(), juce::ModalCallbackFunction::create(
                                        [safe](int)
                                        {
                                            if (safe && safe->filters.isShowing())
                                                safe->filters.grabKeyboardFocus();
                                        }));
    juce::MessageManager::callAsync(
        [content]
        {
            if (content)
                content->focusName();
        });
}

void TrackBrowser::eraseSmartList()
{
    if (source.kind != Origin::smart)
        return;
    const auto id = source.id;
    browserDialog::confirm(*this, tr("Borrar lista inteligente"),
                           sourceTitle() + tr(" · Se conserva la biblioteca."), tr("Borrar lista"),
                           [safe = SafePointer<TrackBrowser>{this}, id]
                           {
                               if (safe && safe->source.kind == Origin::smart &&
                                   safe->source.id == id)
                                   safe->smartErase = safe->libraryModel.eraseSmart(id);
                           });
}
} // namespace dj::ui
