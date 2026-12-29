#include "SilentCabin.h"
#include "app/EffectMemories.h"

#include <filesystem>
#include <limits>

namespace
{
using dj::app::EffectMemories;
using dj::app::EffectMemory;
using dj::audio::Effect;
using dj::fixture::check;
namespace fs = std::filesystem;

constexpr EffectMemory kEcho{Effect::echo, .5F, .4F};
constexpr EffectMemory kReverb{Effect::reverb, 2.F, .25F};
constexpr EffectMemory kFlanger{Effect::flanger, 8.F, 0.F};

struct Scratch
{
    juce::File folder =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("fx-memory-check", {});

    Scratch() { check(folder.createDirectory().wasOk(), "create isolated FX memory directory"); }
    ~Scratch() { folder.deleteRecursively(); }

    [[nodiscard]] auto preferences() const -> juce::File
    {
        return folder.getChildFile("simulated-output.json");
    }

    [[nodiscard]] auto slot(unsigned index) const -> juce::File
    {
        return folder.getChildFile("fx-memory-" + juce::String(index + 1) + "-v1.txt");
    }
};

void settle(EffectMemories &memories)
{
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (memories.busy() && std::chrono::steady_clock::now() < until)
    {
        memories.poll();
        std::this_thread::yield();
    }
    check(!memories.busy(), "FX storage publishes after file operation");
}

void checkValidation()
{
    EffectMemories memory(juce::File{});
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    check(!memory.save(4, kEcho) && !memory.get(4) && !memory.retry(4) && !memory.unavailable(4) &&
              !memory.erase(4),
          "only four memory slots");
    check(!memory.save(0, {Effect::echo, nan, 0.F}) && !memory.save(0, {Effect::echo, -1.F, 0.F}) &&
              !memory.save(0, {Effect::echo, 9.F, 0.F}) &&
              !memory.save(0, {Effect::echo, .03125F, 0.F}) &&
              !memory.save(0, {Effect::echo, 1.F, nan}) &&
              !memory.save(0, {Effect::echo, 1.F, -.1F}) &&
              !memory.save(0, {Effect::echo, 1.F, 1.01F}),
          "reject malformed FX values");
    check(memory.save(0, {Effect::phaser, .0625F, 1.F}) && !memory.busy() && memory.get(0) &&
              !memory.get(1) && memory.erase(0) && !memory.get(0),
          "in-memory storage uses the same values and slots");
}

void checkPersistence(Scratch &scratch)
{
    constexpr EffectMemory precision{Effect::highPass, 1.00000012F, .401227861F};
    {
        EffectMemories memories(scratch.preferences());
        check(memories.busy() && !memories.save(1, kEcho),
              "startup serialization rejects overlapping write");
        settle(memories);
        for (unsigned i = 0; i < 4; ++i)
            check(!memories.get(i) && !memories.unavailable(i), "all four slots start empty");

        check(memories.save(1, kEcho) && !memories.get(1) && !memories.save(2, kReverb),
              "pending write leaves confirmed value unchanged");
        settle(memories);
        check(memories.get(1) == kEcho && memories.save(0, precision), "commit only selected slot");
        settle(memories);
        check(memories.get(0) == precision && memories.save(3, kFlanger),
              "each memory retains its own parameters");
        settle(memories);
    }
    {
        EffectMemories memories(scratch.preferences());
        settle(memories);
        check(memories.get(0) == precision && memories.get(1) == kEcho && !memories.get(2) &&
                  memories.get(3) == kFlanger,
              "reopening retains exact float values and separate slots");
        check(memories.save(1, kReverb) && memories.get(1) == kEcho,
              "replacement remains pending until confirmed");
        settle(memories);
        check(memories.get(1) == kReverb && memories.erase(3) && memories.get(3) == kFlanger,
              "erase remains pending until confirmed");
        settle(memories);
        check(!memories.get(3) && !scratch.slot(3).exists(),
              "erase persists without removing sibling slots");
    }
}

void checkRecovery(Scratch &scratch)
{
    const auto file = scratch.slot(1);
    const auto bytes = file.loadFileAsString();
    check(file.replaceWithText("dj-fx-v2 reverb 2 0.25\n"), "inject unsupported version");
    EffectMemories memories(scratch.preferences());
    settle(memories);
    check(!memories.get(1) && memories.unavailable(1) && memories.get(0) &&
              !memories.save(1, kEcho) && !memories.erase(1),
          "bad slot stays isolated and protected");
    check(file.replaceWithText("dj-fx-v1 unknown-effect 2 0.25\n", false, false, "\n") &&
              memories.retry(1),
          "explicit retry rejects an unknown effect identifier");
    settle(memories);
    check(memories.unavailable(1) && memories.status().isNotEmpty(), "retry keeps damage visible");

    check(file.replaceWithData(bytes.toRawUTF8(), bytes.getNumBytesAsUTF8()) && memories.retry(1),
          "repair slot outside the worker");
    settle(memories);
    check(memories.get(1) == kReverb && !memories.unavailable(1),
          "retry restores repaired slot without reopening");

    check(file.deleteFile() && file.createDirectory().wasOk(), "force invalid target");
    check(memories.save(1, kEcho), "start save with unavailable destination");
    settle(memories);
    check(memories.get(1) == kReverb && memories.status().isNotEmpty() && file.isDirectory(),
          "failed save leaves confirmed value and target intact");
    check(memories.erase(1), "start an erase with invalid target");
    settle(memories);
    check(memories.get(1) == kReverb && file.isDirectory(), "failed erase preserves memory");
    check(file.deleteFile() && file.replaceWithData(bytes.toRawUTF8(), bytes.getNumBytesAsUTF8()),
          "restore regular FX file");
}

void checkSymlink(Scratch &scratch)
{
#if JUCE_WINDOWS
    static_cast<void>(scratch);
#else
    const auto target = scratch.slot(1);
    const auto link = scratch.slot(2);
    const auto original = target.loadFileAsString();
    fs::create_symlink(fs::path(target.getFullPathName().toStdString()),
                       fs::path(link.getFullPathName().toStdString()));
    EffectMemories memories(scratch.preferences());
    settle(memories);
    check(memories.unavailable(2) && !memories.get(2), "FX memory never follows a link");
    check(!memories.save(2, kFlanger) && !memories.erase(2) && link.isSymbolicLink() &&
              target.loadFileAsString() == original,
          "FX save and erase cannot touch linked file");
#endif
}
} // namespace

void checkEffectMemories()
{
    checkValidation();
    Scratch scratch;
    checkPersistence(scratch);
    checkRecovery(scratch);
    checkSymlink(scratch);
    check(!scratch.preferences().exists(), "only FX memory files are written");
    std::cout << "PASS: four FX memories, exact values, asynchronous writes, corruption, retry and "
                 "links\n";
}
