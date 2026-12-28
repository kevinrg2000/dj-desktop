#pragma once
#include "SilentCabin.h"

#if JUCE_MAC
#include <CoreFoundation/CFRunLoop.h>
namespace dj::fixture
{
inline void flushMenuChoice()
{
    const auto dispatched = std::make_shared<bool>();
    check(juce::MessageManager::callAsync([dispatched] { *dispatched = true; }),
          "enqueue barrier after menu completion");
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (!*dispatched && std::chrono::steady_clock::now() < until)
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, .01, true);
    check(*dispatched, "dispatch native menu completion");
}

inline void secondaryClick(juce::TableListBox &table, int row, int modifiers, bool twice = false)
{
    auto *component = table.getComponentForRowNumber(row);
    check(component != nullptr, "visible JUCE table row");
    const auto now = juce::Time::getCurrentTime();
    constexpr juce::Point<float> where{20.F, 6.F};
    const juce::MouseEvent event{juce::Desktop::getInstance().getMainMouseSource(),
                                 where,
                                 juce::ModifierKeys{modifiers},
                                 0.F,
                                 0.F,
                                 0.F,
                                 0.F,
                                 0.F,
                                 component,
                                 component,
                                 now,
                                 where,
                                 now,
                                 twice ? 2 : 1,
                                 false};
    if (twice)
        component->mouseDoubleClick(event);
    else
    {
        component->mouseDown(event);
        component->mouseUp(event);
    }
}

inline void useTrackMenu(bool confirm, bool screenshot = false, int item = 1)
{
    auto *menu = juce::Component::getCurrentlyModalComponent();
    check(menu != nullptr && menu->getNumChildComponents() >= 1, "JUCE track popup visible");
    if (screenshot)
    {
        const auto folder =
            juce::File::getCurrentWorkingDirectory().getChildFile("reanalysis-screens");
        check(folder.createDirectory().wasOk(), "track popup screenshots folder");
        dj::fixture::capture(*menu, folder, "reanalizar-pista-menu");
    }
    for (int i = 0; confirm && i < item; ++i)
        check(menu->keyPressed({juce::KeyPress::downKey, {}, 0}), "select native popup item");
    check(
        menu->keyPressed({confirm ? juce::KeyPress::returnKey : juce::KeyPress::escapeKey, {}, 0}),
        "choose or dismiss the native track popup");
    flushMenuChoice();
}

} // namespace dj::fixture
#endif
