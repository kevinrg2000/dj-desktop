#include "infrastructure/catalog/Sqlite.h"

#include <filesystem>
#include <iostream>
#include <span>
#include <stdexcept>

namespace
{
template <typename Char> auto run(std::span<Char *> args) -> int
{
    if (args.size() != 3)
    {
        std::cerr << "Uso: dj_catalog_copy <catalogo.sqlite3> <carpeta-nueva>\n";
        return 2;
    }
    try
    {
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
