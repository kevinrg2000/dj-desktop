#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace dj::io
{
struct RecoveryInfo
{
    std::string id;
    std::uint64_t part{}, frames{};
    unsigned rate{};
};

class MasterWriter final
{
  public:
    static constexpr std::uint64_t maxPartBytes = (1ULL << 31) - 1;
    MasterWriter(std::filesystem::path folder, unsigned rate, std::uint64_t maxBytes = maxPartBytes,
                 std::string requestedId = {});
    ~MasterWriter();
    MasterWriter(const MasterWriter &) = delete;
    auto operator=(const MasterWriter &) -> MasterWriter & = delete;

    void append(std::span<const float> left, std::span<const float> right);
    void checkpoint();
    void close();
    void abort() noexcept;
    [[nodiscard]] auto id() const noexcept -> const std::string &;
    [[nodiscard]] auto confirmedFrames() const noexcept -> std::uint64_t;
    [[nodiscard]] auto cleanupFailed() const noexcept -> bool;
    [[nodiscard]] auto published() const noexcept -> const std::vector<std::filesystem::path> &;

    // Explicit, offline recovery. Destination must not exist. Source is read only.
    static auto inspect(const std::filesystem::path &journal) -> RecoveryInfo;
    static auto recover(const std::filesystem::path &journal,
                        const std::filesystem::path &destination) -> std::uint64_t;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace dj::io
