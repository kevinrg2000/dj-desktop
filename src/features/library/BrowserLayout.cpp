#include "features/library/TrackBrowser.h"

#include "app/Text.h"

#include <algorithm>
#include <utility>

namespace dj::ui
{
namespace
{
void configure(CabinButton &button, const char *id, const juce::String &title,
               juce::Colour fill = style::kPanel, juce::Colour ink = style::kText)
{
    button.setComponentID(id);
    style::describeButton(button, title, fill, ink);
}

void lay(juce::Rectangle<int> &row, juce::Component &part, int width, bool fromRight = true)
{
    if (part.isVisible())
        part.setBounds(fromRight ? row.removeFromRight(width) : row.removeFromLeft(width));
}
} // namespace

void TrackBrowser::configureControls()
{
    configure(folder, "library-folder", tr("Explorar carpeta temporal"));
    configure(toggle, "library-toggle", tr("Ver biblioteca"));
    configure(loadA, "library-load-a", tr("Cargar pista seleccionada en A"), style::kDeckA,
              style::kWell);
    configure(loadB, "library-load-b", tr("Cargar pista seleccionada en B"), style::kDeckB,
              style::kWell);
    configure(historySelect, "library-history-session", tr("Elegir sesión de historial"));
    configure(historyToggle, "library-history-toggle", tr("Activar historial para esta sesión"));
    historySelect.onClick = [this] { historyMenu(); };
    historyToggle.onClick = [this] { toggleHistory(); };
    configure(clearSearch, "library-clear-search", tr("Limpiar búsqueda"));
    configure(filters, "library-filters", tr("Filtros y orden"));
    configure(fifthsToggle, "library-fifths-toggle", tr("Mostrar círculo de quintas"));
    fifthsToggle.setToggleable(true);
    configure(clearTone, "library-fifths-clear", tr("Quitar filtro tonal"));
    clearTone.setButtonText(tr("Quitar filtro"));
    clearTone.onClick = [this]
    {
        setTone({});
        if (fifthsToggle.isShowing())
            fifthsToggle.grabKeyboardFocus();
    };
    fifthsToggle.onClick = [this] { toggleFifths(); };
    fifths.onFilter = [this](auto tone) { setTone(tone); };
    configure(manage, "library-manage", tr("Editar lista o guardar carpeta"));
    configure(options, "library-track-actions", tr("Acciones de la pista seleccionada"));
    configure(removeMissing, "library-remove-missing",
              tr("Borrar referencias ausentes de toda la biblioteca"), style::kPanel,
              style::kDanger);
    removeMissing.setButtonText(tr("Borrar ausentes…"));
    removeMissing.onClick = [this] { reviewMissing(); };
    addChildComponent(removeMissing);
    configure(locate, "library-locate", tr("Localizar referencia"), style::kText, style::kWell);
    configure(append, "library-append", tr("Guardar pista o añadir a lista"));
    configure(favorite, "library-favorite", tr("Cambiar favorita"));
    configure(up, "library-item-up", tr("Subir aparición en la lista"));
    configure(down, "library-item-down", tr("Bajar aparición en la lista"));
    configure(previousPage, "library-previous-page", tr("Página anterior"));
    configure(nextPage, "library-next-page", tr("Página siguiente"));
    configure(savedSession, "library-session", tr("Revisar, guardar o eliminar la última sesión"));
    const auto left = juce::Justification::centredLeft;
    style::describeLabel(selection, style::font(14.0F, true), style::kText, left);
    style::describeLabel(heading, style::font(18.0F, true), style::kText, left);
    style::describeLabel(count, style::numberFont(12.0F), style::kSecondary, left);
    style::describeLabel(notice, style::font(12.0F), style::kSecondary, left);
    notice.setComponentID("library-notice");
    style::describeLabel(reanalysisLabel, style::numberFont(12.0F), style::kText, left);
    reanalysisLabel.setComponentID("library-reanalysis");
    style::describeLabel(empty, style::font(16.0F, true), style::kSecondary,
                         juce::Justification::centred);
    search.setComponentID("library-search");
    search.setTitle(tr("Buscar en el origen elegido"));
    search.setInputRestrictions(128);
    search.setIndents(8, 6);
    search.setColour(juce::TextEditor::backgroundColourId, style::kPanel);
    search.setColour(juce::TextEditor::textColourId, style::kText);
    search.setColour(juce::TextEditor::outlineColourId, style::kRail);
    search.setColour(juce::TextEditor::focusedOutlineColourId, style::kFocus);
    search.setTextToShowWhenEmpty(tr("Buscar pistas, artistas y más"), style::kSecondary);
    search.onTextChange = [this]
    {
        leaveSources();
        preferred = juce::File{};
        searchPage();
    };
    search.onEscapeKey = [this] { search.clear(); };
    search.onNext = [this] { table.focusSelection(); };
    clearSearch.onClick = [this]
    {
        search.clear();
        search.grabKeyboardFocus();
    };
    folder.onClick = [this] { chooseFolder(); };
    sources.onActivate = [this] { enterSource(); };
    sources.onFolder = [this] { chooseFolder(); };
    sources.onCreate = [this] { namePlaylist(false); };
    sources.onChoose = [this](int row) { changeSource(row); };
    toggle.onClick = [this] { setExpanded(!expanded()); };
    filters.onClick = [this] { filterMenu(); };
    manage.onClick = [this] { manageSource(); };
    options.onClick = [this]
    {
        if (docked)
            actionsMenu();
        else
            trackMenu();
    };
    locate.onClick = [this] { locateTrack(); };
    favorite.onClick = [this]
    {
        if (const auto *track = selectedTrack())
            libraryModel.favorite(track->id, !track->favorite);
    };
    up.onClick = [this] { movePlaylist(-1); };
    down.onClick = [this] { movePlaylist(1); };
    append.onClick = [this] { addToList(); };
    previousPage.onClick = [this] { page(-1); };
    nextPage.onClick = [this] { page(1); };
    savedSession.onClick = [this] { sessionMenu(); };
    loadA.onClick = [this] { loadSelected(audio::Deck::a, LoadInput::button); };
    loadB.onClick = [this] { loadSelected(audio::Deck::b, LoadInput::button); };
    table.onPick = [this]
    {
        clearSuggestion();
        leaveSources();
        preferred = juce::File{};
        updateFooter();
    };
    table.onSort = [this](library::Sort order, bool descending) { sortRows(order, descending); };
    table.onSelection = [this](int)
    {
        if (!updatingRows)
        {
            ++selectionEpoch;
            requireNewSelection = false;
            clearSuggestion();
        }
        updateFooter();
    };
    table.onBrowse = [this](int delta) { browse(delta); };
    table.onTrackMenu = [this](juce::Component &target, juce::Rectangle<int> area)
    {
        leaveSources();
        preferred = juce::File{};
        trackMenu(&target, area);
    };
    table.onDrag = [this](int row) { return beginTrackDrag(row); };
    table.onActivate = [this]
    {
        if (enterDirectory() || !isShowing())
            return;
        if (loadA.isEnabled())
            loadA.grabKeyboardFocus();
        else if (loadB.isEnabled())
            loadB.grabKeyboardFocus();
        else if (locate.isEnabled() && locate.isVisible())
            locate.grabKeyboardFocus();
        else if (docked)
            options.grabKeyboardFocus();
    };

    const std::array<juce::Component *, 26> children{
        &sources,  &heading, &count,        &search,   &clearSearch,   &filters,       &manage,
        &table,    &empty,   &notice,       &folder,   &savedSession,  &options,       &locate,
        &favorite, &up,      &down,         &append,   &historyToggle, &historySelect, &loadA,
        &loadB,    &toggle,  &previousPage, &nextPage, &selection};
    for (auto *child : children)
        addAndMakeVisible(*child);
    addChildComponent(reanalysisLabel);
    addChildComponent(fifths);
    addChildComponent(fifthsToggle);
    addChildComponent(clearTone);
}

auto TrackBrowser::SearchBox::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.isKeyCode(juce::KeyPress::downKey) && onNext)
    {
        onNext();
        return true;
    }
    return juce::TextEditor::keyPressed(key);
}

void TrackBrowser::updateFooter()
{
    const auto file = selectedFile();
    const auto protectedContent = selectedProtected();
    validateLoadConfirmation(protectedContent ? juce::File{} : file);
    const auto *track = selectedTrack();
    const auto temporary = source.kind == Origin::temporary;
    const auto queue = source.kind == Origin::upNext;
    const auto historyView = source.kind == Origin::history;
    const auto open = docked || expanded();
    const auto direct = expanded();
    const auto unopened = historyView && !historySelection;
    const auto total = unopened    ? 0
                       : temporary ? static_cast<int>(visible.size())
                                   : libraryModel.page.total;
    const auto title = sourceTitle();
    const auto directory = selectedDirectory();
    const auto marked = temporary ? static_cast<int>(table.marks().size()) : 0;
    selection.setText(marked                      ? juce::String(marked) + tr(" en selección")
                      : directory != juce::File{} ? directory.getFileName()
                      : file != juce::File{}      ? file.getFileName()
                      : track
                          ? juce::File{juce::String::fromUTF8(track->path.c_str())}.getFileName()
                      : open ? title
                             : tr("Biblioteca local"),
                      juce::dontSendNotification);
    describeSelection(marked ? nullptr : temporary ? folderTrack(file) : track);
    const auto countText = marked ? juce::String(marked) + tr(" marc.")
                                  : juce::String{total} + (limited && temporary ? "+" : "");
    heading.setText(sourceCursor ? tr("Elegir origen")
                    : docked     ? (temporary || queue || historyView ? title : tr("Biblioteca")) +
                                   " · " + countText
                             : title,
                    juce::dontSendNotification);
    heading.setTooltip(temporary && !batchRoot() ? activeFolder.getFullPathName()
                       : source.kind == Origin::folder
                           ? juce::String::fromUTF8(source.folder.c_str())
                           : title);
    count.setText(marked ? countText : countText + tr(" pistas"), juce::dontSendNotification);
    const auto busy = temporary ? scanning : libraryModel.searching;
    const auto noRows = unopened || (temporary ? visible.empty() && visibleFolders.empty()
                                               : libraryModel.page.rows.empty());
    const auto emptyText =
        busy ? (historyView ? tr("Abriendo historial…") : tr("Buscando pistas…"))
        : unavailable && temporary ? tr("Carpeta no disponible")
        : !temporary && !libraryModel.ready
            ? tr("Biblioteca no disponible. Puedes explorar una carpeta.")
        : query.tone ? tr("No hay pistas con este tono")
        : search.getText().isNotEmpty() || (!temporary && (!query.genre.empty() || query.available))
            ? tr("Sin coincidencias")
        : historyView
            ? (libraryModel.activeHistory()
                   ? tr("Aún no hay pistas con 10 s en el máster")
                   : tr("Guarda en este Mac las pistas de Biblioteca que suenen en el máster"))
        : source.kind == Origin::issues ? tr("No hay pistas por revisar")
        : temporary                     ? tr("No hay pistas compatibles")
        : queue ? tr("Cola vacía. En Biblioteca, elige una pista y pulsa Añadir a continuación")
        : source.kind == Origin::playlist ? tr("Lista vacía")
                                          : tr("Añade referencias para preparar tu biblioteca");
    empty.setText(emptyText, juce::dontSendNotification);
    const auto progress = folderProgress();
    const auto libraryPriority = recentLibraryNotice();
    const auto recommendation = suggestionNotice(true);
    const auto loadWarning = loadConfirmation ? loadFeedback() : juce::String{};
    const auto cleanupNotice =
        source.kind == Origin::issues &&
        (missingReview || missingRemoval ||
         (libraryPriority && (libraryModel.notice.startsWith(tr("Referencias retiradas")) ||
                              libraryModel.notice.startsWith(tr("No hay ausencias")) ||
                              libraryModel.notice.startsWith(tr("No se pudieron")) ||
                              libraryModel.notice.startsWith(tr("No se pudo iniciar")))));
    const auto prioritizeNotice =
        libraryPriority && (libraryModel.notice == libraryModel.queueMessage ||
                            libraryModel.notice.startsWith(tr("No se pudo")) ||
                            libraryModel.notice.startsWith(tr("Biblioteca ocupada")));
    const auto status =
        cleanupNotice                                             ? libraryModel.notice
        : protectedContent                                        ? protectedFileText()
        : loadWarning.isNotEmpty()                                ? loadWarning
        : prioritizeNotice                                        ? libraryModel.notice
        : recommendation.isNotEmpty()                             ? recommendation
        : progress.isNotEmpty() && !libraryPriority               ? progress
        : libraryModel.importing && libraryModel.notice.isEmpty() ? tr("Guardando referencias…")
        : libraryModel.notice.isNotEmpty()                        ? libraryModel.notice
        : limited && temporary
            ? tr("Carpeta parcial. Usa Filtros para elegir archivos adicionales.")
        : docked && !expanded() ? (busy ? tr("Buscando pistas…") : juce::String{})
                                : tr("⌘ / Ctrl + F para buscar · Flechas para seleccionar");
    const auto queueFeedback =
        cleanupNotice ||
        (libraryModel.queueMessage.isNotEmpty() && status == libraryModel.queueMessage) ||
        (libraryModel.suggestion.failed && status == recommendation) ||
        status.startsWith(tr("No se pudo guardar la fuente"));
    const auto noticeLayoutChanged = std::exchange(wideNotice, queueFeedback) != queueFeedback;
    notice.setText(status, juce::dontSendNotification);
    const auto summary =
        progress.isNotEmpty()
            ? (libraryPriority || protectedContent ? tr(" · ") + progress : juce::String{}) +
                  folderProgressDetail()
        : libraryModel.analysisTotal > 0
            ? tr(" · Reutilizadas ") + juce::String(libraryModel.reused) + tr(" · Errores ") +
                  juce::String(libraryModel.analysisErrors)
            : juce::String{};
    const auto accessible =
        status.isNotEmpty() && status == recommendation ? suggestionNotice() : status;
    notice.setTooltip(accessible + summary);
    notice.setDescription(accessible + summary);
    notice.setTitle(accessible);
    bool layoutChanged = false;
    const auto show = [&layoutChanged](juce::Component &control, bool enabled)
    {
        if (enabled != control.isVisible())
        {
            control.setVisible(enabled);
            layoutChanged = true;
        }
    };
    const bool playlist = source.kind == Origin::playlist;
    const auto fullHistoryTitle = historyTitle(true) + " ▾";
    const auto historyWidth =
        docked ? std::clamp(getWidth() * 17 / 100, 168, 310) - 34 : (getWidth() < 1130 ? 90 : 125);
    const auto fitsHistoryTitle = juce::GlyphArrangement::getStringWidthInt(
                                      style::font(13.F, true), fullHistoryTitle) <= historyWidth;
    historySelect.setButtonText(fitsHistoryTitle ? fullHistoryTitle : historyTitle(false) + " ▾");
    historySelect.setTooltip(historyTitle(true));
    historySelect.setTitle(historyTitle(true));
    historySelect.setEnabled(libraryModel.ready && !libraryModel.sources.history.empty());
    const auto historyText = libraryModel.activeHistory()     ? tr("Detener historial")
                             : libraryModel.startingHistory() ? tr("Abriendo historial…")
                                                              : tr("Activar para esta sesión");
    historyToggle.setButtonText(historyText);
    historyToggle.setTitle(historyText);
    historyToggle.setEnabled(libraryModel.ready && !libraryModel.startingHistory());
    for (auto *component : std::array<juce::Component *, 3>{&sources, &search, &filters})
        show(*component, open);
    show(fifthsToggle, open);
    show(fifths, open && fifthsOpen);
    show(clearTone, direct && query.tone.has_value());
    show(heading, open && !(historyView && historySelection));
    show(historySelect, open && historyView && historySelection != 0);
    show(historyToggle, open && historyView);
    show(count, open && !docked);
    show(notice, open && status.isNotEmpty());
    show(folder, !docked || direct);
    show(selection, !docked || direct);
    show(clearSearch, direct && search.getText().isNotEmpty());
    show(table, (open && (!busy || docked) && !noRows) || (docked && temporary && scanning));
    show(empty, open && (noRows || (!docked && busy)));
    const auto preparing = libraryModel.importing || analysisBusy();
    show(manage, direct && (playlist || temporary || preparing));
    show(removeMissing, open && source.kind == Origin::issues);
    removeMissing.setEnabled(libraryModel.ready && libraryModel.sources.missing > 0 && !preparing &&
                             !missingReview && !missingRemoval);
    show(options, docked || (open && (track || (temporary && file != juce::File{}))));
    const auto canLocate = track && !protectedContent &&
                           track->status != library::Status::available &&
                           track->status != library::Status::pending;
    show(locate, direct && canLocate);
    show(favorite, direct && track && !canLocate);
    show(up, direct && query.playlist != 0 && track && !query.tone);
    show(down, direct && query.playlist != 0 && track && !query.tone);
    show(append, direct && !canLocate);
    show(previousPage, open && !temporary && total > 100);
    show(nextPage, previousPage.isVisible());
    if (!docked)
        show(savedSession, open && !historyView);
    const auto moveAllowed = !libraryModel.queueEditing() && !query.playlistSort &&
                             !query.descending && query.text.empty() && query.genre.empty() &&
                             !query.available && !query.tone;
    up.setEnabled(moveAllowed && table.selected() + query.offset > 0);
    down.setEnabled(moveAllowed && table.selected() + query.offset + 1 < total);
    previousPage.setEnabled(!busy && query.offset > 0);
    nextPage.setEnabled(!busy && query.offset + 100 < total);
    const auto canLoad = !protectedContent && file != juce::File{};
    loadA.setEnabled(canLoad && (history[0].canReplace || history[0].canConfirm));
    loadB.setEnabled(canLoad && (history[1].canReplace || history[1].canConfirm));
    const auto pickFolder = directory != juce::File{} && table.selectionKey() != -1;
    append.setEnabled(!libraryModel.importing && libraryModel.ready &&
                      (temporary ? (marked || pickFolder || file != juce::File{})
                                 : file != juce::File{} && !libraryModel.sources.lists.empty()));
    append.setButtonText(!temporary             ? tr("Añadir a lista…")
                         : marked || pickFolder ? tr("Guardar selección…")
                                                : tr("Guardar pista…"));
    manage.setButtonText(analysisBusy()             ? tr("Cancelar análisis")
                         : libraryModel.importing   ? tr("Cancelar guardado")
                         : temporary && batchRoot() ? tr("Guardar lote…")
                         : temporary                ? tr("Guardar carpeta…")
                                                    : tr("Editar lista…"));
    manage.setEnabled(
        preparing ||
        (libraryModel.ready && (!temporary || (!scanning && !unavailable &&
                                               (!tracks.empty() || !folders.empty() || limited)))));
    savedSession.setEnabled(libraryModel.ready);
    filters.setEnabled(libraryModel.ready);
    filters.setToggleState(!temporary && (!query.genre.empty() || query.available),
                           juce::dontSendNotification);
    filters.setTooltip(!temporary && !query.genre.empty()
                           ? juce::String::fromUTF8(query.genre.c_str())
                           : tr("Filtros y orden"));
    favorite.setButtonText(track && track->favorite ? tr("Quitar favorita") : tr("Favorita"));
    search.setTextToShowWhenEmpty(temporary ? tr("Buscar por nombre")
                                  : docked  ? tr("Buscar título, artista o álbum")
                                            : tr("Buscar pistas, artistas y más"),
                                  style::kSecondary);
    if (layoutChanged || noticeLayoutChanged)
        resized();
    updateReanalysis();
    updateWheel();
}

void TrackBrowser::paint(juce::Graphics &graphics)
{
    graphics.fillAll(style::kWell);
    paintReanalysis(graphics);
    if (docked)
    {
        graphics.setColour(style::kDeck);
        graphics.fillRect(0, 0, getWidth(), std::max(0, search.getBottom() + 6));
        graphics.setColour(style::kRule);
        graphics.fillRect(0, 0, getWidth(), 1);
        return;
    }
    const auto footerHeight = expanded() ? 84 : getHeight();
    const auto progressHeight = reanalysisLabel.isVisible() ? 24 : 0;
    const auto top = getHeight() - footerHeight - progressHeight;
    graphics.setColour(style::kDeck);
    graphics.fillRect(0, top, getWidth(), std::min(footerHeight, 54));
    graphics.setColour(style::kRule);
    graphics.fillRect(0, top, getWidth(), 1);
    if (expanded())
        graphics.fillRect(0, getHeight() - 30 - progressHeight, getWidth(), 1);
}

void TrackBrowser::resized()
{
    if (docked)
        return resizedDocked();
    auto area = getLocalBounds();
    layoutReanalysis(area);
    const auto width = area.getWidth();
    const auto slim = width < 1130;
    const auto gutter = slim ? 12 : 16;
    if (expanded())
        notice.setBounds(area.removeFromBottom(30).reduced(gutter, 0));
    auto footer = area.removeFromBottom(expanded() ? 54 : 48).reduced(gutter, 7);
    lay(footer, folder, 91, false);
    lay(footer, toggle, 86);
    lay(footer, loadB, slim ? 86 : 91);
    lay(footer, loadA, slim ? 86 : 91);
    lay(footer, locate, 105);
    lay(footer, append, 123);
    lay(footer, removeMissing, 146);
    lay(footer, options, 100);
    lay(footer, favorite, 114);
    lay(footer, down, 57);
    lay(footer, up, 55);
    lay(footer, clearTone, 104);
    selection.setBounds(footer.reduced(6, 0));

    if (!expanded())
        return;
    sources.setBounds(area.removeFromLeft(slim ? 186 : width >= 1560 ? 260 : 224));
    auto toolbar = area.removeFromTop(slim ? 48 : 56).reduced(gutter, 5);
    lay(toolbar, savedSession, slim ? 128 : 139);
    lay(toolbar, manage, slim ? 104 : 134);
    lay(toolbar, filters, 74);
    lay(toolbar, fifthsToggle, 80);
    lay(toolbar, clearSearch, 63);
    lay(toolbar, heading, slim ? 110 : 154, false);
    lay(toolbar, historySelect, slim ? 112 : 148, false);
    lay(toolbar, historyToggle, 157);
    search.setBounds(toolbar.reduced(4, 3));
    if (previousPage.isVisible())
    {
        auto pagination = area.removeFromBottom(31).reduced(gutter, 0);
        lay(pagination, nextPage, 91);
        lay(pagination, previousPage, 84);
        count.setBounds(pagination);
    }
    else
    {
        auto countArea = notice.getBounds().removeFromRight(104);
        count.setBounds(countArea);
        notice.setBounds(notice.getBounds().withTrimmedRight(109));
    }
    layoutWheel(area);
    table.setBounds(area);
    empty.setBounds(area.reduced(15, 10));
}
} // namespace dj::ui
