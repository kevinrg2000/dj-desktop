#include "features/library/TrackBrowser.h"

#include "app/Text.h"
#include "features/library/BrowserDialog.h"

#include <algorithm>
#include <utility>

namespace dj::ui
{
namespace
{
auto text(const std::string &s) -> juce::String { return juce::String::fromUTF8(s.c_str()); }

auto positionText(double value) -> juce::String
{
    const auto seconds = static_cast<int>(std::clamp(value, 0.0, 360000.0));
    return juce::String{seconds / 60} + ":" + juce::String{seconds % 60}.paddedLeft('0', 2);
}
} // namespace

void TrackBrowser::openPicker(juce::String title, const juce::File &start, int flags,
                              juce::String pattern,
                              std::function<void(std::vector<juce::File>)> selected)
{
    if (chooser)
        return;
    pickerAction = std::move(selected);
    chooser = std::make_unique<juce::FileChooser>(title, start, pattern, true, false, this);
    const SafePointer<TrackBrowser> safe{this};
    chooser->launchAsync(flags,
                         [safe](const juce::FileChooser &dialog)
                         {
                             if (!safe)
                                 return;
                             const auto &results = dialog.getResults();
                             safe->pickedFiles.assign(results.begin(), results.end());
                             juce::MessageManager::callAsync(
                                 [safe]
                                 {
                                     if (!safe)
                                         return;
                                     auto files = std::exchange(safe->pickedFiles, {});
                                     auto action = std::exchange(safe->pickerAction, {});
                                     safe->chooser.reset();
                                     if (!files.empty() && action)
                                         action(std::move(files));
                                 });
                         });
}

void TrackBrowser::chooseFolder()
{
    openPicker(tr("Elige una o varias carpetas"), activeFolder,
               juce::FileBrowserComponent::openMode |
                   juce::FileBrowserComponent::canSelectDirectories |
                   juce::FileBrowserComponent::canSelectMultipleItems,
               {}, [this](std::vector<juce::File> picked) { openItems(std::move(picked)); });
}

void TrackBrowser::filterMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, tr("Solo disponibles"), source.kind != Origin::temporary && !query.issues,
                 query.available);
    menu.addItem(9, tr("Género…"),
                 source.kind != Origin::temporary &&
                     (!libraryModel.sources.genres.empty() || !query.genre.empty()),
                 !query.genre.empty());
    menu.addSeparator();
    const std::array orders{tr("Título"), tr("Artista"), tr("Duración"), tr("Fecha de alta")};
    const bool orderable =
        source.kind != Origin::temporary && source.kind != Origin::history && query.playlist == 0;
    for (std::size_t i = 0; i < orders.size(); ++i)
        menu.addItem(static_cast<int>(i) + 2, orders[i], orderable,
                     orderable && static_cast<std::size_t>(query.sort) == i);
    menu.addSeparator();
    menu.addItem(21, tr("Nueva lista inteligente…"), libraryModel.ready && !smartDialog);
    if (source.kind == Origin::smart)
    {
        menu.addItem(22, tr("Editar esta lista…"), libraryModel.ready && !smartDialog);
        menu.addItem(23, tr("Borrar esta lista…"), libraryModel.ready && !smartErase);
    }
    menu.addItem(8, tr("Guardar archivos elegidos…"),
                 libraryModel.ready && !libraryModel.importing);
    menu.addItem(6, tr("Actualizar disponibilidad"), libraryModel.ready);
    menu.addItem(7, tr("Vaciar biblioteca…"),
                 libraryModel.ready &&
                     (libraryModel.sources.total > 0 || !libraryModel.sources.lists.empty() ||
                      !libraryModel.sources.smartLists.empty() ||
                      !libraryModel.sources.history.empty()));
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(filters),
                       [safe = SafePointer<TrackBrowser>{this}, origin = source](int choice)
                       {
                           if (!safe || choice == 0)
                               return;
                           if (choice == 21)
                               return safe->editSmartList(false);
                           if (safe->source != origin)
                               return;
                           if (choice == 22)
                               return safe->editSmartList(true);
                           if (choice == 23)
                               return safe->eraseSmartList();
                           if (choice == 8)
                               return safe->chooseFiles();
                           if (choice == 9)
                               return safe->genreMenu();
                           if (choice == 6)
                               return safe->libraryModel.refresh();
                           if (choice == 7)
                               return browserDialog::confirm(
                                   *safe, tr("Vaciar biblioteca"),
                                   tr("Se borrarán referencias, listas, reglas, cola, historiales "
                                      "y última sesión. "
                                      "Los archivos y los decks actuales se conservan."),
                                   tr("Vaciar biblioteca"),
                                   [safe]
                                   {
                                       if (safe)
                                           safe->libraryModel.clear();
                                   });
                           if (choice == 1)
                               safe->query.available = !safe->query.available;
                           else
                               return safe->sortRows(static_cast<library::Sort>(choice - 2), false);
                           safe->searchPage();
                       });
}

void TrackBrowser::namePlaylist(bool rename)
{
    if (!libraryModel.ready)
        return;
    const auto id = rename ? source.id : 0;
    browserDialog::text(*this, rename ? tr("Renombrar lista") : tr("Nueva lista"),
                        tr("Elige un nombre para tu lista manual."),
                        rename ? sourceTitle() : juce::String{},
                        [safe = SafePointer<TrackBrowser>{this}, id](juce::String name)
                        {
                            if (!safe)
                                return;
                            if (id)
                                safe->libraryModel.rename(id, name);
                            else
                                safe->libraryModel.create(name);
                        });
}

void TrackBrowser::manageSource()
{
    if (libraryModel.importing || analysisBusy())
    {
        folderAnalysis.cancelSelection();
        if (libraryModel.importing || catalogBusy())
            libraryModel.cancel();
        return updateFooter();
    }
    if (source.kind == Origin::temporary)
        return confirmImport(true);
    if (source.kind != Origin::playlist || !libraryModel.ready)
        return;
    juce::PopupMenu menu;
    menu.addItem(1, tr("Renombrar lista…"));
    menu.addItem(2, tr("Eliminar lista…"));
    const auto id = source.id;
    menu.showMenuAsync(
        juce::PopupMenu::Options{}.withTargetComponent(manage.isShowing() ? manage : options),
        [safe = SafePointer<TrackBrowser>{this}, id](int choice)
        {
            if (!safe || safe->source.id != id)
                return;
            if (choice == 1)
                return safe->namePlaylist(true);
            if (choice == 2)
                browserDialog::confirm(*safe, tr("Eliminar lista"),
                                       safe->sourceTitle() + ". " +
                                           tr("Se quitará la lista y sus apariciones. "
                                              "Las pistas seguirán en la biblioteca."),
                                       tr("Eliminar lista"),
                                       [safe, id]
                                       {
                                           if (!safe)
                                               return;
                                           safe->libraryModel.erase(id);
                                           safe->source = {};
                                           safe->query.playlist = 0;
                                           safe->searchPage();
                                       });
        });
}

void TrackBrowser::addToList()
{
    if (source.kind == Origin::temporary)
        return confirmImport(false);
    const auto *track = selectedTrack();
    if (!track || libraryModel.sources.lists.empty())
        return;
    juce::StringArray names;
    std::vector<library::Id> ids;
    for (const auto &list : libraryModel.sources.lists)
    {
        ids.push_back(list.id);
        names.add(text(list.name));
    }
    browserDialog::choose(
        *this, tr("Añadir a lista"),
        tr("Selecciona la lista de destino. Una pista puede aparecer varias veces."),
        std::move(names),
        [safe = SafePointer<TrackBrowser>{this}, trackId = track->id,
         ids = std::move(ids)](int index)
        {
            if (safe && juce::isPositiveAndBelow(index, static_cast<int>(ids.size())))
                safe->libraryModel.append(ids[static_cast<std::size_t>(index)], trackId);
        });
}

void TrackBrowser::locateTrack()
{
    const auto *track = selectedTrack();
    if (!track || selectedProtected())
        return;
    const auto original = juce::File{text(track->path)};
    openPicker(tr("Selecciona el archivo original"), original,
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               "*.wav;*.mp3;*.m4a;*.flac",
               [safe = SafePointer<TrackBrowser>{this}, prior = *track,
                original](std::vector<juce::File> files)
               {
                   if (!safe)
                       return;
                   const auto &file = files.front();
                   const auto detail = tr("Referencia") + ": " + original.getFileName() + "\n" +
                                       tr("Archivo elegido") + ": " + file.getFileName() + "\n" +
                                       tr("Solo se actualizará si coincide con la referencia.");
                   browserDialog::confirm(*safe, tr("Localizar pista"), detail,
                                          tr("Comprobar y localizar"),
                                          [safe, prior, file]
                                          {
                                              if (safe)
                                                  safe->libraryModel.relink(prior, file);
                                          });
               });
}

void TrackBrowser::sessionMenu()
{
    if (!libraryModel.ready)
        return;
    libraryModel.beginSessionReview();
    const auto &saved = libraryModel.sources.saved;
    const auto exists = saved[0].has_value() || saved[1].has_value();
    juce::PopupMenu menu;
    menu.addItem(1, tr("Revisar y restaurar en pausa…"), exists);
    menu.addItem(2, tr("Guardar sesión actual…"));
    menu.addItem(3, tr("Eliminar sesión…"), exists);
    menu.showMenuAsync(
        juce::PopupMenu::Options{}.withTargetComponent(savedSession.isShowing() ? savedSession
                                                                                : options),
        [safe = SafePointer<TrackBrowser>{this}](int choice)
        {
            if (!safe)
                return;
            if (choice == 1 || choice == 2)
                return safe->reviewSession(choice == 1);
            if (choice == 3)
                browserDialog::confirm(
                    *safe, tr("Eliminar sesión guardada"),
                    tr("Volverás a abrir sin una sesión guardada. La cabina actual se conserva."),
                    tr("Eliminar sesión"),
                    [safe]
                    {
                        if (safe)
                            safe->libraryModel.forget();
                    });
        });
}

void TrackBrowser::reviewSession(bool restore)
{
    const auto &saved = libraryModel.sources.saved;
    const auto exists = saved[0].has_value() || saved[1].has_value();
    auto labels = libraryModel.names;
    auto enabled = restore ? libraryModel.canRestore : libraryModel.canSave;
    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        if (restore)
        {
            if (saved[i])
            {
                const auto &item = *saved[i];
                const auto name = item.track.title.empty()
                                      ? juce::File{text(item.track.path)}.getFileName()
                                      : text(item.track.title);
                const auto position =
                    item.rate > 0.0 ? static_cast<double>(item.frame) / item.rate : 0.0;
                labels[i] = name + tr(" · ") + positionText(position);
            }
            else
                labels[i] = tr("Sin pista guardada");
        }
        else
            labels[i] = labels[i].isEmpty()
                            ? tr("No hay pista de biblioteca")
                            : labels[i] + tr(" · ") + positionText(libraryModel.positions[i]);
        if (!enabled[i] && restore && saved[i])
            labels[i] += tr(" · No disponible o deck ocupado");
    }
    const auto message = restore  ? tr("Elige los decks vacíos que quieres restaurar. "
                                        "Las pistas quedarán en pausa.")
                         : exists ? tr("Marca los decks para sustituir la sesión anterior.")
                                  : tr("Marca los decks de biblioteca que quieres guardar.");
    browserDialog::decks(*this, restore ? tr("Última sesión") : tr("Guardar sesión actual"),
                         message,
                         restore  ? tr("Restaurar en pausa")
                         : exists ? tr("Reemplazar sesión")
                                  : tr("Guardar sesión"),
                         labels, enabled,
                         [safe = SafePointer<TrackBrowser>{this}, restore](bool a, bool b)
                         {
                             if (!safe)
                                 return;
                             if (restore)
                                 safe->libraryModel.restore(a, b);
                             else
                                 safe->libraryModel.save(a, b);
                         });
}
} // namespace dj::ui
