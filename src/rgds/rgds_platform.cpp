// SPDX-License-Identifier: GPL-3.0-or-later
// RG DS (ROCKNIX) implementation of the Miyoo port's hardware seam
// (miyoo_platform.hpp + audio_sink.hpp): the picture and the sound go through
// the firmware's own SDL2, the buttons are read straight from evdev and handed
// on under the Miyoo's key codes, so the port's control code runs unchanged.
//
// The engine links its own static SDL3 (dummy video driver, events only), and
// SDL2 has the same symbol names, so SDL2 is dlopen'd and never linked.
#include "miyoo_platform.hpp"
#include "audio_sink.hpp"
#include "audio_ring.h"
#include "async_present.hpp"
#include "fb_convert.hpp"
#define SDL_DISABLE_IMMINTRIN_H   // the headers are the PC's own SDL2 package
#define SDL_DISABLE_MMINTRIN_H
#define SDL_DISABLE_XMMINTRIN_H
#define SDL_DISABLE_EMMINTRIN_H
#define SDL_DISABLE_PMMINTRIN_H
#include <SDL2/SDL.h>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Sdl2 {
#define D2_SDL2(name) decltype(&::SDL_##name) name = nullptr
    D2_SDL2(InitSubSystem); D2_SDL2(QuitSubSystem); D2_SDL2(GetError); D2_SDL2(SetHint);
    D2_SDL2(CreateWindow); D2_SDL2(DestroyWindow); D2_SDL2(ShowCursor); D2_SDL2(PollEvent);
    D2_SDL2(CreateRenderer); D2_SDL2(DestroyRenderer); D2_SDL2(GetRendererInfo); D2_SDL2(RenderSetLogicalSize);
    D2_SDL2(CreateTexture); D2_SDL2(DestroyTexture); D2_SDL2(UpdateTexture);
    D2_SDL2(RenderClear); D2_SDL2(RenderCopy); D2_SDL2(RenderPresent);
    D2_SDL2(OpenAudioDevice); D2_SDL2(CloseAudioDevice); D2_SDL2(PauseAudioDevice);
#undef D2_SDL2
    Sdl2() {
        void* lib = dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!lib) throw std::runtime_error(std::string("SDL2: ") + dlerror());
        const auto load = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(dlsym(lib, name));
            if (!f) throw std::runtime_error(std::string("SDL2 has no ") + name);
        };
#define D2_SDL2(name) load(name, "SDL_" #name)
        D2_SDL2(InitSubSystem); D2_SDL2(QuitSubSystem); D2_SDL2(GetError); D2_SDL2(SetHint);
        D2_SDL2(CreateWindow); D2_SDL2(DestroyWindow); D2_SDL2(ShowCursor); D2_SDL2(PollEvent);
        D2_SDL2(CreateRenderer); D2_SDL2(DestroyRenderer); D2_SDL2(GetRendererInfo); D2_SDL2(RenderSetLogicalSize);
        D2_SDL2(CreateTexture); D2_SDL2(DestroyTexture); D2_SDL2(UpdateTexture);
        D2_SDL2(RenderClear); D2_SDL2(RenderCopy); D2_SDL2(RenderPresent);
        D2_SDL2(OpenAudioDevice); D2_SDL2(CloseAudioDevice); D2_SDL2(PauseAudioDevice);
#undef D2_SDL2
    }
};
Sdl2& sdl() { static Sdl2 lib; return lib; }

constexpr unsigned kWidth = 640, kHeight = 480;

// The pad's evdev codes (physical labels, same layout as the Miyoo's) -> the Miyoo's keys.
struct KeyMap { unsigned from, to; };
constexpr KeyMap kKeys[]{
    { BTN_SOUTH, KEY_LEFTCTRL }, { BTN_EAST, KEY_SPACE },         // B, A
    { BTN_WEST, KEY_LEFTALT }, { BTN_NORTH, KEY_LEFTSHIFT },      // Y, X
    { BTN_TL, KEY_E }, { BTN_TR, KEY_T }, { BTN_TL2, KEY_TAB }, { BTN_TR2, KEY_BACKSPACE },
    { BTN_SELECT, KEY_RIGHTCTRL }, { BTN_START, KEY_ENTER },
    { BTN_MODE, KEY_ESC }, { BTN_Z, KEY_ESC },                    // the function key, the Home key: MENU
    { BTN_DPAD_UP, KEY_UP }, { BTN_DPAD_DOWN, KEY_DOWN }, { BTN_DPAD_LEFT, KEY_LEFT }, { BTN_DPAD_RIGHT, KEY_RIGHT },
};
}

namespace d2mini {
namespace { std::unique_ptr<Platform> active; }
const char* allocation_phase = "startup";
Platform* current() { return active.get(); }
void enable() { active = std::make_unique<Platform>(); }
void memory_checkpoint(const char* phase) { __atomic_store_n(&allocation_phase, phase, __ATOMIC_RELAXED); }

struct Platform::Impl {
    struct Pad {
        int fd = -1;
        std::array<bool, KEY_MAX + 1> held{};
        bool resync = false;
        int stick[4]{};               // left and right stick, raw
        int centre[4]{}, half[4]{};   // from EVIOCGABS; half = 0: no such axis
    };
    static constexpr unsigned kAxes[4]{ ABS_X, ABS_Y, ABS_RX, ABS_RY };
    std::vector<Pad> pads;
    // The bottom screen's touch panel, read like the pad: sway's own touch events would move the focus.
    struct Touch { int fd = -1, x = 0, y = 0; bool down = false, pressed = false; } touch;
    std::optional<std::array<int, 2>> tap;   // a finger landed during the last poll(), 640x480
    void open_touch() {
        for (int i = 0; i < 16 && touch.fd < 0; ++i) {
            const auto event = "event" + std::to_string(i);
            char where[PATH_MAX]{};
            // The two panels have the same name; the bottom one sits on this bus.
            if (!realpath(("/sys/class/input/" + event).c_str(), where) || !std::strstr(where, "fe5e0000.i2c")) continue;
            touch.fd = open(("/dev/input/" + event).c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            input_absinfo info{};
            if (touch.fd >= 0 && ioctl(touch.fd, EVIOCGABS(ABS_MT_POSITION_X), &info) < 0) { close(touch.fd); touch.fd = -1; }
            // The kernel sends no coordinate equal to the last one: start from what it holds.
            for (auto [code, value] : { std::pair{ ABS_MT_POSITION_X, &touch.x }, std::pair{ ABS_MT_POSITION_Y, &touch.y } }) {
                std::array<std::int32_t, 2> slot{ code, 0 };   // struct input_mt_request_layout, slot 0
                if (touch.fd >= 0 && ioctl(touch.fd, EVIOCGMTSLOTS(sizeof(slot)), slot.data()) >= 0) *value = slot[1];
            }
            if (touch.fd >= 0) std::printf("touch: %s\n", event.c_str());
        }
    }
    void read_touch() {
        tap.reset();
        input_event event{};
        while (touch.fd >= 0 && ::read(touch.fd, &event, sizeof(event)) == ssize_t(sizeof(event))) {
            if (event.type == EV_ABS && (event.code == ABS_X || event.code == ABS_MT_POSITION_X)) touch.x = event.value;
            else if (event.type == EV_ABS && (event.code == ABS_Y || event.code == ABS_MT_POSITION_Y)) touch.y = event.value;
            else if (event.type == EV_KEY && event.code == BTN_TOUCH) { touch.pressed = event.value && !touch.down; touch.down = event.value; }
            else if (event.type == EV_SYN && event.code == SYN_REPORT && touch.pressed) { tap = { touch.x, touch.y }; touch.pressed = false; }
        }
    }
    std::array<float, 2> right_stick{};   // -1..1
    std::array<bool, 4> stick_dpad{};   // up, down, left, right
    std::array<bool, KEY_MAX + 1> keys{};
    bool quit = false;
    float deadzone = 0.4f;
    struct Display {
        SDL_Window* window = nullptr;
        SDL_Renderer* renderer = nullptr;
        SDL_Texture* texture = nullptr;
    };
    Display top, bottom;   // bottom: no window unless D2D_BOTTOM_SCREEN is set
    std::mutex bottom_mutex;
    std::vector<std::uint8_t> bottom_frame;   // the bottom screen's next picture, 800x600 RGBA
    bool bottom_due = false;
    std::vector<std::uint8_t> picture = std::vector<std::uint8_t>(kWidth * kHeight * 4);
    FrameFormat format{ kWidth, kHeight, kWidth * 4, 32, {16, 8}, {8, 8}, {0, 8}, {24, 8} };

    void open_pads() {
        DIR* dir = opendir("/dev/input");
        if (!dir) return;
        while (const auto* entry = readdir(dir)) {
            if (std::strncmp(entry->d_name, "event", 5) != 0) continue;
            Pad pad;
            pad.fd = open((std::string("/dev/input/") + entry->d_name).c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (pad.fd < 0) continue;
            char name[128]{};
            ioctl(pad.fd, EVIOCGNAME(sizeof(name) - 1), name);
            if (std::strncmp(name, "retrogame_joypad", 16) != 0 && std::strcmp(name, "adc-keys-home") != 0) { close(pad.fd); continue; }
            for (int axis = 0; axis < 4; ++axis) {
                input_absinfo info{};
                if (ioctl(pad.fd, EVIOCGABS(kAxes[axis]), &info) < 0 || info.maximum <= info.minimum) continue;
                pad.centre[axis] = (info.maximum + info.minimum) / 2;
                pad.half[axis] = (info.maximum - info.minimum) / 2;
                pad.stick[axis] = info.value;
            }
            std::printf("input: %s (%s), stick range %d\n", entry->d_name, name, pad.half[0]);
            reconcile(pad);
            pads.push_back(pad);
        }
        closedir(dir);
        if (pads.empty()) std::fprintf(stderr, "input: no built-in pad found\n");
    }
    static void reconcile(Pad& pad) {
        std::array<unsigned long, (KEY_MAX + 8 * sizeof(unsigned long)) / (8 * sizeof(unsigned long))> bits{};
        pad.held.fill(false);
        if (ioctl(pad.fd, EVIOCGKEY(sizeof(bits)), bits.data()) >= 0)
            for (unsigned i = 0; i <= KEY_MAX; ++i) pad.held[i] = bits[i / (8 * sizeof(unsigned long))] >> (i % (8 * sizeof(unsigned long))) & 1;
        for (int axis = 0; axis < 4; ++axis) {
            input_absinfo info{};
            if (pad.half[axis] && ioctl(pad.fd, EVIOCGABS(kAxes[axis]), &info) >= 0) pad.stick[axis] = info.value;
        }
    }
    static void read(Pad& pad) {
        input_event event{};
        for (;;) {
            const auto bytes = ::read(pad.fd, &event, sizeof(event));
            if (bytes < 0 && errno == EINTR) continue;
            if (bytes != ssize_t(sizeof(event))) break;
            if (event.type == EV_SYN && event.code == SYN_DROPPED) { pad.resync = true; continue; }
            if (pad.resync) {
                if (event.type == EV_SYN && event.code == SYN_REPORT) { reconcile(pad); pad.resync = false; }
                continue;
            }
            if (event.type == EV_KEY && event.code <= KEY_MAX) pad.held[event.code] = event.value != 0;
            else if (event.type == EV_ABS)
                for (int axis = 0; axis < 4; ++axis) if (event.code == kAxes[axis]) pad.stick[axis] = event.value;
        }
    }
    // The left stick as a d-pad: eight 45-degree sectors, let go a little
    // closer to the centre than it is taken so it doesn't flicker at the edge.
    void step_stick(const Pad& pad) {
        const float x = pad.half[0] ? float(pad.stick[0] - pad.centre[0]) / float(pad.half[0]) : 0.f;
        const float y = pad.half[1] ? float(pad.stick[1] - pad.centre[1]) / float(pad.half[1]) : 0.f;
        const bool was = std::ranges::find(stick_dpad, true) != stick_dpad.end();
        const float need = was ? deadzone * 0.8f : deadzone;
        stick_dpad.fill(false);
        if (x * x + y * y < need * need) return;
        constexpr float kSector = 0.41421356f;   // tan(22.5 degrees)
        const float ax = std::abs(x), ay = std::abs(y);
        if (ay > ax * kSector) stick_dpad[y < 0 ? 0 : 1] = true;
        if (ax > ay * kSector) stick_dpad[x < 0 ? 2 : 3] = true;
    }
    // Everything that draws lives on this one thread: the GL context belongs to
    // it. The game goes on with its next frame meanwhile (the A55s are slow).
    std::unique_ptr<AsyncPresenter> presenter;
    std::vector<std::uint8_t> bottom_drawing;   // the presenter's side of bottom_frame
    void draw(std::span<const std::uint8_t> rgba, unsigned width, unsigned height) {
        if (!width) {   // the last job
            for (auto* display : { &bottom, &top }) {
                if (display->texture) sdl().DestroyTexture(display->texture);
                if (display->renderer) sdl().DestroyRenderer(display->renderer);
                display->texture = nullptr; display->renderer = nullptr;
            }
            return;
        }
        show(top, rgba, width, height);
        if (!bottom.window) return;
        {
            std::lock_guard lock(bottom_mutex);
            if (!bottom_due) return;
            bottom_due = false;
            bottom_drawing.swap(bottom_frame);
        }
        show(bottom, bottom_drawing, 800, 600);
    }
    void show(Display& display, std::span<const std::uint8_t> rgba, unsigned width, unsigned height) {
        auto& s = sdl();
        if (!display.renderer) {
            const auto fail = [&](const char* what) { throw std::runtime_error(std::string(what) + ": " + s.GetError()); };
            display.renderer = s.CreateRenderer(display.window, -1, 0);
            if (!display.renderer) fail("SDL2 renderer");
            s.RenderSetLogicalSize(display.renderer, kWidth, kHeight);
            display.texture = s.CreateTexture(display.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kWidth, kHeight);
            if (!display.texture) fail("SDL2 texture");
            SDL_RendererInfo info{};
            s.GetRendererInfo(display.renderer, &info);
            std::printf("%s screen: %ux%u through SDL2 (%s), filter %s\n", &display == &top ? "top" : "bottom", kWidth, kHeight,
                        info.name ? info.name : "?", frame_filter_detail::available() ? "neon" : "scalar");
            std::fflush(stdout);
        }
        convert_frame(rgba, width, height, picture, format, false, g_smooth_frame);
        s.UpdateTexture(display.texture, nullptr, picture.data(), int(kWidth * 4));
        s.RenderClear(display.renderer);
        s.RenderCopy(display.renderer, display.texture, nullptr, nullptr);
        s.RenderPresent(display.renderer);
    }
    ~Impl() {
        for (auto& pad : pads) close(pad.fd);
        if (touch.fd >= 0) close(touch.fd);
        try { if (presenter) { presenter->submit_copy({}, 0, 0); presenter->flush(); } }
        catch (const std::exception& error) { std::fprintf(stderr, "display: %s\n", error.what()); }
        presenter.reset();
        for (auto* display : { &bottom, &top }) if (display->window) sdl().DestroyWindow(display->window);
        sdl().QuitSubSystem(SDL_INIT_VIDEO);
        rusage usage{}; getrusage(RUSAGE_SELF, &usage);
        std::printf("exit: peak_rss_kib=%ld\n", usage.ru_maxrss);
    }
};

Platform::Platform() : impl_(std::make_unique<Impl>()) {
    auto& p = *impl_;
    if (const char* text = std::getenv("D2D_STICK_DEADZONE")) p.deadzone = std::clamp(float(std::atof(text)) / 100.f, 0.1f, 0.9f);
    p.open_pads();
    auto& s = sdl();
    const auto fail = [&](const char* what) { throw std::runtime_error(std::string(what) + ": " + s.GetError()); };
    s.SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");   // the engine handles SIGTERM itself (it saves)
    if (s.InitSubSystem(SDL_INIT_VIDEO) < 0) fail("SDL2 video");
    p.top.window = s.CreateWindow("Diablo II", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kWidth, kHeight, SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!p.top.window) fail("SDL2 window");
    // The map and the HUD: a second window, which sway puts on the bottom screen by its title (see the launcher).
    if (const char* wanted = std::getenv("D2D_BOTTOM_SCREEN"); wanted && *wanted == '1') {
        p.bottom.window = s.CreateWindow("Diablo II Bottom", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kWidth, kHeight, SDL_WINDOW_BORDERLESS);
        if (!p.bottom.window) std::fprintf(stderr, "bottom screen: %s\n", s.GetError());
        else {   // black until the game has something to show: a window without a picture is not mapped
            p.bottom_frame.assign(800u * 600u * 4u, 0);
            p.bottom_due = true;
            p.open_touch();
        }
    }
    s.ShowCursor(SDL_DISABLE);
    p.presenter = std::make_unique<AsyncPresenter>(
        [&p](std::span<const std::uint8_t> rgba, unsigned width, unsigned height) { p.draw(rgba, width, height); });
}
Platform::~Platform() = default;

void Platform::poll() {
    auto& p = *impl_;
    SDL_Event event;
    while (sdl().PollEvent(&event)) if (event.type == SDL_QUIT) p.quit = true;
    p.read_touch();
    p.keys.fill(false);
    for (auto& pad : p.pads) {
        Impl::read(pad);
        for (const auto& key : kKeys) if (pad.held[key.from]) p.keys[key.to] = true;
        if (pad.half[0]) p.step_stick(pad);
        for (int i = 0; i < 2; ++i)
            if (pad.half[2 + i]) p.right_stick[i] = std::clamp(float(pad.stick[2 + i] - pad.centre[2 + i]) / float(pad.half[2 + i]), -1.f, 1.f);
    }
    // Opposite d-pad and stick directions would cancel out: the d-pad wins.
    constexpr unsigned kDirections[]{ KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT };
    if (!p.keys[KEY_UP] && !p.keys[KEY_DOWN] && !p.keys[KEY_LEFT] && !p.keys[KEY_RIGHT])
        for (unsigned i = 0; i < 4; ++i) p.keys[kDirections[i]] = p.stick_dpad[i];
}
bool Platform::held(unsigned key) const { return key <= KEY_MAX && impl_->keys[key]; }
std::array<float, 2> Platform::right_stick() const { return impl_->right_stick; }
bool Platform::exiting() const { return impl_->quit || (held(KEY_ESC) && held(KEY_RIGHTCTRL)); }

void Platform::present(std::span<const std::uint8_t> rgba, unsigned width, unsigned height) {
    if (!width || !height || rgba.size() != std::uint64_t(width) * height * 4) throw std::runtime_error("Invalid source framebuffer");
    impl_->presenter->submit_copy(rgba, width, height);
}
void Platform::present_swap(std::vector<std::uint8_t>& rgba, unsigned width, unsigned height) {
    if (!width || !height || rgba.size() != std::uint64_t(width) * height * 4) throw std::runtime_error("Invalid source framebuffer");
    impl_->presenter->submit_swap(rgba, width, height);
    if (!g_dual_core_scanout) impl_->presenter->flush();
}

bool Platform::bottom_held() const { return impl_->touch.down; }

std::optional<std::array<int, 2>> Platform::bottom_tap() const {
    if (!impl_->tap) return {};
    return std::array{ (*impl_->tap)[0] * 800 / int(kWidth), (*impl_->tap)[1] * 600 / int(kHeight) };
}
bool Platform::has_bottom() const { return impl_->bottom.window != nullptr; }
// Taken along with the next frame of the top screen.
void Platform::present_bottom(std::vector<std::uint8_t>& rgba) {
    auto& p = *impl_;
    if (!p.bottom.window || rgba.size() != 800u * 600u * 4u) return;
    std::lock_guard lock(p.bottom_mutex);
    p.bottom_frame.swap(rgba);
    p.bottom_due = true;
}

// Sound: the engine mixes into the ring, SDL2's audio thread drains it (on the
// Miyoo a helper process does, because of its SDL 1.2 ABI).
struct AudioSink::Impl {
    D2AudioRing ring{};
    D2AudioEnvelope envelope{ 0, D2_AUDIO_FADE };
    SDL_AudioDeviceID device = 0;
    std::FILE* capture = nullptr;
    ~Impl() {
        if (device) { sdl().CloseAudioDevice(device); sdl().QuitSubSystem(SDL_INIT_AUDIO); }
        if (capture) std::fclose(capture);
    }
};
AudioSink::AudioSink() : impl_(std::make_unique<Impl>()) {}
AudioSink::~AudioSink() = default;
bool AudioSink::open() {
    if (const char* path = std::getenv("D2D_AUDIO_CAPTURE")) { impl_->capture = std::fopen(path, "wb"); return impl_->capture; }
    auto& s = sdl();
    if (s.InitSubSystem(SDL_INIT_AUDIO) < 0) { std::fprintf(stderr, "SDL2 audio: %s\n", s.GetError()); return false; }
    auto& r = impl_->ring;
    r.abi = D2_AUDIO_ABI;
    static constexpr std::int16_t silence[D2_AUDIO_TARGET]{};
    d2_audio_write(&r, silence, D2_AUDIO_TARGET);
    SDL_AudioSpec want{};
    want.freq = D2_AUDIO_RATE; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 1024;
    want.userdata = impl_.get();
    want.callback = [](void* self, Uint8* bytes, int count) {
        auto& impl = *static_cast<Impl*>(self);
        if (count > 0) d2_audio_read_smooth(&impl.ring, reinterpret_cast<std::int16_t*>(bytes), unsigned(count) / 2, &impl.envelope);
    };
    impl_->device = s.OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
    if (!impl_->device) { std::fprintf(stderr, "SDL2 audio: %s\n", s.GetError()); s.QuitSubSystem(SDL_INIT_AUDIO); return false; }
    __atomic_store_n(&r.ready, 1, __ATOMIC_RELEASE);
    s.PauseAudioDevice(impl_->device, 0);
    std::printf("sound: SDL2 output, %u Hz mono\n", D2_AUDIO_RATE);
    return true;
}
bool AudioSink::device_open() const { return impl_->device != 0; }
AudioSink::Status AudioSink::status() const {
    if (!impl_->device) return {};
    const auto head = __atomic_load_n(&impl_->ring.head, __ATOMIC_ACQUIRE), tail = __atomic_load_n(&impl_->ring.tail, __ATOMIC_ACQUIRE);
    return { head - tail, __atomic_load_n(&impl_->ring.underruns, __ATOMIC_RELAXED) };
}
std::size_t AudioSink::samples_needed(std::size_t elapsed_samples) const {
    return impl_->device ? d2_audio_needed(&impl_->ring) : elapsed_samples;
}
void AudioSink::write(std::span<const std::int16_t> samples) {
    if (impl_->capture) std::fwrite(samples.data(), 2, samples.size(), impl_->capture);
    if (impl_->device) d2_audio_write(&impl_->ring, samples.data(), unsigned(samples.size()));
}
}
