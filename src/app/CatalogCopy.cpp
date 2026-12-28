#include "infrastructure/SettingsCopy.h"
#include "infrastructure/catalog/Sqlite.h"

#include <filesystem>
#include <iostream>
#include <span>
#include <stdexcept>

namespace
{
template <typename Char> auto run(std::span<Char *> args) -> int
{
    const bool settings = args.size() > 1 && std::filesystem::path{args[1]} == "--settings";
    if (args.size() != (settings ? 4U : 3U))
    {
        std::cerr << "Uso: dj_catalog_copy <catalogo.sqlite3> <carpeta-nueva>\n"
                     "     dj_catalog_copy --settings <Settings> <carpeta-nueva>\n";
        return 2;
    }
    try
    {
        if (settings)
        {
            dj::io::copySettings(std::filesystem::path{args[2]}, std::filesystem::path{args[3]});
            std::cout << "Copia de ajustes y marcas disponibles verificada. "
                         "No se incluyeron salidas, MIDI ni audio.\n";
            return 0;
        }
        dj::library::sql::copyCatalog(std::filesystem::path{args[1]},
                                      std::filesystem::path{args[2]});
        std::cout << "Catálogo verificado en la carpeta nueva. No se copiaron archivos de audio.\n";
        return 0;
    }
    catch (const std::filesystem::filesystem_error &)
    {
        std::cerr << "Comprueba las carpetas, sus permisos y el espacio libre.\n";
    }
    catch (const std::runtime_error &error)
    {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
} // namespace

#ifdef _WIN32
auto wmain(int argc, wchar_t **argv) -> int
#else
auto main(int argc, char **argv) -> int
#endif
{
    return run(std::span{argv, static_cast<std::size_t>(argc)});
}
