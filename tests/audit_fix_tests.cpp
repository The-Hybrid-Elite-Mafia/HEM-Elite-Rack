// What the control audit of December 2026 found, one test per finding. They use a plug-in only the way a
// project does: its saved values, its controls and its sound.
#include "Harness.hpp"
#include "Signals.hpp"

#include "Chain.hpp"
#include "hem/rack/Hideout.hpp"
#include "hem/rack/Plugins.hpp"
#include "hem/rack/Streets.hpp"
#include "hem/rack/Tape.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace hem::test {
namespace {
using Sets = std::initializer_list<std::pair<const char*, float>>;
using Fx = std::unique_ptr<hc::fx::Effect>;

void put(hc::fx::Effect& e, const char* id, float v) {
    const int i = paramIndex(e, id);
    CHECK(i >= 0);
    e.set(i, v);
}
Fx fresh(const char* name, Sets sets = {}) {
    Fx e = rack::findPlugin(name)->create();
    for (const auto& [id, v] : sets) put(*e, id, v);
    e->prepare(48000.0, 512);
    return e;
}
// Save and reload exactly as the rack app does it: values to text, text to a new plug-in.
Fx reloaded(const char* name, const hc::fx::Effect& e) {
    app::SlotState st;
    st.name = name;
    const auto ps = e.params();
    for (std::size_t i = 0; i < ps.size(); ++i) st.values.emplace_back(ps[i].id, e.get(static_cast<int>(i)));
    const auto back = app::chainFromText(app::chainToText({st}));
    CHECK(back.size() == 1);
    return app::makePlugin(back.at(0));
}
double levelAfter(hc::fx::Effect& e, float amp) {   // settled level of a 1 kHz tone
    Stereo s = sine(1000, 1.0, amp);
    run(e, s);
    return db(rms(s.l, 36000, 12000));
}
// the level of the first sound out after a start (latency skipped): a hidden gain must not fade in
double levelAtStart(hc::fx::Effect& e, float amp) {
    Stereo s = sine(1000, 0.5, amp);
    run(e, s);
    return db(rms(s.l, e.latency() + 240, 480));
}
void press(hc::fx::Effect& e, const char* id) { put(e, id, e.get(paramIndex(e, id)) >= 0.5f ? 0.0f : 1.0f); }

// 1. TRIM --------------------------------------------------------------------------------------------
void trimIsKept() {
    std::printf("[audit] TRIM: the hidden gain is saved, and kept when playback restarts\n");
    struct Case { const char* name; Sets sets; };
    const Case cases[] = {
        {"BOTTOM LINE", {{"b2gain", 1.0f}}}, {"STRAIGHT SHOOTER", {{"b3gain", 1.0f}}}, {"TEN TOES", {}}, {"FOUR KINGS", {{"range2", 1.0f}}},
        {"THE CHAIRMAN", {{"midgain", 1.0f}}}, {"HAYMAKER", {}}, {"STRAIGHT EDGE", {{"gain2", 1.0f}}}, {"SMOOTH TALKER", {}}};
    for (const Case& c : cases)
        for (int presses : {1, 2}) {   // twice: the button is back where it started, the gain is not
            Fx e = fresh(c.name, c.sets);
            const double plain = levelAfter(*e, 0.4f);
            for (int k = 0; k < presses; ++k) { press(*e, "trim"); (void)levelAfter(*e, 0.4f); }
            const double trimmed = levelAfter(*e, 0.4f);
            Fx again = reloaded(c.name, *e);
            const double opened = levelAfter(*again, 0.4f);
            again->reset();
            const double openedStart = levelAtStart(*again, 0.4f);
            e->reset();
            const double restartedStart = levelAtStart(*e, 0.4f), restarted = levelAfter(*e, 0.4f);
            std::printf("  %-16s pressed %dx: %+.2f dB; reopened %+.2f, restarted %+.2f, first 10 ms %+.2f / %+.2f\n", c.name, presses, trimmed - plain,
                        opened - plain, restarted - plain, openedStart - plain, restartedStart - plain);
            CHECK(trimmed > plain + 3.0);
            CHECK(std::fabs(opened - trimmed) < 0.05);
            CHECK(std::fabs(restarted - trimmed) < 0.05);
            CHECK(std::fabs(openedStart - trimmed) < 0.5);
            CHECK(std::fabs(restartedStart - trimmed) < 0.5);
        }
    // a project or preset loaded over a playing plug-in is not a push of the button
    Fx e = fresh("HAYMAKER"), other = fresh("HAYMAKER");
    (void)levelAfter(*e, 0.4f);
    press(*e, "trim");
    const double want = levelAfter(*e, 0.4f);
    (void)levelAfter(*other, 0.1f);
    for (std::size_t i = 0; i < e->params().size(); ++i) other->set(static_cast<int>(i), e->get(static_cast<int>(i)));
    const double got = levelAfter(*other, 0.4f);
    std::printf("  loaded while playing: %+.2f dB, wanted %+.2f\n", got, want);
    CHECK(std::fabs(got - want) < 0.05);
}

// 2. TAP and TIE ---------------------------------------------------------------------------------------
// when the loudest thing after the click itself comes out (ms)
double echoMs(hc::fx::Effect& e, double seconds, std::size_t skip = 48) {
    Stereo s(static_cast<std::size_t>(seconds * 48000.0));
    s.l[0] = s.r[0] = 0.5f;
    run(e, s);
    std::size_t at = skip;
    for (std::size_t i = skip; i < s.size(); ++i)
        if (std::fabs(s.l[i]) > std::fabs(s.l[at])) at = i;
    return (static_cast<double>(at) - e.latency()) / 48.0;
}
void idle(hc::fx::Effect& e, std::size_t n) {
    Stereo s(n);
    run(e, s, 48);
}
void tapIsKept() {
    std::printf("[audit] DEAD DROP, SIX SHOOTER: the tapped time is saved\n");
    struct Case { const char* name; const char* tap; const char* knob; float other; double tapMs, echo; Sets sets; };
    const Case cases[] = {
        {"DEAD DROP", "tap", "time", 250.0f, 400, 400, {{"sync", 2}, {"mix", 100}, {"feedback", 0}, {"analog", 0}}},
        {"DEAD DROP", "tap", "bpm", 90.0f, 400, 300, {{"sync", 1}, {"mix", 100}, {"feedback", 0}, {"analog", 0}}},   // the note is 1/8 D
        {"DEAD DROP", "tap", "note", 3.0f, 400, 375, {{"sync", 0}, {"mix", 100}, {"feedback", 0}, {"analog", 0}, {"note", 13}}},   // the nearest note
        {"SIX SHOOTER", "tap", "bpm", 100.0f, 350, 175, {{"sync", 1}, {"grid", 3}, {"snap", 1}, {"tap1on", 1}, {"tap1delay", 100}, {"directon", 0}, {"tap1gain", 0}}}};
    for (const Case& c : cases) {
        Fx e = fresh(c.name, c.sets);
        idle(*e, 4800);
        press(*e, c.tap);
        idle(*e, static_cast<std::size_t>(c.tapMs * 48.0));
        press(*e, c.tap);
        idle(*e, 48000);
        const double live = echoMs(*e, 1.5);
        Fx again = reloaded(c.name, *e);
        idle(*again, 48000);
        const double opened = echoMs(*again, 1.5);
        e->reset();
        const double restarted = echoMs(*e, 1.5);
        put(*again, c.knob, c.other);   // the knob takes over from the taps, and that is saved too
        idle(*again, 48000);
        const double knob = echoMs(*again, 2.5);
        Fx third = reloaded(c.name, *again);
        const double knobOpened = echoMs(*third, 2.5);
        std::printf("  %-12s tapped %.0f ms: echo %.1f, reopened %.1f, restarted %.1f; %s moved %.1f, reopened %.1f\n", c.name, c.tapMs, live, opened, restarted,
                    c.knob, knob, knobOpened);
        CHECK(std::fabs(live - c.echo) < 1.0);
        CHECK(std::fabs(opened - live) < 0.1);
        CHECK(std::fabs(restarted - live) < 0.1);
        CHECK(std::fabs(knob - live) > 10.0);
        CHECK(std::fabs(knobOpened - knob) < 0.1);
    }
}
// how far SWERVE's sweep swings: the spread (ms) of the click's echo over one turn of the LFO
double swingMs(hc::fx::Effect& e) {
    Stereo s(static_cast<std::size_t>(48000 * 1.2));
    for (std::size_t i = 9600; i < s.size(); i += 2400) s.l[i] = s.r[i] = 0.5f;
    run(e, s);
    double lo = 1e9, hi = -1e9;
    for (std::size_t i = 9600; i + 2400 <= s.size(); i += 2400) {
        double sum = 0, at = 0;
        for (std::size_t k = 0; k < 2400; ++k) { const double a = std::fabs(s.l[i + k]); sum += a; at += a * static_cast<double>(k); }
        at /= std::max(sum, 1e-9) * 48.0;
        lo = std::min(lo, at);
        hi = std::max(hi, at);
    }
    return hi - lo;
}
void tieIsKept() {
    std::printf("[audit] SWERVE: what TIE holds is saved\n");
    const Sets sets = {{"delay", 10}, {"depth", 25}, {"rate", 1}, {"feedback", 0}, {"mix", 100}, {"tie", 1}};
    Fx e = fresh("SWERVE", sets);
    const double before = swingMs(*e);
    put(*e, "rate", 2.0f);   // twice the rate: TIE halves the swing
    idle(*e, 48000);
    const double live = swingMs(*e);
    Fx again = reloaded("SWERVE", *e);
    const double opened = swingMs(*again);
    e->reset();
    const double restarted = swingMs(*e);
    put(*again, "rate", 1.0f);   // and it still ties after the reload
    idle(*again, 48000);
    const double back = swingMs(*again);
    put(*again, "tie", 0.0f);
    put(*again, "rate", 2.0f);
    idle(*again, 48000);
    Fx loose = reloaded("SWERVE", *again);
    const double off = swingMs(*loose);
    std::printf("  swing: rate 1 %.2f ms, rate 2 %.2f, reopened %.2f, restarted %.2f, back to rate 1 %.2f; TIE off, rate 2 %.2f\n", before, live, opened, restarted,
                back, off);
    CHECK(std::fabs(before - 5.0) < 0.3 && std::fabs(live - 2.5) < 0.3);
    CHECK(std::fabs(opened - live) < 0.15);
    CHECK(std::fabs(restarted - live) < 0.15);
    CHECK(std::fabs(back - before) < 0.15);
    CHECK(std::fabs(off - before) < 0.3);
}

// 3. BODY DOUBLE ----------------------------------------------------------------------------------------
void voicesOnTime() {
    std::printf("[audit] BODY DOUBLE: a voice plays when its DELAY says\n");
    for (int range : {1, 0})
        for (int v = 1; v <= 4; ++v)
            for (float ms : {30.0f, 50.0f, 80.0f, 100.0f}) {
                const std::string k = "v" + std::to_string(v);
                Fx e = fresh("BODY DOUBLE", {{"directon", 0}, {"range", static_cast<float>(range)}});
                put(*e, (k + "on").c_str(), 1);
                put(*e, (k + "delay").c_str(), ms);
                put(*e, (k + "detune").c_str(), 0);
                put(*e, (k + "pan").c_str(), 0);
                e->reset();
                const double got = echoMs(*e, 0.3);
                if (v == 1) std::printf("  lowest note %s Hz, label %.0f ms: %.2f ms\n", range ? "80" : "20", ms, got);
                CHECK(std::fabs(got - ms) < 0.1);
            }
    // DRY IN TIME: counted from the dry sound, any delay from 0 up; and each repeat of FEEDBACK is one DELAY later
    for (float ms : {0.0f, 3.0f, 9.0f, 40.0f}) {
        Fx dry = fresh("BODY DOUBLE", {{"aligndirect", 1}, {"directgain", -1}});
        Fx wet = fresh("BODY DOUBLE", {{"aligndirect", 1}, {"directon", 0}, {"v1on", 1}, {"v1delay", ms}, {"v1detune", 0}, {"v1pan", 0}});
        const double d = echoMs(*dry, 0.3, 0), w = echoMs(*wet, 0.3, 0);
        std::printf("  dry in time, label %.0f ms: %.2f ms after the dry\n", ms, w - d);
        CHECK(std::fabs(w - d - ms) < 0.1);
    }
    for (float align : {0.0f, 1.0f}) {
        Fx e = fresh("BODY DOUBLE", {{"aligndirect", align}, {"directon", 0}, {"v1on", 1}, {"v1delay", 40}, {"v1detune", 0}, {"v1feedback", 80}, {"v1pan", 0}});
        Stereo s(14400);
        s.l[0] = s.r[0] = 0.5f;
        run(*e, s);
        auto peakIn = [&](std::size_t from, std::size_t to) {
            std::size_t at = from;
            for (std::size_t i = from; i < to; ++i) if (std::fabs(s.l[i]) > std::fabs(s.l[at])) at = i;
            return static_cast<double>(at) / 48.0;
        };
        const double first = peakIn(1000, 2800), second = peakIn(2800, 5200);
        std::printf("  feedback, label 40 ms: the repeat comes %.2f ms after the first\n", second - first);
        CHECK(std::fabs(second - first - 40.0) < 0.1);
    }
}

// 4. THE RACKET --------------------------------------------------------------------------------------------
void echoesOnTheNote() {
    using namespace rack::racket;
    std::printf("[audit] THE RACKET: every SYNC NOTE of ECHO and FLIP ECHO plays its real length\n");
    constexpr double beats[] = {8.0, 4.0, 3.0, 2.0, 4.0 / 3.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.375, 0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0};
    for (double bpm : {20.0, 60.0, 120.0, 174.0, 400.0}) {
        double worstEcho = 0, worstFlip = 0, worstReverse = 0;
        for (int note = 0; note < 16; ++note) {
            const double ms = beats[note] * 60000.0 / bpm;
            auto measure = [&](Fx e) {
                e->setTempo(bpm);
                e->reset();
                return std::fabs(echoMs(*e, ms * 0.001 * 1.4 + 0.1) - ms);
            };
            const float n = static_cast<float>(note);
            worstEcho = std::max(worstEcho, measure(fresh("THE RACKET", {{"pedal", PdEcho}, {"ecmix", 100}, {"ecfeedback", 0}, {"ecstereo", 0}, {"ecsync", 1}, {"ecnote", n}})));
            worstFlip = std::max(worstFlip, measure(fresh("THE RACKET", {{"pedal", PdFlipEcho}, {"femix", 100}, {"fefeedback", 0}, {"festereo", 0}, {"fesync", 1}, {"fenote", n}, {"fereverse", 0}})));
            // REVERSE: the loudest part of a held tone comes round once per piece; two heads, so twice per NOTE.
            // A click in the middle of a piece plays back at the mirrored place: click at c, sound at 2 x (piece start) + ... - c.
            Fx rev = fresh("THE RACKET", {{"pedal", PdFlipEcho}, {"femix", 100}, {"fefeedback", 0}, {"festereo", 0}, {"fesync", 1}, {"fenote", n}, {"fereverse", 1}});
            rev->setTempo(bpm);
            rev->reset();
            if (ms < 100.0) continue;   // shorter pieces than the shifter's own window blur the click
            const auto N = static_cast<std::size_t>(ms * 48.0);
            Stereo s(N * 3);
            const std::size_t click = N - N / 10;   // a tenth of a piece before the next piece starts: played a tenth after it (+ the shifter)
            s.l[click] = s.r[click] = 0.5f;
            run(*rev, s);
            std::size_t at = click;
            for (std::size_t i = N; i < s.size(); ++i) if (std::fabs(s.l[i]) > std::fabs(s.l[at])) at = i;
            // heads start a piece at 0 and N/2: the louder playback of this click is the N/2 head's, at 2 x (3N/2) - click
            const double want = static_cast<double>(3 * N - click) + rev->latency() + 961.0;
            worstReverse = std::max(worstReverse, std::fabs(static_cast<double>(at) - want) / 48.0);
        }
        std::printf("  %.0f BPM, worst of 16 notes: ECHO %.2f ms off, FLIP ECHO %.2f ms, reversed %.2f ms\n", bpm, worstEcho, worstFlip, worstReverse);
        CHECK(worstEcho < 0.1);
        CHECK(worstFlip < 0.1);
        CHECK(worstReverse < 0.1);
    }
    // FLIP ECHO's free TIME, REVERSE off, and its repeats
    for (float sec : {0.01f, 0.015f, 0.05f, 0.25f, 0.5f, 1.0f}) {
        Fx e = fresh("THE RACKET", {{"pedal", PdFlipEcho}, {"femix", 100}, {"fefeedback", 60}, {"festereo", 0}, {"fesync", 0}, {"fetime", sec}, {"fereverse", 0}});
        const double ms = sec * 1000.0, got = echoMs(*e, sec * 1.4 + 0.02);
        e->reset();
        const double second = echoMs(*e, sec * 2.4 + 0.02, static_cast<std::size_t>(sec * 1.5 * 48000.0) + e->latency());
        std::printf("  FLIP ECHO, REVERSE off, TIME %.0f ms: %.2f ms, its repeat at %.2f ms\n", ms, got, second);
        CHECK(std::fabs(got - ms) < 0.1);
        CHECK(std::fabs(second - 2.0 * ms) < 0.1);
    }
    // turned while it plays, from and to the long notes: the new note is there within a second, and exact
    for (bool flip : {false, true})
        for (auto [from, to] : {std::pair{0, 6}, std::pair{6, 0}, std::pair{0, 1}}) {
            Fx e = flip ? fresh("THE RACKET", {{"pedal", PdFlipEcho}, {"femix", 100}, {"fefeedback", 0}, {"festereo", 0}, {"fesync", 1}, {"fereverse", 0}})
                        : fresh("THE RACKET", {{"pedal", PdEcho}, {"ecmix", 100}, {"ecfeedback", 0}, {"ecstereo", 0}, {"ecsync", 1}});
            e->setTempo(60);
            put(*e, flip ? "fenote" : "ecnote", static_cast<float>(from));
            e->reset();
            idle(*e, 9600);
            put(*e, flip ? "fenote" : "ecnote", static_cast<float>(to));
            idle(*e, 48000);
            const double ms = beats[to] * 1000.0, got = echoMs(*e, ms * 0.0012 + 0.1);
            std::printf("  %s turned from %.0f to %.0f ms while playing: %.2f ms\n", flip ? "FLIP ECHO" : "ECHO", beats[from] * 1000.0, ms, got);
            CHECK(std::fabs(got - ms) < 0.1);
        }
    // a pedal change starts clean: no echo left over from before
    Fx e = fresh("THE RACKET", {{"pedal", PdEcho}, {"ecmix", 100}, {"ecfeedback", 5}});
    Stereo s = noise(1.0, 0.3f);
    run(*e, s);
    put(*e, "pedal", PdFlipEcho);
    put(*e, "femix", 100);
    idle(*e, 4800);
    Stereo quiet(96000);
    run(*e, quiet);
    CHECK(peak(quiet) < 1e-6f);
}

// 5. ARCHIVE ---------------------------------------------------------------------------------------------------
void vuZero() {
    std::printf("[audit] ARCHIVE: VU ZERO sets the level that reads 0 VU\n");
    for (int cal = 0; cal < 4; ++cal) {
        const float zero = rack::tape::kVuCalDbfs[cal];
        Fx e = fresh("ARCHIVE", {{"vucal", static_cast<float>(cal)}});
        Stereo s = sine(1000, 3.0, std::pow(10.0f, zero / 20.0f));
        run(*e, s);
        const double out = db(toneAmp(s.l, 1000, 96000, 48000));
        std::printf("  VU ZERO %.0f dBFS: a %.1f dBFS tone reads %+.2f / %+.2f VU\n", zero, out, e->meter(0), e->meter(1));
        CHECK(std::fabs(e->meter(0) - (out - zero)) < 0.1);
        CHECK(std::fabs(e->meter(1) - (out - zero)) < 0.1);
    }
    // the sound: exactly the same at every VU ZERO, with everything at zero, with the colour on, and turned while it plays
    for (bool colour : {false, true}) {
        const Stereo in = noise(1.0, 0.3f);
        auto play = [&](int from, int to) {
            Fx e = colour ? fresh("ARCHIVE", {{"input", 9}, {"bump", 60}, {"wow", 30}}) : fresh("ARCHIVE");
            put(*e, "vucal", static_cast<float>(from));
            e->reset();
            Stereo s = in;
            const std::uint32_t half = 24064;
            for (std::uint32_t i = 0; i < s.size(); i += 512) {
                if (i == half) put(*e, "vucal", static_cast<float>(to));
                e->process(s.l.data() + i, s.r.data() + i, std::min<std::uint32_t>(512, static_cast<std::uint32_t>(s.size()) - i));
            }
            return s;
        };
        const Stereo ref = play(2, 2);
        float most = 0;
        for (auto [from, to] : {std::pair{0, 0}, std::pair{1, 1}, std::pair{3, 3}, std::pair{2, 0}, std::pair{0, 3}}) {
            const Stereo s = play(from, to);
            for (std::size_t i = 0; i < s.size(); ++i) most = std::max({most, std::fabs(s.l[i] - ref.l[i]), std::fabs(s.r[i] - ref.r[i])});
        }
        std::printf("  colour %s: VU ZERO changes the sound by %.3g at most\n", colour ? "on" : "off", most);
        CHECK(most == 0.0f);
    }
}
} // namespace

void testAuditFixes() {
    trimIsKept();
    tapIsKept();
    tieIsKept();
    voicesOnTime();
    echoesOnTheNote();
    vuZero();
}

} // namespace hem::test
