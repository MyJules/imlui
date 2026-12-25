// The audio feature's mixer: voices summed into one stereo float stream at 48 kHz, with their gain, pan, loop, fades,
// pause, seek and rate (their pitch kept: imlui.features.audio.time_stretch), and a master gain; the result clamped to [-1, 1]. Pure C++: no device (imlui.features.audio.service
// feeds a device from render(), or the tests render offline).
//
// Threads: render() runs on the audio thread (miniaudio's data callback); everything else is called from the main thread and only
// queues a command, which the next render() applies, so a voice changes at a buffer's start. What the main thread reads
// back (a voice's position, whether it plays) is in its VoiceState, atomics the audio thread publishes after each
// buffer. A voice that ends (its source ran out, not looping; a fade-out to stop finished; or it was stopped while
// paused, or paused while fading out to stop, which end it at once) is reported once through
// the ended handler, called on the audio thread at the end of render(): it must be quick and thread-safe.
export module imlui.features.audio.mixer;

import std;

export import imlui.features.audio.mix_format;
import imlui.features.audio.time_stretch;

export namespace imlui::audio {

/// A voice's samples in the mixer's format (stereo floats, interleaved, at mixRate).
class Source {
public:
    virtual ~Source() = default;
    /// Reads up to `frames` frames into `out`; fewer only at the end.
    virtual std::size_t read(float* out, std::size_t frames) = 0;
    /// Goes to `frame`; false when it can't (it stays where it was).
    virtual bool seek(std::uint64_t frame) = 0;
    /// Its length in frames, when known.
    [[nodiscard]] virtual std::optional<std::uint64_t> length() const = 0;
};

/// Samples decoded once and shared by every voice that plays them (a short sound's).
struct Clip {
    std::vector<float> samples; ///< interleaved stereo at mixRate
    [[nodiscard]] std::uint64_t frames() const { return samples.size() / mixChannels; }
};

/// A Source over a Clip.
class ClipSource final : public Source {
public:
    explicit ClipSource(std::shared_ptr<const Clip> clip) : m_clip{std::move(clip)} {}
    std::size_t read(float* out, std::size_t frames) override;
    bool seek(std::uint64_t frame) override;
    [[nodiscard]] std::optional<std::uint64_t> length() const override { return m_clip->frames(); }

private:
    std::shared_ptr<const Clip> m_clip;
    std::uint64_t m_at = 0;
};

/// What the main thread sees of a voice: written by the audio thread after each buffer, read any time.
struct VoiceState {
    std::atomic<std::uint64_t> position{0}; ///< frames from the start
    std::atomic<bool> playing{true};        ///< false once it ended or was stopped
    std::atomic<bool> paused{false};
    std::atomic<float> gain{1};             ///< the gain it is at (during a fade, partway)
    std::optional<std::uint64_t> length;    ///< set before the voice is queued, never changed
};

using VoiceId = std::uint64_t;

class Mixer {
public:
    struct PlayOptions {
        float gain = 1;    ///< 0..
        float pan = 0;     ///< -1 left .. 1 right
        bool loop = false;
        bool paused = false;
        float fadeIn = 0;  ///< seconds from silence to `gain`
        double rate = 1;   ///< heldRate()
    };

    Mixer();
    ~Mixer();
    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    /// Queues a voice playing `source`; its id and state. Main thread.
    std::pair<VoiceId, std::shared_ptr<VoiceState>> play(std::unique_ptr<Source> source, const PlayOptions& options);
    /// Stops voice `id`, at once or after a fade-out of `fade` seconds. Unknown or ended ids are ignored.
    void stop(VoiceId id, float fade = 0);
    void pause(VoiceId id);
    void resume(VoiceId id);
    /// Goes from the voice's gain to `gain` in `seconds` (0: at once).
    void fade(VoiceId id, float gain, float seconds);
    void setPan(VoiceId id, float pan);
    void setLoop(VoiceId id, bool loop);
    /// Plays faster or slower from here on, the pitch kept (heldRate()).
    void setRate(VoiceId id, double rate);
    /// Goes to `frame` of its source.
    void seek(VoiceId id, std::uint64_t frame);
    /// Drops every voice at once (no ended report).
    void stopAll();
    /// The gain applied to the sum, 0..
    void setMasterGain(float gain);
    [[nodiscard]] float masterGain() const { return m_master.load(); }
    /// While held, render() gives silence and voices don't advance (tests: a device that isn't to play yet).
    void setHeld(bool held) { m_held.store(held); }

    /// Called on the audio thread with the ids of the voices that ended in a render() (each once).
    void setEndedHandler(std::function<void(std::span<const VoiceId>)> handler);

    /// Audio thread (or a test): mixes `frames` frames into `out` (mixChannels floats each).
    void render(float* out, std::size_t frames);
    /// The number of voices render() mixes now (audio thread, or a test between renders).
    [[nodiscard]] std::size_t voiceCount() const { return m_voices.size(); }

private:
    struct Voice;
    struct Command;
    void push(Command command);
    void apply(Command& command);
    Voice* find(VoiceId id);

    std::mutex m_queueLock;
    std::vector<Command> m_queue;   // main thread -> audio thread
    std::vector<Command> m_applying; // audio thread: swapped with m_queue
    std::vector<std::unique_ptr<Voice>> m_voices; // audio thread
    std::vector<float> m_scratch;  // audio thread
    std::vector<VoiceId> m_ended;  // audio thread
    std::function<void(std::span<const VoiceId>)> m_endedHandler; // set before the device runs
    std::atomic<float> m_master{1};
    std::atomic<bool> m_held{false};
    VoiceId m_nextId = 1; // main thread
};

} // namespace imlui::audio

module :private;

namespace imlui::audio {

std::size_t ClipSource::read(float* out, std::size_t frames) {
    const std::uint64_t total = m_clip->frames();
    const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(frames, total - std::min(m_at, total)));
    std::copy_n(m_clip->samples.data() + m_at * mixChannels, n * mixChannels, out);
    m_at += n;
    return n;
}

bool ClipSource::seek(std::uint64_t frame) {
    m_at = std::min(frame, m_clip->frames());
    return true;
}

struct Mixer::Voice {
    VoiceId id = 0;
    std::unique_ptr<Source> source;
    std::shared_ptr<VoiceState> state;
    float gain = 1;          // now
    float target = 1;        // where a fade goes
    float step = 0;          // per frame, toward target
    bool stopAtTarget = false;
    float pan = 0;
    bool loop = false;
    bool paused = false;
    std::uint64_t position = 0;
    double rate = 1;
    std::unique_ptr<TimeStretch> stretch; // from its first rate but 1 on; it reads the source ahead, so:
    std::int64_t fetched = 0;             // the frames it was given, on a count that goes on through a loop
    std::int64_t roundFrom = 0;           // where in them the source last started over
    std::int64_t roundLength = 0;

    void takeStretch(std::unique_ptr<TimeStretch> made) {
        stretch = std::move(made);
        restart();
    }
    /// The source is at `position`.
    void restart() {
        if (!stretch) return;
        fetched = static_cast<std::int64_t>(position);
        roundFrom = roundLength = 0;
        stretch->restart(static_cast<double>(position));
    }
    /// The source's next frames, on through a loop; none at its end.
    std::size_t fetch(float* out, std::size_t frames) {
        std::size_t got = source->read(out, frames);
        if (got == 0 && loop && source->seek(0)) {
            roundLength = fetched - roundFrom;
            roundFrom = fetched;
            got = source->read(out, frames);
        }
        fetched += static_cast<std::int64_t>(got);
        return got;
    }
    std::size_t readStretched(float* out, std::size_t frames) {
        const auto next = [this](float* to, std::size_t n) { return fetch(to, n); };
        const std::size_t got = stretch->read(out, frames, rate, next, true);
        // What is heard may be of the round before the one that is read.
        double at = stretch->position() - static_cast<double>(roundFrom);
        while (at < 0 && roundLength > 0) at += static_cast<double>(roundLength);
        position = static_cast<std::uint64_t>(std::max(at, 0.0));
        return got;
    }
};

struct Mixer::Command {
    enum class Kind { Play, Stop, Pause, Resume, Fade, Pan, Loop, Rate, Seek, StopAll };
    Kind kind{};
    VoiceId id = 0;
    std::unique_ptr<Voice> voice; // Play
    std::unique_ptr<TimeStretch> stretch; // Rate: made on the main thread
    float a = 0;
    float b = 0;
    std::uint64_t frame = 0;

    static Command of(Kind kind, VoiceId id, float a = 0, float b = 0, std::uint64_t frame = 0) {
        Command c;
        c.kind = kind;
        c.id = id;
        c.a = a;
        c.b = b;
        c.frame = frame;
        return c;
    }
};

namespace {

float stepFor(float from, float to, float seconds) {
    const float frames = seconds * static_cast<float>(mixRate);
    return frames < 1 ? (to - from) : (to - from) / frames;
}

} // namespace

Mixer::Mixer() {
    m_queue.reserve(64);
    m_applying.reserve(64);
    m_voices.reserve(64);
    m_ended.reserve(64);
}

Mixer::~Mixer() = default;

void Mixer::setEndedHandler(std::function<void(std::span<const VoiceId>)> handler) {
    m_endedHandler = std::move(handler);
}

void Mixer::push(Command command) {
    const std::lock_guard lock{m_queueLock};
    m_queue.push_back(std::move(command));
}

std::pair<VoiceId, std::shared_ptr<VoiceState>> Mixer::play(std::unique_ptr<Source> source,
                                                           const PlayOptions& options) {
    auto voice = std::make_unique<Voice>();
    voice->id = m_nextId++;
    voice->state = std::make_shared<VoiceState>();
    voice->state->length = source->length();
    voice->state->paused.store(options.paused);
    voice->source = std::move(source);
    voice->target = std::max(0.f, options.gain);
    voice->gain = options.fadeIn > 0 ? 0.f : voice->target;
    voice->step = options.fadeIn > 0 ? stepFor(0, voice->target, options.fadeIn) : 0.f;
    voice->state->gain.store(voice->gain);
    voice->pan = std::clamp(options.pan, -1.f, 1.f);
    voice->loop = options.loop;
    voice->paused = options.paused;
    voice->rate = heldRate(options.rate);
    if (voice->rate != 1) voice->takeStretch(std::make_unique<TimeStretch>());
    auto result = std::pair{voice->id, voice->state};
    Command c = Command::of(Command::Kind::Play, voice->id);
    c.voice = std::move(voice);
    push(std::move(c));
    return result;
}

void Mixer::stop(VoiceId id, float fade) { push(Command::of(Command::Kind::Stop, id, fade)); }
void Mixer::pause(VoiceId id) { push(Command::of(Command::Kind::Pause, id)); }
void Mixer::resume(VoiceId id) { push(Command::of(Command::Kind::Resume, id)); }
void Mixer::fade(VoiceId id, float gain, float seconds) {
    push(Command::of(Command::Kind::Fade, id, std::max(0.f, gain), seconds));
}
void Mixer::setPan(VoiceId id, float pan) {
    push(Command::of(Command::Kind::Pan, id, std::clamp(pan, -1.f, 1.f)));
}
void Mixer::setLoop(VoiceId id, bool loop) {
    push(Command::of(Command::Kind::Loop, id, loop ? 1.f : 0.f));
}
void Mixer::setRate(VoiceId id, double rate) {
    rate = heldRate(rate);
    Command c = Command::of(Command::Kind::Rate, id, static_cast<float>(rate));
    if (rate != 1) c.stretch = std::make_unique<TimeStretch>();
    push(std::move(c));
}
void Mixer::seek(VoiceId id, std::uint64_t frame) { push(Command::of(Command::Kind::Seek, id, 0, 0, frame)); }
void Mixer::stopAll() { push(Command::of(Command::Kind::StopAll, 0)); }
void Mixer::setMasterGain(float gain) { m_master.store(std::max(0.f, gain)); }

Mixer::Voice* Mixer::find(VoiceId id) {
    for (auto& v : m_voices)
        if (v->id == id) return v.get();
    return nullptr;
}

void Mixer::apply(Command& c) {
    using K = Command::Kind;
    if (c.kind == K::Play) {
        m_voices.push_back(std::move(c.voice));
        return;
    }
    if (c.kind == K::StopAll) {
        for (auto& v : m_voices) v->state->playing.store(false);
        m_voices.clear();
        return;
    }
    Voice* v = find(c.id);
    if (!v) return;
    switch (c.kind) {
    case K::Stop:
        v->target = 0;
        v->stopAtTarget = true;
        // A paused voice is silent: nothing to fade, and render() skips it, so a fade would never end it.
        if (c.a > 0 && !v->paused) {
            v->step = stepFor(v->gain, 0, c.a);
        } else {
            v->gain = 0;
            v->step = 0;
            v->paused = false; // so render() ends it now
        }
        break;
    case K::Pause:
        if (v->stopAtTarget) { // fading out to stop: paused, the fade would never end it; it ends now
            v->gain = 0;
            v->step = 0;
            break;
        }
        v->paused = true;
        v->state->paused.store(true);
        break;
    case K::Resume:
        v->paused = false;
        v->state->paused.store(false);
        break;
    case K::Fade:
        v->target = c.a;
        v->step = stepFor(v->gain, c.a, c.b);
        v->stopAtTarget = false;
        break;
    case K::Pan: v->pan = c.a; break;
    case K::Loop: v->loop = c.a != 0; break;
    case K::Rate:
        v->rate = static_cast<double>(c.a);
        if (c.stretch && !v->stretch) v->takeStretch(std::move(c.stretch));
        break;
    case K::Seek:
        if (v->source->seek(c.frame)) {
            v->position = v->source->length() ? std::min(c.frame, *v->source->length()) : c.frame;
            v->restart();
            v->state->position.store(v->position);
        }
        break;
    default: break;
    }
}

void Mixer::render(float* out, std::size_t frames) {
    {
        const std::lock_guard lock{m_queueLock};
        std::swap(m_queue, m_applying);
    }
    for (auto& c : m_applying) apply(c);
    m_applying.clear(); // the commands' voices were moved out; the rest frees at most a stretcher too many

    std::fill_n(out, frames * mixChannels, 0.f);
    if (m_held.load()) return;
    if (m_scratch.size() < frames * mixChannels) m_scratch.resize(frames * mixChannels);

    m_ended.clear();
    for (auto& v : m_voices) {
        if (v->paused) continue;
        // Balance: the far side drops linearly, the near side stays at 1 (centre: both at unity).
        const float left = std::min(1.f, 1.f - v->pan);
        const float right = std::min(1.f, 1.f + v->pan);
        const auto stopped = [&] { return v->stopAtTarget && v->step == 0 && v->gain <= v->target; };
        std::size_t done = 0;
        bool finished = stopped();
        bool emptyPass = false; // the last read after a loop's seek gave nothing: an empty source
        while (done < frames && !finished) {
            const std::size_t got = v->stretch ? v->readStretched(m_scratch.data(), frames - done)
                                               : v->source->read(m_scratch.data(), frames - done);
            for (std::size_t i = 0; i < got; ++i) {
                if (v->step != 0) {
                    v->gain += v->step;
                    if ((v->step > 0 && v->gain >= v->target) || (v->step < 0 && v->gain <= v->target)) {
                        v->gain = v->target;
                        v->step = 0;
                    }
                }
                float* o = out + (done + i) * mixChannels;
                o[0] += m_scratch[i * mixChannels] * v->gain * left;
                o[1] += m_scratch[i * mixChannels + 1] * v->gain * right;
            }
            done += got;
            if (!v->stretch) v->position += got;
            if (stopped()) {
                finished = true;
            } else if (done < frames) { // the source ran out
                if (v->stretch || !v->loop || (got == 0 && emptyPass) || !v->source->seek(0)) {
                    finished = true;
                } else {
                    v->position = 0;
                    emptyPass = got == 0;
                }
            }
        }
        v->state->position.store(v->position);
        v->state->gain.store(v->gain);
        if (finished) {
            v->state->paused.store(false); // a paused voice stopped: it isn't paused any more, it ended
            v->state->playing.store(false);
            m_ended.push_back(v->id);
        }
    }
    if (!m_ended.empty()) {
        std::erase_if(m_voices, [](const auto& v) { return !v->state->playing.load(); });
        if (m_endedHandler) m_endedHandler(m_ended);
    }

    const float master = m_master.load();
    for (std::size_t i = 0; i < frames * mixChannels; ++i) out[i] = std::clamp(out[i] * master, -1.f, 1.f);
}

} // namespace imlui::audio
