// A system that calls after it was told not to (imlui.features.camera.callback_context), as Android does when a camera
// was just turned off.
#include <gtest/gtest.h>

import std;

import imlui.features.camera.callback_context;

using imlui::camera::CallbackContext;

namespace {

/// As the camera manager's: what a callback leaves is behind a mutex that goes with it.
struct Listener {
    std::mutex mutex;
    int told = 0;
    CallbackContext context{*this};

    static void tell(void* context) {
        CallbackContext::use<Listener>(context, [](Listener& l) {
            const std::scoped_lock lock{l.mutex};
            ++l.told;
        });
    }
};

} // namespace

TEST(CallbackContextTest, ACallbackFindsItsOwnObject) {
    Listener one;
    Listener other;
    ASSERT_NE(one.context.get(), other.context.get());
    Listener::tell(one.context.get());
    Listener::tell(one.context.get());
    Listener::tell(other.context.get());
    EXPECT_EQ(one.told, 2);
    EXPECT_EQ(other.told, 1);
}

TEST(CallbackContextTest, ACallbackAfterTheObjectFindsNothing) {
    void* late = nullptr;
    {
        const Listener gone;
        late = gone.context.get();
    }
    Listener::tell(late);
    Listener next; // perhaps at the same address
    EXPECT_NE(next.context.get(), late);
    Listener::tell(late);
    EXPECT_EQ(next.told, 0);
}

TEST(CallbackContextTest, ACallbackThatRunsIsWaitedFor) {
    auto listener = std::make_unique<Listener>();
    std::promise<void> inside;
    std::atomic<bool> done = false;
    std::thread system{[&, context = listener->context.get()] {
        CallbackContext::use<Listener>(context, [&](Listener& l) {
            inside.set_value();
            std::this_thread::sleep_for(std::chrono::milliseconds{50});
            const std::scoped_lock lock{l.mutex};
            ++l.told;
            done = true;
        });
    }};
    inside.get_future().wait();
    listener.reset();
    EXPECT_TRUE(done);
    system.join();
}

TEST(CallbackContextTest, ASystemThatGoesOnCallingMeetsNoneThatIsGone) {
    std::atomic<void*> context = nullptr;
    std::atomic<bool> stop = false;
    std::thread system{[&] {
        while (!stop)
            Listener::tell(context);
    }};
    for (int i = 0; i < 2000; ++i) {
        Listener listener;
        context = listener.context.get();
    }
    stop = true;
    system.join();
}
