// What a `Camera`'s `frameListener` is to the element and to its stream, in declarations: who takes the camera's pictures
// for an app's own C++. What does so is imlui.features.camera.frame_listener, which only an app that has one links; a
// preview without one carries what is here.
export module imlui.features.camera.frame_receiver;

import std;

import lua;
import imlui.features.camera.recording;
import imlui.types.lua_convert;

export namespace imlui::camera {

/// A FrameTap that wants a picture now and then, and may do with a smaller one. On one thread, the camera's; in a browser
/// the main one, where a picture has to be read back for it. Destroyed with the stream: that is how it learns of the end.
class PictureTap : public FrameTap {
public:
    /// Nobody wants its pictures any more: the stream drops it.
    [[nodiscard]] virtual bool over() const = 0;
    /// Whether it wants a picture that came at `now` (audio::captureNow()): the longest side it wants it to have at most,
    /// 0: as it is. Empty: it is too soon.
    [[nodiscard]] virtual std::optional<int> due(double now) const = 0;
};

/// By how much a picture of `width` x `height` is made smaller so that no side is longer than `longestSide` (0: any): one
/// pixel for each `n` x `n`. A whole number, so that a pixel is the plain mean of its block.
[[nodiscard]] constexpr int reductionFor(int width, int height, int longestSide) {
    const int longest = std::max(width, height);
    if (longestSide <= 0 || longest <= longestSide) return 1;
    return std::clamp((longest + longestSide - 1) / longestSide, 1, std::max(1, std::min(width, height)));
}

/// Main thread.
class FrameReceiver {
public:
    FrameReceiver() = default;
    virtual ~FrameReceiver() = default;
    FrameReceiver(const FrameReceiver&) = delete;
    FrameReceiver& operator=(const FrameReceiver&) = delete;

    /// `camera`, which has this receiver, runs, its picture shown `mirrored` or not. The tap to give to its stream; null:
    /// the stream has it already, or another camera has the receiver.
    [[nodiscard]] virtual std::shared_ptr<PictureTap> follow(const void* camera, bool mirrored) = 0;
    /// It doesn't run, or hasn't this receiver any more. Nothing if it had none of it.
    virtual void leave(const void* camera) = 0;
};

} // namespace imlui::camera

/// A receiver as a Lua value, which has nothing for a script but to be handed to a `Camera`. Not null.
template <>
struct imlui::LuaConvert<std::shared_ptr<imlui::camera::FrameReceiver>> {
    using T = std::shared_ptr<imlui::camera::FrameReceiver>;
    static constexpr std::string_view name = "FrameListener";
    /// The class is in the feature's editor definitions (resources/definitions/features/camera.lua).
    static std::string luaType() { return "FrameListener"; }
    static void push(lua::State* s, const T& receiver);
    static bool check(lua::State* s, int idx);
    static T get(lua::State* s, int idx);
};

module :private;

namespace imlui::camera {

namespace {

using ReceiverRef = std::shared_ptr<FrameReceiver>;

constexpr const char* receiverMetaKey = "imlui.camera.frameListener";
/// In the first bytes of the value, by which it is told from any other, as a picture's (imlui.features.video.picture_object).
constexpr char receiverTag = 0;
constexpr std::size_t receiverOffset = std::max(sizeof(const void*), alignof(ReceiverRef));
constexpr std::size_t receiverValueSize = receiverOffset + sizeof(ReceiverRef);
static_assert(alignof(ReceiverRef) <= 8);

ReceiverRef* receiverAt(lua::State* state, int idx) {
    if (lua::type(state, idx) != lua::Type::UserData ||
        lua::rawlen(state, idx) != static_cast<lua::Integer>(receiverValueSize))
        return nullptr;
    auto* bytes = static_cast<std::byte*>(lua::touserdata(state, idx));
    const void* tag = nullptr;
    std::memcpy(&tag, bytes, sizeof tag);
    return tag == &receiverTag ? std::launder(static_cast<ReceiverRef*>(static_cast<void*>(bytes + receiverOffset)))
                               : nullptr;
}

int receiverGc(lua::State* state) {
    if (ReceiverRef* receiver = receiverAt(state, 1)) receiver->reset(); // left empty: a script may call it twice
    return 0;
}

void pushReceiverMeta(lua::State* state) {
    if (lua::getfield(state, lua::registryIndex, receiverMetaKey) == lua::Type::Table) return;
    lua::pop(state);
    lua::createtable(state, 0, 3);
    lua::pushcfunction(state, &receiverGc);
    lua::setfield(state, -2, "__gc");
    lua::pushcstring(state, "FrameListener");
    lua::setfield(state, -2, "__name");
    lua::pushboolean(state, false); // getmetatable()'s answer: the __gc is no script's to call
    lua::setfield(state, -2, "__metatable");
    lua::pushvalue(state, -1);
    lua::setfield(state, lua::registryIndex, receiverMetaKey);
}

} // namespace

} // namespace imlui::camera

using ReceiverConvert = imlui::LuaConvert<std::shared_ptr<imlui::camera::FrameReceiver>>;

void ReceiverConvert::push(lua::State* s, const T& receiver) {
    using namespace imlui::camera;
    auto* bytes = static_cast<std::byte*>(lua::newuserdata(s, receiverValueSize));
    const void* tag = &receiverTag;
    std::memcpy(bytes, &tag, sizeof tag);
    std::construct_at(static_cast<ReceiverRef*>(static_cast<void*>(bytes + receiverOffset)), receiver);
    pushReceiverMeta(s);
    lua::setmetatable(s, -2);
}
bool ReceiverConvert::check(lua::State* s, int idx) {
    const auto* const receiver = imlui::camera::receiverAt(s, idx);
    return receiver && *receiver;
}
ReceiverConvert::T ReceiverConvert::get(lua::State* s, int idx) { return *imlui::camera::receiverAt(s, idx); }
