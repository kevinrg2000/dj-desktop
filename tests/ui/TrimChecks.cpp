#include "SilentCabin.h"

#include "app/ClipStudio.h"
#include "features/clips/ClipTimeline.h"
#include "infrastructure/ClipStore.h"

namespace
{
using namespace dj;
using dj::fixture::check;

constexpr clips::Part kFirst{0, 0, 4, 0, 2}, kInitial{0, 0, 8, 4, 12, 82}, kLast{0, 0, 24, 0, 2};

class TrimFixture
{
  public:
    TrimFixture()
    {
        check(folder.createDirectory().wasOk(), "trim scratch folder");
#if JUCE_WINDOWS
        const std::filesystem::path path{folder.getFullPathName().toWideCharPointer()};
#else
        const std::filesystem::path path{folder.getFullPathName().toRawUTF8()};
#endif
        {
            constexpr int kRate = 48000, kFrames = 192000;
            clips::ClipStore store(path);
            static_cast<void>(store.write(
                "take", {kRate, std::vector<float>(kFrames), std::vector<float>(kFrames)}));
            clips::Project project{"trim-grid", "Recortes", 12000, {}, {kFirst, kInitial, kLast}};
            project.clips = {{"take", "Silencio", 0, 2, kRate, kFrames}};
            store.save(project);
        }
        studio = std::make_unique<app::ClipStudio>(session, path);
        settle();
        line = std::make_unique<ui::ClipTimeline>(*studio);
        line->setSize(1140, 220);
        line->setSnap(2);
    }

    ~TrimFixture()
    {
        line.reset();
        studio.reset();
        folder.deleteRecursively();
    }

    void settle()
    {
        fixture::waitFor(
            nullptr, session,
            [this](const auto &view)
            {
                studio->update(view);
                return !studio->busy();
            },
            "wait for trim transaction");
        if (line)
            line->updateProject(false);
    }

    auto point(int tick, float inside = 0.F) const -> juce::Point<float>
    {
        const auto visible = line->visibleBar();
        const auto start = visible ? (visible - 1) * clips::kBar : 0;
        const auto ticks = visible ? clips::kBar : studio->project().bars * clips::kBar;
        const auto width = static_cast<float>(line->getWidth() - 114);
        return {111.F + static_cast<float>(tick - start) * width / static_cast<float>(ticks) +
                    inside,
                46.F};
    }

    void drag(juce::Point<float> from, juce::Point<float> to, bool cancel = false, int mods = 0)
    {
        auto &component = static_cast<juce::Component &>(*line);
        const auto now = juce::Time::getCurrentTime();
        const auto flags = juce::ModifierKeys{juce::ModifierKeys::leftButtonModifier | mods};
        const auto event = [&](juce::Point<float> here, bool moved)
        {
            return juce::MouseEvent{juce::Desktop::getInstance().getMainMouseSource(),
                                    here,
                                    flags,
                                    0,
                                    0,
                                    0,
                                    0,
                                    0,
                                    &component,
                                    &component,
                                    now,
                                    from,
                                    now,
                                    1,
                                    moved};
        };
        component.mouseDown(event(from, false));
        component.mouseDrag(event(to, from != to));
        if (cancel)
            check(component.keyPressed(juce::KeyPress{juce::KeyPress::escapeKey}),
                  "Escape cancels edge gesture");
        component.mouseUp(event(to, from != to));
    }

    void expect(clips::Part part, const char *action) const
    {
        check(studio->project().parts == std::vector{kFirst, part, kLast} &&
                  studio->project().clips.size() == 1,
              action);
    }

    juce::File folder =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("trim-ui-test", "");
    app::Session session{std::make_unique<audio::test::TestBackend>()};
    std::unique_ptr<app::ClipStudio> studio;
    std::unique_ptr<ui::ClipTimeline> line;
};

void edges(TrimFixture &f)
{
    juce::String message;
    f.line->onPreview = [&](const juce::String &text, bool) { message = text; };
    f.drag(f.point(8, 2), f.point(0, 2), true);
    f.expect(kInitial, "Escape leaves both handles and the source unchanged");
    check(!f.studio->canUndo() && message.isEmpty(),
          "preview adds no history and clears on Escape");

    f.drag(f.point(8, 2), f.point(0, 2));
    f.settle();
    constexpr clips::Part kRecovered{0, 0, 6, 2, 14, 82};
    f.expect(kRecovered, "left edge extends to neighbor and restores sound at source offset");
    f.line->undo();
    f.settle();
    f.expect(kInitial, "one undo reverts the entire drag");
    f.line->redo();
    f.settle();
    f.expect(kRecovered, "redo restores the left boundary and original source");

    f.drag(f.point(6, 2), f.point(11, 4));
    f.settle();
    f.expect({0, 0, 12, 8, 8, 82}, "left edge snaps to a two-step division and keeps right fixed");
    f.drag(f.point(20, -2), f.point(59, -2));
    f.settle();
    f.expect({0, 0, 12, 8, 12, 82}, "right edge stops at the next clip");
    f.line->setSnap(1);
    f.drag(f.point(24, -2), f.point(0, -2));
    f.settle();
    f.expect({0, 0, 12, 8, 1, 82}, "right edge keeps one step and preserves left source offset");
    f.drag(f.point(12, 2), f.point(6, 2));
    f.settle();
    f.expect({0, 0, 6, 2, 7, 82}, "narrow appearance keeps a usable trim edge");
    f.line->onPreview = {};
}

void regression(TrimFixture &f)
{
    constexpr clips::Part kCurrent{0, 0, 6, 2, 7, 82};
    f.drag(f.point(9), f.point(9));
    f.drag(f.point(25), f.point(25), false, juce::ModifierKeys::shiftModifier);
    check(f.line->selectionCount() == 2, "shift selection includes both occurrences");
    f.drag(f.point(6, 2), f.point(8, 2));
    f.settle();
    check(f.studio->project().parts ==
              std::vector{kFirst, clips::Part{0, 0, 8, 2, 7, 82}, clips::Part{0, 0, 26, 0, 2}},
          "edge drag on selected group moves both and preserves their lengths");
    f.line->undo();
    f.settle();
    f.expect(kCurrent, "one undo reverses group move");
}
void sourceAndPatternBounds(TrimFixture &f)
{
    auto project = f.studio->project();
    project.bars = 3;
    project.parts = {{0, 0, 15, 2, 7, 75}, {0, 1, 40, 0, 5}};
    check(f.studio->edit(project), "place clips next to view and pattern edges");
    f.settle();
    f.line->setBar(1);
    f.drag(f.point(16, -2), f.point(14, -2));
    f.settle();
    const auto shifted = f.studio->project().parts.front();
    check(shifted.length == 7 && shifted.offset == 2,
          "the clipped right edge of a visible bar can move the clip but cannot trim it");
    f.line->setBar(0);
    f.drag(f.point(shifted.start, 2), f.point(0, 2));
    f.settle();
    const auto extended = f.studio->project().parts.front();
    check(extended.start == shifted.start - 2 && extended.offset == 0 && extended.length == 9,
          "left restoration stops at the first source sample");
    f.drag(f.point(extended.start + 9, -2), f.point(48, 34));
    f.settle();
    check(f.studio->project().parts.front().length == 32,
          "right restoration stops at the last source sample");

    const auto y = 95.F;
    auto from = f.point(45, -2);
    auto to = f.point(48, 34);
    from.y = to.y = y;
    f.drag(from, to);
    f.settle();
    check(f.studio->project().parts.back() == clips::Part{0, 1, 40, 0, 8},
          "right restoration stops at the end of the pattern");
}
} // namespace

void checkTrim()
{
    TrimFixture fixture;
    edges(fixture);
    regression(fixture);
    sourceAndPatternBounds(fixture);
    std::cout << "PASS: arrangement edge trim, grid and source bounds, cancel, history and group"
              << std::endl;
}
