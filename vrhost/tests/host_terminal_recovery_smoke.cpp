#include "../src/runtime/host_terminal_recovery.hpp"
#include <cstdio>

using namespace OutRunVrHostRecovery;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "failed line %d\n", __LINE__); return 1; } } while (0)
int main()
{
    int time = 42, count = 0;
    auto now = [&]{return time;};
    auto pause = [&]{++time;};
    auto live = []{return false;};
    CHECK(WaitForCompletion([&]{return ++count == 3 ? Poll::Ready : Poll::Pending;}, live, now, pause) == Drain::Complete);
    CHECK(time == 44 && count == 3);
    CHECK(WaitForCompletion([]{return Poll::Pending;}, live, now, pause) == Drain::Unproven);
    CHECK(time == 294); // exact bounded wait even on a permanently pending event
    CHECK(WaitForCompletion([]{return Poll::Error;}, live, now, pause) == Drain::Unproven);
    CHECK(WaitForCompletion([]{return Poll::Pending;}, []{return true;}, now, pause) == Drain::DeviceRemoved);
    CHECK(time == 294); // failure + removal paths do not wait
    CHECK(CaptureStartupAllowed(true,false) && CaptureStartupAllowed(false,true));
    CHECK(!CaptureStartupAllowed(false,false));
    CaptureRetry retry;
    CHECK(retry.Ready(20) && retry.Defer(20));
    CHECK(!retry.Ready(519) && retry.Ready(520) && !retry.Defer(520));
    CHECK(!retry.Ready(1000) && retry.Recovered() && retry.Ready(1000));
    CHECK(!retry.Recovered() && retry.Defer(1001));
    return 0;
}
