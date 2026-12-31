// What a system's callbacks are given in place of an object's address, for a system that may still call after it was
// told not to: Android sends what happens to its cameras through a thread of its own, and taking the callback back
// leaves what is under way there (Android 10), or waits for it only a few milliseconds (from 11 on). Nothing says when
// the last one has come.
//
// So the context is a number that is never given twice. A callback looks up whose it is, and finds nothing once that
// object is gone; one that is running then is waited for.
export module imlui.features.camera.callback_context;

import std;

import imlui.platform.leak_report;

export namespace imlui::camera {

/// As the object's last member, or after all that use() has the callbacks touch: destroyed before that.
class CallbackContext {
public:
    template <class T>
    explicit CallbackContext(T& object) : m_number{add(&object)} {}
    /// Waits for a callback that is in use(). None gets to the object after.
    ~CallbackContext() { remove(m_number); }
    CallbackContext(const CallbackContext&) = delete;
    CallbackContext& operator=(const CallbackContext&) = delete;

    /// For the system to give its callbacks. Not an address.
    [[nodiscard]] void* get() const;

    /// In a callback, on any thread: `use(T&)` with the object that `context` was made for, a T; nothing when it is
    /// gone. One at a time, so `use` only takes a note, and makes and destroys no CallbackContext.
    template <class T, class Use>
    static void use(void* context, Use&& use) {
        const Found found{context};
        if (found.object) use(*static_cast<T*>(found.object));
    }

private:
    /// The object, which stays while this lives.
    struct Found {
        explicit Found(void* context);
        std::unique_lock<std::mutex> lock;
        void* object = nullptr;
    };
    static std::uintptr_t add(void* object);
    static void remove(std::uintptr_t number);

    std::uintptr_t m_number;
};

} // namespace imlui::camera

module :private;

namespace imlui::camera {

namespace {

struct Contexts {
    std::mutex mutex;
    std::uintptr_t last = 0;
    std::map<std::uintptr_t, void*> objects; ///< those that live
};

/// Never deleted: a late callback may come while the program ends. What it holds goes with the objects.
Contexts& contexts() {
    static auto* const all = platform::newUntilExit<Contexts>([](Contexts&) {});
    return *all;
}

} // namespace

void* CallbackContext::get() const {
    return reinterpret_cast<void*>(m_number); // NOLINT(performance-no-int-to-ptr): never followed
}

CallbackContext::Found::Found(void* context) {
    Contexts& all = contexts();
    lock = std::unique_lock{all.mutex};
    if (const auto it = all.objects.find(reinterpret_cast<std::uintptr_t>(context)); it != all.objects.end())
        object = it->second;
}

std::uintptr_t CallbackContext::add(void* object) {
    Contexts& all = contexts();
    const std::scoped_lock lock{all.mutex};
    all.objects.emplace(++all.last, object);
    return all.last;
}

void CallbackContext::remove(std::uintptr_t number) {
    Contexts& all = contexts();
    const std::scoped_lock lock{all.mutex};
    all.objects.erase(number);
}

} // namespace imlui::camera
