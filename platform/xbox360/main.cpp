// Super Mario World for the Xbox 360 (xsdk): the game (smw_host.h) with its picture through the GPU (video_xenos.c),
// controllers 1 and 2 (pad_map.h) and sound through xsdk's audio driver.
//
// Threads, by hardware thread (xsdk places a new thread on its creator's, so each moves itself; xsdk docs/GUIDE.md,
// "Threads and where they run"):
//   0  main: the game, and handing its picture to the GPU
//   4  audio: feeding the kernel's driver, which calls back on hardware thread 4 too
//
// Files are beside the .xex, on game: (the folder it was started from):
//   data/smw.sfc    the player's own ROM (not included)
//   saves/save.srm  the battery save, as the desktop build's
//   dashboard.txt   optional: the .xex to go to on exit, e.g. usb:\Aurora\Aurora.xex
#include "pad_map.h"
#include "smw_host.h"
#include "video_xenos.h"

#include "xsdk/audio.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/thread.h"
#include "xsdk/xam.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

namespace {

constexpr uint32_t kMainThread = 0, kAudioThread = 4;
constexpr int kRate = 48000; // the console's driver plays only this
constexpr const char *kRom = "data/smw.sfc";
constexpr int kSaveEvery = 120;    // frames between looks at the battery save
constexpr int kExitHold = 90;      // frames Back + Start are held to leave

// The audio thread: each block the kernel's driver takes (256 frames, every 5.33 ms) straight from the engine, whose
// delivery resamples the SNES's 32 kHz and keeps the two clocks together.
class AudioOut {
public:
    ~AudioOut() { close(); }
    bool open() {
        const NTSTATUS status = xsdk_audio_open(0);
        if (!NT_SUCCESS(status)) {
            xsdk_log_write("audio: xsdk_audio_open failed: 0x%08X", (unsigned)status);
            return false;
        }
        running_ = true;
        thread_ = std::thread([this] { run(); });
        return true;
    }
    void close() {
        if (!running_) return;
        running_ = false;
        xsdk_audio_close(); // wakes the feeder in xsdk_audio_next_frame
        if (thread_.joinable()) thread_.join();
    }
    void pause(bool on) { paused_ = on; }

private:
    void run() {
        xsdk_thread_move(kAudioThread);
        static int16_t samples[XSDK_AUDIO_FRAME_SAMPLES * 2];
        while (running_) {
            float *frame = nullptr;
            const NTSTATUS status = xsdk_audio_next_frame(100, &frame);
            if (status == STATUS_IO_TIMEOUT) continue;
            if (!NT_SUCCESS(status) || !frame) break;
            // Six channels, a channel after another; all six each time, as slots are reused (xsdk/audio.h)
            std::memset(frame, 0, sizeof(float) * XSDK_AUDIO_FRAME_FLOATS);
            if (!paused_) {
                smw_host_audio(samples, int(XSDK_AUDIO_FRAME_SAMPLES));
                float *left = frame + int(XSDK_AUDIO_FRONT_LEFT) * int(XSDK_AUDIO_FRAME_SAMPLES);
                float *right = frame + int(XSDK_AUDIO_FRONT_RIGHT) * int(XSDK_AUDIO_FRAME_SAMPLES);
                for (int i = 0; i < int(XSDK_AUDIO_FRAME_SAMPLES); i++) {
                    left[i] = float(samples[i * 2]) * (1.f / 32768.f);
                    right[i] = float(samples[i * 2 + 1]) * (1.f / 32768.f);
                }
            }
            xsdk_audio_queue_frame();
        }
    }
    std::atomic<bool> running_{false}, paused_{false};
    std::thread thread_;
};

AudioOut g_audio;

bool read_pad(uint32_t user, x360::Pad &pad) {
    INPUT_STATE state{};
    if (XamInputGetState(user, 0, &state) != ERROR_SUCCESS) return false;
    pad.buttons = state.gamepad.buttons;
    pad.left_trigger = state.gamepad.left_trigger;
    pad.right_trigger = state.gamepad.right_trigger;
    pad.lx = state.gamepad.thumb_lx;
    pad.ly = state.gamepad.thumb_ly;
    return true;
}

// The picture's shape on screen: as a 4:3 television shows the SNES, its pixels square, or the display's whole width.
struct View { const char *name; float aspect; bool stretch; };
constexpr View kViews[] = {
    { "4:3", 4.f / 3.f, false },
    { "Square pixels", float(SMW_WIDTH) / float(SMW_HEIGHT), false },
    { "Full screen", 4.f / 3.f, true },
};

// A message on screen until Back or Start.
void show_message(const char *title, const char *detail, const char *more) {
    for (;;) {
        x360::Pad pad;
        const bool connected = read_pad(0, pad);
        if (!x360_video_begin()) return;
        x360_video_text(120, 240, 3, 0xFFFFFFFF, title);
        x360_video_text(120, 320, 2, 0xFFCCCCCC, detail);
        x360_video_text(120, 360, 2, 0xFFCCCCCC, more);
        x360_video_text(120, 460, 2, 0xFF999999, "Press BACK or START to return to the dashboard.");
        x360_video_end(0xFF101010);
        if (connected && (pad.buttons & (x360::kBack | x360::kStart))) return;
    }
}

[[noreturn]] void leave(int code) {
    g_audio.close();
    x360_video_close();
    std::string dashboard;
    if (std::FILE *file = std::fopen("dashboard.txt", "rb")) {
        char line[512] = "";
        if (std::fgets(line, sizeof line, file)) dashboard = line;
        std::fclose(file);
        while (!dashboard.empty() && (dashboard.back() == '\n' || dashboard.back() == '\r' || dashboard.back() == ' '))
            dashboard.pop_back();
    }
    if (!dashboard.empty()) {
        xsdk_log_write("smw: back to %s", dashboard.c_str());
        xsdk_launch(dashboard.c_str(), nullptr, 0); // returns only if it can't: then the default dashboard
        xsdk_log_write("smw: could not launch %s", dashboard.c_str());
    }
    std::exit(code);
}

bool g_video_open = false;

} // namespace

// The engine's fatal error (types.h).
extern "C" void Die(const char *error) {
    xsdk_log_write("smw: fatal: %s", error);
    if (g_video_open) show_message("The game stopped", error, "The log beside default.xex has the details.");
    leave(1);
}

int main() {
    xsdk_thread_move(kMainThread);
    xsdk_log_write("smw: Xbox 360, %s, built %s", SMW_X360_KIND, __DATE__);

    uint32_t width = 0, height = 0;
    g_video_open = x360_video_open(&width, &height);
    if (!g_video_open) leave(1);

    char error[256] = "";
    size_t rom_size = 0;
    uint8_t *rom = smw_host_read_rom(kRom, &rom_size, error, sizeof error);
    if (!rom) {
        show_message("Super Mario World ROM not found", error,
                     "Copy your own USA ROM to the data folder beside default.xex, named smw.sfc.");
        leave(1);
    }
    const bool started = smw_host_start(rom, rom_size, kRate, error, sizeof error);
    std::free(rom);
    if (!started) {
        show_message("The game did not start", error, "");
        leave(1);
    }
    xsdk_log_write("smw: the game is %s", smw_host_recompiled() ? "recompiled" : "run from the ROM");
    g_audio.open(); // without sound the game still plays

    using clock = std::chrono::steady_clock;
    auto fps_start = clock::now();
    int fps_frames = 0, hold = 0, until_save = kSaveEvery, exit_held = 0, message_left = 0, recheck2 = 0;
    bool connected2 = false, show_fps = false, smooth = true;
    size_t view = 0;
    uint16_t last_buttons = 0;
    char fps_text[96] = "", message[48] = "";
    // Milliseconds of the last second's frames: the game's own work, giving its picture to the GPU, the longest game frame
    double game_ms = 0, draw_ms = 0, worst_ms = 0;
    int reports = 0;
    const auto ms_since = [](clock::time_point start) {
        return std::chrono::duration<double, std::milli>(clock::now() - start).count();
    };
    g_smw_picture_mode = SMW_PICTURE_TABLES;
    double owed = 0;

    for (;;) {
        // The Guide or another system screen: hold the game (XAM keeps Back from the title meanwhile)
        const bool ui_open = xsdk_system_ui_open();
        g_audio.pause(ui_open);
        if (!ui_open) {
            x360::Pad pad, pad2;
            const bool connected = read_pad(0, pad);
            // An empty port costs time to ask every frame: once a second is enough to see a controller arrive
            if (connected2 || --recheck2 <= 0) {
                connected2 = read_pad(1, pad2);
                if (!connected2) recheck2 = 60;
            }
            const uint16_t pressed = uint16_t(pad.buttons & ~last_buttons);
            last_buttons = pad.buttons;
            if (pressed & x360::kLeftThumb) {
                if (pad.left_trigger >= x360::kTriggerPressed) { // to compare the two
                    const bool gpu = g_smw_picture_mode == SMW_PICTURE_SOFTWARE;
                    g_smw_picture_mode = gpu ? SMW_PICTURE_TABLES : SMW_PICTURE_SOFTWARE;
                    std::snprintf(message, sizeof message, "Picture drawn by the %s", gpu ? "GPU" : "CPU");
                } else {
                    view = (view + 1) % (sizeof kViews / sizeof kViews[0]);
                    std::snprintf(message, sizeof message, "%s", kViews[view].name);
                }
                message_left = 90;
            }
            if (pressed & x360::kRightThumb) {
                if (pad.left_trigger >= x360::kTriggerPressed) show_fps = !show_fps;
                else {
                    smooth = !smooth;
                    std::snprintf(message, sizeof message, "%s", smooth ? "Smooth" : "Sharp");
                    message_left = 90;
                }
            }
            constexpr uint16_t kLeave = x360::kBack | x360::kStart;
            exit_held = (pad.buttons & kLeave) == kLeave ? exit_held + 1 : 0;
            if (exit_held >= kExitHold) break;

            // One game frame a vblank; where the game itself took longer (a level's load), its picture stays up as long
            if (hold > 0) --hold;
            else {
                const auto start = clock::now();
                smw_host_frame(x360::snes_pad(pad), connected2 ? x360::snes_pad(pad2) : 0,
                               (connected ? 1u : 0u) | (connected2 ? 2u : 0u));
                const double ms = ms_since(start);
                game_ms += ms;
                if (ms > worst_ms) worst_ms = ms;
                owed += smw_host_frame_periods() - 1.0;
                if (owed >= 1.0) { hold = owed > 30.0 ? 30 : int(owed); owed -= int(owed); }
                if (owed < 0) owed = 0;
                fps_frames++;
            }
            if (--until_save <= 0) {
                until_save = kSaveEvery;
                if (smw_host_save()) xsdk_log_write("smw: saved");
            }
        }

        if (!x360_video_begin()) break;
        const auto draw_start = clock::now();
        if (g_smw_picture_mode == SMW_PICTURE_SOFTWARE)
            x360_video_screen(smw_host_pixels(), SMW_WIDTH, SMW_HEIGHT, SMW_WIDTH, kViews[view].aspect, smooth,
                              kViews[view].stretch);
        else x360_video_picture(&g_smw_picture, kViews[view].aspect, smooth, kViews[view].stretch);
        draw_ms += ms_since(draw_start);
        const auto now = clock::now();
        const double seconds = std::chrono::duration<double>(now - fps_start).count();
        if (seconds >= 1.0) {
            const int n = fps_frames ? fps_frames : 1;
            std::snprintf(fps_text, sizeof fps_text, "%.1f fps  game %.1f ms (most %.1f)  picture %.1f ms  %s",
                          fps_frames / seconds, game_ms / n, worst_ms, draw_ms / n,
                          smw_host_recompiled() ? "recompiled" : "from the ROM");
            // The first minutes' speed, for the log: every tenth second
            if (reports < 300 && reports++ % 10 == 9) xsdk_log_write("smw: %s", fps_text);
            game_ms = draw_ms = worst_ms = 0;
            fps_frames = 0;
            fps_start = now;
        }
        if (show_fps) x360_video_text(24, 680, 1, 0xFFFFFF00, fps_text);
        if (message_left > 0) { --message_left; x360_video_text(40, 40, 2, 0xFFFFFFFF, message); }
        x360_video_end(0xFF000000);
    }

    smw_host_save();
    leave(0);
}
