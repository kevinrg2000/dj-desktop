#include "audio/devices/CallbackTiming.h"
#include <catch2/catch_test_macros.hpp>

namespace dj::audio
{
TEST_CASE("Callback percentiles count the full route, round up and flag overflow")
{
    using namespace std::chrono_literals;
    CallbackTiming timing;
    CHECK(timing.summary().count == 0);
    for (int i = 0; i < 95; ++i)
        timing.record(1501ns);
    for (int i = 0; i < 4; ++i)
        timing.record(233us);
    timing.record(50ms);
    const auto result = timing.summary();
    CHECK(result.count == 100);
    CHECK(result.p95Us == 2);
    CHECK(result.p99Us == 233);
    timing.record(50ms);
    CHECK(timing.summary().p99Us == CallbackTiming::kOverflowUs);
    timing.reset();
    CHECK(timing.summary().count == 0);
    timing.record(1us);
    CHECK(timing.summary().p99Us == 1);
}
} // namespace dj::audio
