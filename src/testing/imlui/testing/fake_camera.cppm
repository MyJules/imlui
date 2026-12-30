// Cameras for tests, without one, behind imlui.testing.made_up_cameras, which is what an app's tests use, and in imlui's
// own: a Driver whose cameras are plugged in and out, are busy, stall and fail as the
// test says, and give pictures the test can recognize, in the raw layouts webcams have. What runs it is the real
// thing: imlui.features.camera.driver_backend's threads, the queue, the presenter.
export module imlui.testing.fake_camera;

import std;

import imlui.features.audio.capture_clock;
import imlui.features.camera.backend;
import imlui.features.camera.driver_backend;
import imlui.features.camera.formats;
import imlui.features.camera.raw_picture;
import imlui.features.video.frame;
import imlui.image.encode;

export namespace imlui::testing {

/// The left half of each picture and its right half, by how bright they are.
inline constexpr std::uint8_t leftLuma = 60;
inline constexpr std::uint8_t rightLuma = 180;
/// Its top left quarter, with FakeCamera::marked.
inline constexpr std::uint8_t cornerLuma = 230;
/// Of all that, what a FakeCamera::dark one's pictures have: a twelfth, so 5 and 15.
inline constexpr std::uint8_t darkness = 12;

/// One camera, as the test sets it up and sees what became of it.
struct FakeCamera {
    camera::Device device{};
    camera::RawLayout layout = camera::RawLayout::Nv12;
    video::Rotation rotation = video::Rotation::None;
    std::optional<camera::Problem> refuses{}; ///< open() fails with it
    std::optional<camera::Problem> fails{};   ///< the next read() does
    bool stalls = false;                      ///< read() gives nothing until it is cancelled
    bool deaf = false;                        ///< and isn't when it is
    bool flat = false;                        ///< every picture is `leftLuma` all over
    bool marked = false;                      ///< every picture's top left quarter is `cornerLuma`
    std::optional<camera::Format> becomes{};  ///< its pictures' size changes to this one
    bool paced = false; ///< it gives them at its format's rate, timed on the steady clock; else one a millisecond
    bool framed =
        false; ///< every picture's outer quarters are `cornerLuma`: the middle half of each side has the halves
    camera::Abilities abilities{};
    bool dark = false; ///< its pictures are, by `darkness`, and it says so; with its light, until `litAfter`
    int litAfter = 3;  ///< pictures it takes to get used to its light; before, and without it, they are as they are
    /// The size of the photos it takes itself, as wide as its pictures are before their turn; none: it takes none. They
    /// have the halves too, all `cornerLuma` with its flash, and say in their EXIF data how they are turned.
    std::optional<camera::Format> still{};
    bool forStills = false;        ///< it was last opened for them (Wish::stills)
    bool stillRefused = false;     ///< it can't be opened for them, as a phone's that can't do both at once
    bool stillFails = false;       ///< it fails to take them
    bool stillHangs = false;       ///< they never come
    std::optional<double> flash{}; ///< paced: they are `cornerLuma` all over from then on (audio::captureNow())

    int opened = 0; ///< times it was turned on
    int on = 0;     ///< 1 while it is; more would be a mistake
    int most = 0;   ///< the most `on` was
    int pictures = 0;
    std::vector<camera::Controls> told{}; ///< how it was to be, in order
    std::chrono::system_clock::time_point stillAt{}; ///< when it took the last one
    std::vector<bool> stills{};           ///< the photos it took itself, each whether with its flash
    int lit = 0;                          ///< pictures since its light went on
    camera::Controls now{};               ///< and is, since it was turned on
    camera::Format format{};              ///< the one it was opened with
    std::thread::id openedOn{};
    std::thread::id closedOn{};
};

/// The computer. Everything under the mutex.
class FakeCameras {
public:
    /// Plugs one in. One of the same id is replaced by it, and goes on if it is on.
    void plug(FakeCamera camera);
    void unplug(const std::string& id);
    /// Changes a camera, or reads it. Throws std::invalid_argument for one that was never plugged in, as unplug() does.
    template <class F>
    auto with(const std::string& id, F&& f) {
        const std::scoped_lock lock{m_mutex};
        FakeCamera& camera = known(id);
        if constexpr (std::is_void_v<std::invoke_result_t<F, FakeCamera&>>) {
            f(camera);
            m_wake.notify_all();
        } else {
            return f(camera);
        }
    }
    [[nodiscard]] int on(const std::string& id) {
        return with(id, [](const FakeCamera& c) { return c.on; });
    }
    /// How often it was looked for cameras.
    [[nodiscard]] int listings();
    /// From now on: the list isn't ready until it is let go.
    void holdList(bool hold);

    [[nodiscard]] static std::unique_ptr<camera::Backend> backend(std::shared_ptr<FakeCameras> cameras);

private:
    friend class FakeDriver;
    friend class FakeReader;

    [[nodiscard]] FakeCamera& known(const std::string& id); ///< under the mutex

    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::map<std::string, FakeCamera> m_all; ///< the unplugged ones too, for what became of them
    std::vector<std::string> m_plugged;      ///< in the order they were
    int m_changes = 0;
    int m_listings = 0;
    bool m_listHeld = false;
};

/// A picture of that size in `layout`: rows without padding, or for a JPEG the file.
[[nodiscard]] std::vector<std::byte> fakePixels(camera::RawLayout layout, int width, int height, std::uint8_t left,
                                                std::uint8_t right, std::uint8_t corner, bool framed = false);

} // namespace imlui::testing

module :private;

namespace imlui::testing {

std::vector<std::byte> fakePixels(camera::RawLayout layout, int width, int height, std::uint8_t left,
                                  std::uint8_t right, std::uint8_t corner, bool framed) {
    using camera::RawLayout;
    const auto w = static_cast<std::size_t>(width);
    const auto h = static_cast<std::size_t>(height);
    const auto luma = [&](std::size_t x, std::size_t y) {
        if (framed && (x < w / 4 || x >= w - w / 4 || y < h / 4 || y >= h - h / 4)) return cornerLuma;
        return x >= w / 2 ? right : y < h / 2 ? corner : left;
    };
    std::vector<std::uint8_t> out;
    for (std::size_t y = 0; y < h; ++y) {
        for (std::size_t x = 0; x < w; ++x) {
            out.push_back(luma(x, y));
            if (layout == RawLayout::Yuy2) out.push_back(128);
            if (layout == RawLayout::Rgba || layout == RawLayout::MotionJpeg)
                out.insert(out.end(), {luma(x, y), luma(x, y), 0});
        }
    }
    if (layout == RawLayout::MotionJpeg) return encodeJpeg(width, height, out, 100);
    if (layout == RawLayout::Nv12 || layout == RawLayout::I420 || layout == RawLayout::Yv12)
        out.resize(out.size() + (w + 1) / 2 * ((h + 1) / 2) * 2, 128); // gray
    return {std::from_range, std::as_bytes(std::span{out})};
}

void FakeCameras::plug(FakeCamera camera) {
    const std::scoped_lock lock{m_mutex};
    const std::string id = camera.device.id;
    camera.device.stills = camera.still.has_value();
    std::erase(m_plugged, id);
    m_plugged.push_back(id);
    if (const auto old = m_all.find(id); old != m_all.end()) {
        camera.on = old->second.on;
        camera.now = old->second.now;
        camera.format = old->second.format;
    }
    m_all.insert_or_assign(id, std::move(camera));
    ++m_changes;
    m_wake.notify_all();
}

void FakeCameras::unplug(const std::string& id) {
    const std::scoped_lock lock{m_mutex};
    (void)known(id);
    std::erase(m_plugged, id);
    ++m_changes;
    m_wake.notify_all();
}

FakeCamera& FakeCameras::known(const std::string& id) {
    const auto it = m_all.find(id);
    if (it == m_all.end())
        throw std::invalid_argument{std::format("no made-up camera '{}' was plugged in", id)};
    return it->second;
}

int FakeCameras::listings() {
    const std::scoped_lock lock{m_mutex};
    return m_listings;
}

void FakeCameras::holdList(bool hold) {
    const std::scoped_lock lock{m_mutex};
    m_listHeld = hold;
    m_wake.notify_all();
}

/// `jpeg` with an EXIF segment after its first two bytes, as a phone writes it: who made it, and how it lies.
std::vector<std::byte> turnedJpeg(std::vector<std::byte> jpeg, video::Rotation rotation) {
    constexpr std::string_view orientations{"\x01\x06\x03\x08"}; // as Rotation
    std::string exif{"\xFF\xE1\0\x2E"
                     "Exif\0\0"
                     "MM\0*\0\0\0\x08" // a TIFF, whose directory is at 8
                     "\0\x02"          // with two entries
                     "\x01\x0F\0\x02\0\0\0\x04"
                     "Ace\0"                       // the maker
                     "\x01\x12\0\x03\0\0\0\x01\0", // the orientation
                     41};
    exif += orientations.at(static_cast<std::size_t>(rotation));
    exif.append(6, '\0');
    jpeg.insert_range(jpeg.begin() + 2, std::as_bytes(std::span{exif}));
    return jpeg;
}

camera::Failure failureOf(camera::Problem problem) {
    switch (problem) {
    case camera::Problem::Busy: return {problem, "another app uses the camera"};
    case camera::Problem::Unplugged: return {problem, "the camera was unplugged"};
    case camera::Problem::Denied: return {problem, "the system doesn't allow the camera"};
    case camera::Problem::Failed: break;
    }
    return {problem, "the camera failed"};
}

class FakeReader final : public camera::Reader {
public:
    FakeReader(std::shared_ptr<FakeCameras> cameras, std::string id)
        : m_cameras{std::move(cameras)}, m_id{std::move(id)} {}
    ~FakeReader() override {
        const std::scoped_lock lock{m_cameras->m_mutex};
        FakeCamera& own = m_cameras->m_all.at(m_id);
        own.closedOn = std::this_thread::get_id();
        if (m_on) --own.on;
    }

    std::expected<double, camera::Failure> open(const camera::Wish& wish) override {
        const std::scoped_lock lock{m_cameras->m_mutex};
        FakeCamera& own = m_cameras->m_all.at(m_id);
        own.openedOn = std::this_thread::get_id();
        ++own.opened;
        if (own.refuses) return std::unexpected{failureOf(*own.refuses)};
        const std::optional<std::size_t> chosen = camera::chooseFormat(own.device.formats, wish);
        if (!chosen) return std::unexpected{failureOf(camera::Problem::Failed)};
        own.format = own.device.formats[*chosen];
        own.now = {};
        own.forStills = wish.stills;
        m_stills = wish.stills && own.still && !own.stillRefused;
        own.most = std::max(own.most, ++own.on);
        m_on = true;
        return own.format.frameRate;
    }

    std::expected<void, camera::Failure> read(const std::function<void(const video::Frame&)>& take) override {
        camera::RawPicture raw{.color = {.matrix = video::ColorMatrix::Bt601, .fullRange = true}};
        video::Rotation rotation = video::Rotation::None;
        std::uint8_t left = leftLuma;
        std::uint8_t right = rightLuma;
        std::uint8_t corner = leftLuma;
        bool framed = false;
        std::vector<std::pair<bool, camera::StillTaken>> asked;
        camera::Format still;
        bool fails = false;
        {
            std::unique_lock lock{m_cameras->m_mutex};
            FakeCamera& own = m_cameras->m_all.at(m_id);
            const auto gone = [&] { return !std::ranges::contains(m_cameras->m_plugged, m_id); };
            // A picture a millisecond: the tests don't wait for a real camera's rate.
            const auto step = own.paced ? std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                              std::chrono::duration<double>{1 / own.format.frameRate})
                                        : std::chrono::milliseconds{1};
            m_due = std::max(m_due + step, std::chrono::steady_clock::now() - step);
            if (!own.paced) m_due = std::chrono::steady_clock::now() + step;
            (void)m_cameras->m_wake.wait_until(lock, m_due, [&] { return m_cancelled; });
            m_cameras->m_wake.wait(lock, [&] { return (!own.stalls || (m_cancelled && !own.deaf)) || gone(); });
            if (m_cancelled) return {};
            if (gone()) return std::unexpected{failureOf(camera::Problem::Unplugged)};
            if (own.fails) return std::unexpected{failureOf(*own.fails)};
            const camera::Format shown = own.becomes.value_or(own.format);
            raw.time = own.pictures++ / 1000.0;
            raw.width = shown.width;
            raw.height = shown.height;
            raw.layout = own.layout;
            rotation = own.rotation;
            if (own.flat) right = leftLuma;
            if (own.marked) corner = cornerLuma;
            framed = own.framed;
            const bool light = own.now.light;
            own.lit = light ? own.lit + 1 : 0;
            m_exposure = {.dark = own.dark && !light, .lit = own.lit > own.litAfter};
            if (own.dark)
                for (std::uint8_t* luma : {&left, &right, &corner})
                    *luma /= darkness;
            // Its Controls' exposure, as a real one's: twice as bright for each EV.
            for (std::uint8_t* luma : {&left, &right, &corner})
                *luma = static_cast<std::uint8_t>(std::min(std::lround(*luma * std::exp2(own.now.exposure)), 255l));
            if (m_exposure.lit) left = right = corner = cornerLuma;
            if (own.still && !own.stillHangs) {
                asked = std::exchange(m_asked, {});
                still = *own.still;
                fails = own.stillFails;
                for (const auto& [flash, taken] : asked)
                    if (!fails) own.stills.push_back(flash);
            }
            if (own.paced) raw.time = audio::captureNow();
            if (own.flash && raw.time >= *own.flash) left = right = corner = cornerLuma;
        }
        for (auto& [flash, taken] : asked) {
            if (fails) {
                taken(std::unexpected{std::string{"the camera failed to take the photo"}});
                continue;
            }
            const auto luma = [&](std::uint8_t own) { return flash ? cornerLuma : own; };
            const auto now = std::chrono::system_clock::now();
            m_cameras->with(m_id, [&](FakeCamera& own) { own.stillAt = now; });
            taken(camera::Still{.file = turnedJpeg(fakePixels(camera::RawLayout::MotionJpeg, still.width, still.height,
                                                              luma(left), luma(right), luma(corner), framed),
                                                   rotation),
                                .takenAt = now});
        }
        const std::vector<std::byte> pixels =
            fakePixels(raw.layout, raw.width, raw.height, left, right, corner, framed);
        raw.bytes = pixels;
        auto frame = camera::frameOf(raw);
        if (!frame) return std::unexpected{camera::Failure{.message = frame.error()}};
        frame->rotation = rotation;
        take(*frame);
        return {};
    }

    camera::Abilities abilities() const override {
        camera::Abilities can = m_cameras->with(m_id, [](const FakeCamera& own) { return own.abilities; });
        can.stills = m_stills;
        return can;
    }
    camera::Exposure exposure() const override { return m_exposure; }
    void control(const camera::Controls& controls) override {
        m_cameras->with(m_id, [&](FakeCamera& own) {
            own.told.push_back(controls);
            own.now = controls;
        });
    }

    void takeStill(bool flash, camera::StillTaken taken) override {
        const std::scoped_lock lock{m_cameras->m_mutex};
        m_asked.push_back({flash, std::move(taken)});
    }

    void cancel() override {
        const std::scoped_lock lock{m_cameras->m_mutex};
        m_cancelled = true;
        m_cameras->m_wake.notify_all();
    }

private:
    std::shared_ptr<FakeCameras> m_cameras;
    std::string m_id;
    bool m_cancelled = false; ///< under the cameras' mutex
    bool m_on = false;
    bool m_stills = false;                                    ///< it was opened for photos of its own
    std::vector<std::pair<bool, camera::StillTaken>> m_asked; ///< under the cameras' mutex: those it is to take
    camera::Exposure m_exposure;
    std::chrono::steady_clock::time_point m_due{}; ///< the next picture
};

class FakeDriver final : public camera::Driver {
public:
    explicit FakeDriver(std::shared_ptr<FakeCameras> cameras) : m_cameras{std::move(cameras)} {}

    std::vector<camera::Device> list() override {
        std::unique_lock lock{m_cameras->m_mutex};
        m_cameras->m_wake.wait(lock, [&] { return !m_cameras->m_listHeld || m_stopped; });
        ++m_cameras->m_listings;
        m_seen = m_cameras->m_changes;
        std::vector<camera::Device> devices;
        for (const std::string& id : m_cameras->m_plugged)
            devices.push_back(m_cameras->m_all.at(id).device);
        return devices;
    }
    bool waitForChange() override {
        std::unique_lock lock{m_cameras->m_mutex};
        m_cameras->m_wake.wait(lock, [&] { return m_stopped || m_cameras->m_changes != m_seen; });
        return !m_stopped;
    }
    void stop() override {
        const std::scoped_lock lock{m_cameras->m_mutex};
        m_stopped = true;
        m_cameras->m_wake.notify_all();
    }
    std::unique_ptr<camera::Reader> reader(const std::string& id) override {
        {
            const std::scoped_lock lock{m_cameras->m_mutex};
            if (!std::ranges::contains(m_cameras->m_plugged, id)) return nullptr;
        }
        return std::make_unique<FakeReader>(m_cameras, id);
    }

private:
    std::shared_ptr<FakeCameras> m_cameras;
    int m_seen = 0; ///< under the cameras' mutex, as m_stopped
    bool m_stopped = false;
};

std::unique_ptr<camera::Backend> FakeCameras::backend(std::shared_ptr<FakeCameras> cameras) {
    return camera::driverBackend(std::make_shared<FakeDriver>(std::move(cameras)));
}

} // namespace imlui::testing
