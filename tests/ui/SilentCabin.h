#pragma once
#include "../audio/devices/TestBackend.h"
#include "app/Session.h"

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace dj::fixture
{
inline void check(bool condition, const char *action)
{
    if (!condition)
        throw std::runtime_error(action);
}

// Title checks compare the full name regardless of an asynchronous measurement.
// WheelChecks verifies the presence of the exact suffix on measured rows.
inline auto trackTitle(const juce::String &tooltip) -> juce::String
{
    const auto suffix = juce::String::fromUTF8(" · Analizada por DJ Desktop");
    return tooltip.endsWith(suffix) ? tooltip.dropLastCharacters(suffix.length()) : tooltip;
}

// This executable only reads fixture files it created itself.
struct Drag
{
    juce::Component &target;
    const juce::Time time = juce::Time::getCurrentTime();
    const juce::Point<float> start = target.getLocalBounds().getCentre().toFloat();

    [[nodiscard]] auto event(float dx, bool down) const -> juce::MouseEvent
    {
        const auto modifiers = down ? juce::ModifierKeys::leftButtonModifier : 0;
        return {juce::Desktop::getInstance().getMainMouseSource(),
                start.translated(dx, 0.0F),
                juce::ModifierKeys{modifiers},
                0,
                0,
                0,
                0,
                0,
                &target,
                &target,
                time,
                start,
                time,
                1,
                dx != 0.0F};
    }
};

struct SilentFile
{
    juce::File file;
    SilentFile(const juce::File &directory, const juce::String &name, int rate, short depth)
        : file(directory.getNonexistentChildFile(name, ".wav"))
    {
        juce::FileOutputStream stream(file);
        check(stream.openedOk(), "create fixture");
        const auto width = static_cast<short>(depth / 8);
        const int bytes = rate * width * 60;
        stream.write("RIFF", 4);
        stream.writeInt(36 + bytes);
        stream.write("WAVEfmt ", 8);
        stream.writeInt(16);
        stream.writeShort(1);
        stream.writeShort(1);
        stream.writeInt(rate);
        stream.writeInt(rate * width);
        stream.writeShort(width);
        stream.writeShort(depth);
        stream.write("data", 4);
        stream.writeInt(bytes);
        check(stream.writeRepeatedByte(0, static_cast<std::size_t>(bytes)), "write silence");
        stream.flush();
        check(stream.getStatus().wasOk(), "save fixture");
    }
    ~SilentFile() { file.deleteFile(); }
};

inline void renderSilentBlock(const audio::test::Hardware &hw)
{
    if (hw.callback == nullptr)
        throw std::runtime_error("simulated audio connection");
    std::array<float, 128> left{}, right{};
    std::array<float *, 2> out{left.data(), right.data()};
    hw.callback->audioDeviceIOCallbackWithContext(nullptr, 0, out.data(), 2, 128, {});
    const auto silent = [](float sample) { return sample == 0; };
    check(std::ranges::all_of(left, silent) && std::ranges::all_of(right, silent), "silent output");
}

auto waitFor(const audio::test::Hardware *hardware, app::Session &session, const auto &condition,
             const char *action) -> app::ViewState
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do
    {
        if (hardware)
            renderSilentBlock(*hardware);
        auto view = session.poll();
        if (condition(view))
            return view;
        std::this_thread::yield();
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error(action);
}

inline void capture(juce::Component &component, const juce::File &folder, const juce::String &name,
                    int scale = 1)
{
    const auto image = component.createComponentSnapshot(component.getLocalBounds(), true,
                                                         static_cast<float>(scale));
    check(image.isValid() && image.getWidth() == scale * component.getWidth() &&
              image.getHeight() == scale * component.getHeight(),
          "expected cabin dimensions");
    if (folder == juce::File{})
        return;
    auto dest = folder.getNonexistentChildFile(name, ".png");
    juce::FileOutputStream file(dest);
    check(file.openedOk() && juce::PNGImageFormat{}.writeImageToStream(image, file), "capture");
    std::cout << dest.getFileName() << " " << image.getWidth() << " x " << image.getHeight()
              << std::endl;
}
} // namespace dj::fixture
