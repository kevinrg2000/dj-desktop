#include "SilentCabin.h"

#include "app/ClipStudio.h"
#include "infrastructure/ClipStore.h"

namespace
{
using namespace dj;
using namespace dj::fixture;

struct BankWorkspace
{
    juce::File folder = juce::File::getCurrentWorkingDirectory().getNonexistentChildFile(
        "bank-history", juce::String{});

    BankWorkspace() { check(folder.createDirectory().wasOk(), "bank history workspace"); }
    ~BankWorkspace() { folder.deleteRecursively(); }

    auto path() const -> std::filesystem::path
    {
#if JUCE_WINDOWS
        return folder.getFullPathName().toWideCharPointer();
#else
        return folder.getFullPathName().toRawUTF8();
#endif
    }
};

struct BankCabin
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hardware = backend->hw;
    app::Session session{std::move(backend)};
    app::ClipStudio studio;

    explicit BankCabin(const std::filesystem::path &path) : studio(session, path)
    {
        settle();
        check(studio.ready(), "bank opened");
    }

    auto settle() -> app::ViewState
    {
        return waitFor(
            &hardware, session,
            [&](const auto &view)
            {
                studio.update(view);
                return !studio.busy() && !view.tracks[0].loading &&
                       !view.engine.decks[0].commandPending;
            },
            "settle clip worker");
    }
};

auto seed(const std::filesystem::path &path) -> std::vector<std::filesystem::path>
{
    clips::ClipStore store(path);
    clips::Project project{"bank-history", "Selección", 12000, {}, {}};
    std::vector<std::filesystem::path> files;
    constexpr int kRate = 48000, kFrames = 6000;
    for (const std::string id : {"first", "second", "third"})
    {
        files.push_back(
            store.write(id, {kRate, std::vector<float>(kFrames), std::vector<float>(kFrames)}));
        project.clips.push_back({id, id, 0, 1, kRate, kFrames, 1});
    }
    project.parts = {{0, 0, 0, 0, 1}, {2, 0, 1, 0, 1}};
    project.others = {{1, "Parte", 1, {100, 100, 100, 100}, {}, {{1, 0, 0, 0, 1}}}};
    project.sequence = {0, 1};
    store.save(project);
    return files;
}

void rollback(BankCabin &cabin, const std::filesystem::path &path)
{
    auto db = library::sql::open(path / "clips.sqlite3");
    library::sql::execute(db.get(), "CREATE TRIGGER fixture_block BEFORE DELETE ON recordings "
                                    "BEGIN SELECT RAISE(ABORT, 'fixture'); END");
    auto &studio = cabin.studio;
    check(studio.removeClips(std::array{0, 1}, true), "schedule a transaction that fails");
    cabin.settle();
    check(studio.project().clips.size() == 3 && studio.project().parts.size() == 2 &&
              studio.project().others.front().parts.size() == 1 && !studio.canUndo() &&
              studio.wave(2) != nullptr,
          "failed save does not publish a bank, remap waves or commit history");
    library::sql::execute(db.get(), "DROP TRIGGER fixture_block");
}

void capture(BankCabin &cabin, const app::SoundSource &source, const char *name)
{
    auto &studio = cabin.studio;
    const auto count = studio.project().clips.size();
    check(studio.saveSound(name, 1, source).isEmpty(), "capture silence during edit history");
    cabin.settle();
    check(studio.project().clips.size() == count + 1 &&
              studio.project().clips.back().name == name && studio.wave(static_cast<int>(count)),
          "publish newly captured silence");
}

void history(BankCabin &cabin, const juce::File &silence)
{
    auto &studio = cabin.studio;
    check(!studio.removeClips(std::array{1}) && !studio.canUndo(),
          "protect a clip used only in another pattern");
    check(!studio.removeClips(std::array{-1}, true) && !studio.removeClips(std::array{0, 0}, true),
          "reject invalid or repeated bank indices");
    const auto *firstWave = studio.wave(0);
    const auto *survivorWave = studio.wave(2);
    check(firstWave && survivorWave, "initial waveforms available");

    check(studio.removeClips(std::array{0, 1}, true), "delete two clips and their occurrences");
    cabin.settle();
    check(studio.project().clips.size() == 1 && studio.project().parts.size() == 1 &&
              studio.project().parts.front().clip == 0 &&
              studio.project().others.front().parts.empty() && studio.wave(0) == survivorWave,
          "remap occurrences and waveform by clip identity");

    const auto generation = cabin.session.load(audio::Deck::a, silence);
    const auto view = cabin.settle();
    check(generation != 0 && view.engine.decks[0].state == audio::State::ready,
          "load silent source");
    const app::SoundSource source{audio::Deck::a, generation, view.engine.decks[0].positionSeconds};
    capture(cabin, source, "Toma nueva");
    const auto *newWave = studio.wave(1);
    studio.undo();
    cabin.settle();
    check(studio.project().clips.size() == 4 && studio.project().parts.size() == 2 &&
              studio.project().others.front().parts.size() == 1 &&
              studio.project().parts.back().clip == 2 && studio.wave(0) == firstWave &&
              studio.wave(2) == survivorWave && studio.wave(3) == newWave,
          "undo restores deleted clips and keeps later capture");
    capture(cabin, source, "Toma posterior");
    const auto *laterWave = studio.wave(4);
    studio.redo();
    cabin.settle();
    check(studio.project().clips.size() == 3 && studio.project().parts.front().clip == 0 &&
              studio.wave(0) == survivorWave && studio.wave(1) == newWave &&
              studio.wave(2) == laterWave && studio.project().clips.back().name == "Toma posterior",
          "redo removes original selection and preserves both subsequent captures");
}
void noteHistory(BankCabin &cabin, const std::filesystem::path &path)
{
    auto &studio = cabin.studio;
    auto project = studio.project();
    project.laneNames = {"Platillos", "Voz", "Bajo", "Percusión"};
    project.parts.front().semitones = -12;
    project.others.front().parts.front().semitones = 12;
    check(studio.edit(std::move(project)), "save labels and note edits");
    cabin.settle();
    check(!studio.setRootNote(0, 11) && !studio.setRootNote(1, 116) &&
              !studio.setRootNote(-1, 60) && !studio.setRootNote(0, 128),
          "reject references outside the range of notes in all patterns");
    auto db = library::sql::open(path / "clips.sqlite3");
    library::sql::execute(db.get(), "CREATE TRIGGER reject_note BEFORE DELETE ON recordings "
                                    "BEGIN SELECT RAISE(ABORT, 'fixture'); END");
    check(studio.setRootNote(0, 52), "submit reference update");
    cabin.settle();
    check(studio.project().clips[0].rootNote == 60, "failed reference save retains previous value");
    library::sql::execute(db.get(), "DROP TRIGGER reject_note");
    const auto *wave = studio.wave(0);
    check(studio.setRootNote(0, 52), "retry reference update");
    cabin.settle();
    check(studio.project().clips[0].rootNote == 52 && studio.wave(0) == wave,
          "reference updates do not replace take data");
    studio.undo();
    cabin.settle();
    check(studio.project().clips[0].rootNote == 60 && studio.project().parts[0].semitones == -12,
          "undo only reference");
    studio.redo();
    cabin.settle();
    check(studio.project().clips[0].rootNote == 52, "redo reference");
}

void noteDestinations(BankCabin &cabin, const std::filesystem::path &path)
{
    auto &studio = cabin.studio;
    check(studio.project().laneNames[2] == "Bajo" && studio.project().clips[0].rootNote == 52 &&
              studio.project().parts[0].semitones == -12 &&
              studio.project().others[0].parts[0].semitones == 12,
          "reopen note edit");
    std::unique_ptr<audio::Track> sample;
    check(studio.renderSampler(1, 1, false, [&](auto result, auto) { sample = std::move(result); }),
          "render pitched silent sample");
    cabin.settle();
    check(sample && sample->left.size() == 96000 &&
              std::ranges::all_of(sample->left, [](float value) { return value == 0.0F; }),
          "sampler preserves silence and bar duration");
    const auto target = path / "silence.wav";
    studio.exportWav(target, 1, 1, false);
    cabin.settle();
    check(std::filesystem::file_size(target) > 96000, "export pitched bar");
    studio.send(audio::Deck::a, 1, 1);
    const auto a = cabin.settle().engine.decks[0];
    check(a.state == audio::State::paused && a.durationSeconds == 2.0 && !a.playRequested,
          "send active piano pattern to A without autoplay");
    studio.send(audio::Deck::a, 1, 1);
    check(!studio.busy(), "protect occupied deck");
    studio.send(audio::Deck::b, 9, 9, true);
    const auto b = cabin.settle().engine.decks[1];
    check(b.state == audio::State::paused && b.durationSeconds == 2.0 && !b.playRequested,
          "send inactive pattern from sequence to B without autoplay");
}

void verifyNoteProject()
{
    const BankWorkspace box;
    const auto files = seed(box.path());
    {
        BankCabin cabin(box.path());
        noteHistory(cabin, box.path());
    }
    {
        BankCabin reopened(box.path());
        noteDestinations(reopened, box.path());
    }
    check(std::filesystem::remove(files.front()), "disconnect test recording");
    BankCabin missing(box.path());
    check(!missing.studio.wave(0) && !missing.studio.renderSampler(1, 1, false, [](auto, auto) {}),
          "refuse rendering a missing piano source");
    std::cout << "PASS: piano reference rollback, undo, reopen, sampler, export and paused A/B\n";
}
} // namespace

void checkBankHistory()
{
    verifyNoteProject();
    const BankWorkspace box;
    const SilentFile source(box.folder, "Original silencio", 48000, 16);
    const auto files = seed(box.path());
    {
        BankCabin cabin(box.path());
        rollback(cabin, box.path());
        history(cabin, source.file);
    }
    BankCabin reopened(box.path());
    const auto &studio = reopened.studio;
    check(studio.project().clips.size() == 3 && studio.project().clips.front().id == "third" &&
              studio.project().clips.back().name == "Toma posterior" && studio.wave(0) &&
              studio.wave(1) && studio.wave(2),
          "reopen the persisted bank and remapped project");
    check(source.file.existsAsFile() &&
              std::ranges::all_of(files, [](const auto &path)
                                  { return std::filesystem::is_regular_file(path); }),
          "all take WAVs and source file survive removal and redo");
    std::cout << "PASS: protected bank removal, transaction rollback, waves and capture history\n";
}
