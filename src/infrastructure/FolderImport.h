#pragma once

#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace dj::library
{
// Owned by the worker. Keeps only explicit selections and the current iterator stack.
class FolderImport final
{
  public:
    explicit FolderImport(const std::string &absoluteUtf8Path);
    FolderImport(std::vector<std::string> folders, std::vector<std::string> files);

    // Cancellation ends the walk and discards the uncommitted routes from this call.
    auto next(const std::function<bool()> &cancelled) -> std::vector<std::string>;
    [[nodiscard]] auto done() const noexcept -> bool
    {
        return directories.empty() && roots.empty() && standalone.empty();
    }
    [[nodiscard]] auto skipped() const noexcept -> int { return errors; }

  private:
    using Paths = std::set<std::filesystem::path>;
    void queue(Paths &, const std::vector<std::string> &);
    void openRoot(const std::filesystem::path &);
    void visit(std::vector<std::string> &);
    void stop() noexcept;
    void open(const std::filesystem::path &path);
    void advance();
    void skip() noexcept;

    std::vector<std::filesystem::directory_iterator> directories;
    Paths roots, standalone;
    int errors{};
};
} // namespace dj::library
