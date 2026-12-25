// SPDX-License-Identifier: GPL-3.0-or-later
// The program: a window, the sound card and the Recorder around the Engine and the panel.
#include "analysis/meter_cache.h"
#include "analysis/waveform.h"
#include "core/files.h"
#include "core/pacing.h"
#include "core/prefs.h"
#include "engine/engine.h"
#include "gui/app.h"
#include "gui/font_data.h"
#include "gui/theme.h"
#include "presets/preset.h"
#include "standalone/audio_io.h"
#include "standalone/display_scale.h"
#include "tape/export.h"
#include "tape/recorder.h"
#include "tape/render_job.h"
#include "tape/takes.h"
#include "tape/wav.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"

#include <SDL.h>
#include <SDL_opengl.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <thread>

namespace {

using namespace vc;

constexpr const char* kUsage =
    "voice-changer [--preset NAME]\n"
    "Environment: VC_SCALE (display scale, such as 1.5), VC_CONFIG_DIR, VC_PRESET_DIR\n";

struct WindowCloser {
    void operator()(SDL_Window* w) const { SDL_DestroyWindow(w); }
};
using Window = std::unique_ptr<SDL_Window, WindowCloser>;

/// Load the built-in fonts for text `px` pixels high.
Fonts loadFonts(float px) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    static const ImWchar ranges[] = {0x20, 0x17F, 0x2010, 0x2044, 0x2190, 0x2193, 0x2212, 0x2212, 0x221E, 0x221E,
                                     0x25A0, 0x25A0, 0x25B6, 0x25B6, 0x25CF, 0x25CF, 0};
    const auto add = [&](FontData data, float size) {
        ImFontConfig c;
        c.FontDataOwnedByAtlas = false;  // it is part of the program
        c.OversampleH = c.OversampleV = 2;
        return io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data.data), static_cast<int>(data.size),
                                              std::round(size), &c, ranges);
    };
    Fonts f;
    f.px = px;
    io.FontDefault = add(interRegular(), px * 1.05f);
    f.bold = add(interSemiBold(), px * 1.12f);
    f.small = add(interRegular(), px * 0.92f);
    return f;
}

float textHeight(const UiPrefs& p, float scale) { return std::max(8.f, std::round(static_cast<float>(p.fontSize) * scale)); }

Window createWindow(const UiPrefs& prefs) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Rect screen{0, 0, prefs.windowWidth, prefs.windowHeight};
    SDL_GetDisplayUsableBounds(0, &screen);
    Window w(SDL_CreateWindow("Voice Changer", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              std::min(prefs.windowWidth, screen.w), std::min(prefs.windowHeight, screen.h),
                              SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI));
    if (w) SDL_SetWindowMinimumSize(w.get(), 640, 480);
    return w;
}

bool sameAudio(const UiPrefs& a, const UiPrefs& b) {
    return a.inputDevice == b.inputDevice && a.outputDevice == b.outputDevice && a.sampleRate == b.sampleRate &&
           a.bufferSize == b.bufferSize;
}

std::filesystem::path recordingDir(const UiPrefs& p) { return p.recordingDir.empty() ? defaultRecordingDir() : std::filesystem::path(p.recordingDir); }

void say(PanelState& panel, std::string message) {
    panel.message = std::move(message);
    panel.messageUntil = ImGui::GetTime() + 8.0;
}

/// Start or stop recording, as the panel asked.
void toggleRecording(PanelState& panel, Recorder& recorder, const Engine& engine) {
    if (recorder.recording()) {
        recorder.stop();
        return;
    }
    const RecordingFiles files = recordingFiles(recordingDir(panel.prefs), fileTimestamp(std::chrono::system_clock::now(), true));
    if (const auto e = recorder.start(files, static_cast<int>(engine.sampleRate()), panel.prefs.recordingBits)) say(panel, describe(*e));
}

/// Read the Tracks in the folder, newest first, and keep the chosen one chosen if it is still there.
void rescanTakes(PanelState& panel) {
    panel.tracks.clear();
    for (const Track& t : scanTracks(recordingDir(panel.prefs))) {
        const Result<WavInfo> info = readWavInfo(t.file);
        panel.tracks.push_back({t, valueOf(info) ? valueOf(info)->seconds() : 0.0});
    }
    if (!findTrack(panel.tracks, panel.chosenTrack)) {
        panel.chosenTrack = panel.tracks.empty() ? std::string{} : panel.tracks.front().track.file.string();
        panel.cursorSeconds = 0.0;
    }
}

/// Start the chosen Track at `seconds`. Says why when it can't.
void playTrack(PanelState& panel, Player& player, double seconds) {
    const TrackRow* row = findTrack(panel.tracks, panel.chosenTrack);
    if (!row) return;
    Result<MonoSound> sound = readWav(row->track.file);
    if (const Error* e = errorOf(sound)) {
        say(panel, describe(*e));
        panel.requests.rescanTakes = true;
        return;
    }
    const double length = static_cast<double>(valueOf(sound)->samples.size()) / valueOf(sound)->sampleRate;
    player.play(std::move(std::get<MonoSound>(sound)), seconds >= length - 0.05 ? 0.0 : seconds);
}

/// Do what the panel asked about playback.
void handlePlayback(PanelState& panel, Player& player, bool wasPlaying) {
    PanelRequests& r = panel.requests;
    if (r.deleteTrack) {
        player.stop();
        if (const auto e = deleteTrack(*r.deleteTrack)) say(panel, describe(*e));
        else say(panel, "Deleted \u201C" + trackLabel(*r.deleteTrack) + "\u201D from " + takeTitle(r.deleteTrack->timestamp));
        r.rescanTakes = true;
    }
    if (!r.deleteTracks.empty()) {
        player.stop();
        int failed = 0;
        for (const Track& t : r.deleteTracks)
            if (deleteTrack(t)) ++failed;
        const int done = static_cast<int>(r.deleteTracks.size()) - failed;
        say(panel, "Deleted " + std::to_string(done) + (done == 1 ? " file" : " files") +
                       (failed ? "; " + std::to_string(failed) + " couldn't be deleted" : ""));
        r.rescanTakes = true;
    }
    if (r.rescanTakes) rescanTakes(panel);
    if (r.togglePlay) {
        if (player.playing()) {
            panel.cursorSeconds = player.position();
            player.stop();
        } else {
            playTrack(panel, player, panel.cursorSeconds);
        }
    }
    if (r.seekTo && player.playing()) player.seek(*r.seekTo);
    // At the end of the file, the bar goes back to the start.
    if (wasPlaying && !player.playing() && !r.togglePlay) panel.cursorSeconds = 0.0;
}

/// Start a Render when the panel asks for one, stop it when asked, and take its result when it's done:
/// the new file is chosen in the list, or the status line says why there is none.
void handleRender(PanelState& panel, std::unique_ptr<RenderJob>& job) {
    const std::string now = fileTimestamp(std::chrono::system_clock::now(), true);
    const float ownScale = typicalVoice(panel.prefs.voiceType).formantScale;
    if (panel.requests.render && !job) {
        const RenderSettings settings{renderName(panel), panel.prefs.voice, panel.prefs.engine, ownScale, panel.prefs.mic.gateDb};
        job = std::make_unique<RenderJob>(*panel.requests.render, settings, now, panel.prefs.recordingBits);
    }
    if (panel.requests.renderPicked && !job) {
        std::vector<RenderItem> items;
        for (const Preset* p : pickedPresets(panel))
            items.push_back({*panel.requests.renderPicked, RenderSettings{p->name, p->voice, panel.prefs.engine, ownScale, panel.prefs.mic.gateDb}});
        if (!items.empty())
            job = std::make_unique<RenderJob>(std::move(items), now, panel.prefs.recordingBits,
                                              renderWorkers(std::thread::hardware_concurrency()));
    }
    if (job && panel.requests.stopRender) job->stop();
    if (!job || !job->done()) return;
    const std::vector<Result<std::filesystem::path>> made = job->finish();
    int saved = 0, stopped = 0;
    std::string failure;
    for (const auto& r : made) {
        if (valueOf(r)) ++saved;
        else if (errorOf(r)->context == "stopped") ++stopped;
        else failure = describe(*errorOf(r));
    }
    rescanTakes(panel);
    if (made.size() == 1 && saved == 1) {
        say(panel, "Rendered \u201C" + job->items().front().settings.preset + "\u201D from " + takeTitle(job->items().front().raw.timestamp));
        panel.chosenTrack = valueOf(made.front())->string();
        panel.cursorSeconds = 0.0;
    } else if (made.size() == 1 && stopped == 1) {
        say(panel, "The Render was stopped; nothing was saved.");
    } else if (made.size() == 1) {
        say(panel, "The Render failed: " + failure);
    } else {
        std::string text = "Rendered " + std::to_string(saved) + " of " + std::to_string(made.size()) + " voices";
        if (stopped > 0) text += "; " + std::to_string(stopped) + " stopped";
        if (!failure.empty()) text += "; one failed: " + failure;
        say(panel, text);
    }
    job.reset();
}

/// Start an Export for tuning when asked, and say where it went when it is done.
void handleExport(PanelState& panel, std::future<Result<std::vector<std::filesystem::path>>>& job) {
    if (!panel.requests.exportRecording.empty() && !job.valid()) {
        std::vector<Track> tracks;
        for (const TrackRow& r : panel.tracks)
            if (r.track.timestamp == panel.requests.exportRecording) tracks.push_back(r.track);
        if (std::none_of(tracks.begin(), tracks.end(), [](const Track& t) { return t.kind != TrackKind::Raw; })) {
            say(panel, "This recording has no Renders yet, so there is nothing to tune. Render it with some voices first.");
            return;
        }
        std::map<std::string, std::string> groups;  // each Render's voice and its Group, for the manifest
        for (const Track& t : tracks)
            if (const Preset* p = findPreset(panel.presets, t.preset)) groups[t.preset] = p->name + " (" + groupName(p->group) + ")";
        const std::filesystem::path folder = recordingDir(panel.prefs);
        const std::string now = fileTimestamp(std::chrono::system_clock::now(), true);
        job = std::async(std::launch::async, [tracks, folder, now, groups] {
            return exportForTuning(tracks, folder, now, [&groups](const Track& t) {
                const auto it = groups.find(t.preset);
                return it == groups.end() ? t.preset : it->second;
            });
        });
    }
    if (!job.valid() || job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const auto written = job.get();
    if (const auto* files = valueOf(written)) {
        say(panel, files->size() == 1 ? "Exported " + files->front().filename().string()
                                      : "Exported " + std::to_string(files->size()) + " files, each under 30 MB: " +
                                            files->front().filename().string() + " and the rest");
    } else {
        say(panel, "The export failed: " + describe(*errorOf(written)));
    }
}

/// Load the Presets, and choose the first one when the chosen one is gone. Reports unreadable files.
void reloadPresets(PanelState& panel, bool firstTime) {
    panel.presets = loadPresets(factoryPresetDir(), userPresetDir());
    if (panel.presets.presets.empty()) {
        say(panel, "No presets found. The program's presets folder is missing: " + factoryPresetDir().string());
        return;
    }
    const Preset* chosen = findPreset(panel.presets, panel.prefs.presetName);
    if (chosen && firstTime) panel.prefs = withPreset(panel.prefs, *chosen);  // the default name, with its sound
    if (!chosen) {
        // A deleted preset leaves its sound in use; the first start begins with a plain voice.
        if (firstTime || panel.prefs.presetName.empty()) panel.prefs = withPreset(panel.prefs, panel.presets.presets.front());
        else panel.prefs.presetName.clear();
    }
}

/// Run the program. SDL is initialized. Returns the exit code.
int run(const std::string& presetName) {
    PanelState panel;
    panel.prefs = loadUiPrefs();
    UiPrefs saved = panel.prefs, applied = panel.prefs;
    const bool firstStart = !std::filesystem::exists(uiPrefsPath());
    const float scale = displayScale();
    if (firstStart) {  // a window of the same apparent size on any display
        panel.prefs.windowWidth = static_cast<int>(static_cast<float>(panel.prefs.windowWidth) * scale);
        panel.prefs.windowHeight = static_cast<int>(static_cast<float>(panel.prefs.windowHeight) * scale);
    }

    const Window window = createWindow(panel.prefs);
    const SDL_GLContext gl = window ? SDL_GL_CreateContext(window.get()) : nullptr;
    if (!gl) {
        std::fprintf(stderr, "Can't open an OpenGL 3.3 window: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;  // the panel has no movable windows to remember
#ifdef NDEBUG
    ImGui::GetIO().ConfigDebugHighlightIdConflicts = false;
#endif
    ImGui_ImplSDL2_InitForOpenGL(window.get(), gl);
    ImGui_ImplOpenGL3_Init("#version 330");
    Fonts fonts = loadFonts(textHeight(panel.prefs, scale));
    Theme theme = makeTheme(panel.prefs.dark);
    applyStyle(theme, fonts.px);

    reloadPresets(panel, firstStart);
    if (!presetName.empty()) {
        if (const Preset* p = findPreset(panel.presets, presetName)) panel.prefs = withPreset(panel.prefs, *p);
        else say(panel, "No preset named \u201C" + presetName + "\u201D");
    }

    Recorder recorder;  // before the Engine and the sound card, so that it outlives both
    Engine engine(recorder);
    AudioIo audio(engine);
    audio.open(panel.prefs);
    HostInfo host;
    host.inputs = AudioIo::devices(true);
    host.outputs = AudioIo::devices(false);

    rescanTakes(panel);
    std::string scannedDir = recordingDir(panel.prefs).string();
    bool wasPlaying = false;
    std::unique_ptr<RenderJob> renderJob;  // at most one Render or batch of Renders at a time
    std::future<Result<std::vector<std::filesystem::path>>> exportJob;  // an Export for tuning
    MeterCache meter;                      // the Voice Difference meter's measurements
    WaveCache waves;                       // the listed files' waveform overviews
    ChainControl sent{};
    bool sentAny = false;
    double changedAt = 0.0;
    Uint64 lastInput = SDL_GetTicks64(), frameStart = SDL_GetTicks64();
    int waitMs = 0;
    for (bool running = true; running;) {
        bool reopen = false;
        // Sleep until the next frame is due or the user does something: never spin, whatever vsync does
        // (spec: Panel, frame rate).
        SDL_Event first;
        const bool woke = SDL_WaitEventTimeout(&first, waitMs) == 1;
        frameStart = SDL_GetTicks64();
        bool have = woke;
        for (SDL_Event ev = first; have; have = SDL_PollEvent(&ev) == 1) {
            if (ev.type == SDL_MOUSEMOTION || ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_MOUSEBUTTONUP ||
                ev.type == SDL_MOUSEWHEEL || ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP || ev.type == SDL_TEXTINPUT ||
                ev.type == SDL_WINDOWEVENT)
                lastInput = frameStart;
            ImGui_ImplSDL2_ProcessEvent(&ev);
            if (ev.type == SDL_QUIT) running = false;
            if (ev.type == SDL_AUDIODEVICEADDED || ev.type == SDL_AUDIODEVICEREMOVED) panel.requests.refreshDevices = true;
            if (ev.type == SDL_AUDIODEVICEREMOVED && audio.uses(ev.adevice.which)) reopen = true;
            // Start as soon as a device is there at all.
            if (ev.type == SDL_AUDIODEVICEADDED && ((ev.adevice.iscapture && !audio.hasInput()) || (!ev.adevice.iscapture && !audio.hasOutput())))
                reopen = true;
        }

        // The panel asks for things by changing its state.
        if (panel.requests.toggleRecording) toggleRecording(panel, recorder, engine);
        if (recordingDir(panel.prefs).string() != scannedDir) {
            scannedDir = recordingDir(panel.prefs).string();
            panel.requests.rescanTakes = true;
        }
        if (panel.requests.deleteTrack) {
            meter.forget(panel.requests.deleteTrack->file);
            waves.forget(panel.requests.deleteTrack->file);
        }
        for (const Track& t : panel.requests.deleteTracks) {
            meter.forget(t.file);
            waves.forget(t.file);
        }
        handlePlayback(panel, engine.player(), wasPlaying);
        handleRender(panel, renderJob);
        handleExport(panel, exportJob);
        if (panel.requests.reloadPresets) reloadPresets(panel, false);
        if (panel.requests.refreshDevices) {
            host.inputs = AudioIo::devices(true);
            host.outputs = AudioIo::devices(false);
        }
        if (!panel.requests.openFolder.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(panel.requests.openFolder, ec);
            if (ec || SDL_OpenURL(("file://" + panel.requests.openFolder).c_str()) != 0)
                say(panel, "The folder can't be opened: " + panel.requests.openFolder);
        }
        panel.requests = {};
        if (reopen || !sameAudio(applied, panel.prefs)) {
            if (recorder.recording()) recorder.stop();  // a new rate would make the files wrong
            engine.player().stop();
            audio.open(panel.prefs);
        }
        if (applied.fontSize != panel.prefs.fontSize || applied.dark != panel.prefs.dark) {
            if (applied.fontSize != panel.prefs.fontSize) {
                fonts = loadFonts(textHeight(panel.prefs, scale));
                ImGui_ImplOpenGL3_DestroyFontsTexture();
                ImGui_ImplOpenGL3_CreateFontsTexture();
            }
            theme = makeTheme(panel.prefs.dark);
            applyStyle(theme, fonts.px);
        }

        const ChainControl control = chainControlOf(panel);
        if (!sentAny || !(control == sent)) {
            engine.setControl(control);
            sent = control;
            sentAny = true;
        }
        engine.setMonitor(panel.prefs.monitor, dbToGain(panel.prefs.monitorDb));
        engine.player().setVolume(dbToGain(panel.prefs.playbackDb));
        if (!audio.hasOutput()) engine.pump();

        host.meters = engine.meters();
        // Remember the learned pitch for the next start, without saving the settings for every small change.
        if (panel.prefs.learnPitch && host.meters.ownPitchHz > 0.f && std::fabs(host.meters.ownPitchHz - panel.prefs.ownPitchHz) > 2.f)
            panel.prefs.ownPitchHz = host.meters.ownPitchHz;
        // Auto Level's gain too, so the next start begins at the right level instead of climbing from 0 dB.
        if (panel.prefs.mic.autoLevel && std::fabs(host.meters.autoGainDb - panel.prefs.autoLevelDb) > 1.f)
            panel.prefs.autoLevelDb = std::round(host.meters.autoGainDb);
        host.audioStatus = audio.status();
        host.hasInput = audio.hasInput();
        host.hasOutput = audio.hasOutput();
        host.recording = recorder.recording();
        host.finishing = recorder.busy() && !recorder.recording();
        host.recordSeconds = recorder.seconds();
        host.recordingDir = recordingDir(panel.prefs).string();
        // A finished Recording says so: that is when the list needs to show it.
        bool recorderSpoke = false;
        while (const auto m = recorder.takeMessage()) {
            say(panel, *m);
            recorderSpoke = true;
        }
        if (recorderSpoke) {
            rescanTakes(panel);
            // Choose the new Recording, ready to play or to render.
            if (!panel.tracks.empty()) panel.chosenTrack = panel.tracks.front().track.file.string();
        }
        engine.player().collect(!audio.hasOutput());
        wasPlaying = engine.player().playing();
        host.playing = wasPlaying;
        host.playSeconds = engine.player().position();
        host.playLength = engine.player().length();
        host.playbackPeak = engine.player().peak();
        host.rendering = renderJob != nullptr;
        host.renderProgress = renderJob ? renderJob->progress() : 0.f;
        host.renderingWhat = renderJob ? renderJob->items().front().settings.preset : std::string{};
        host.renderDone = renderJob ? renderJob->finished() : 0;
        host.renderTotal = renderJob ? renderJob->total() : 0;
        host.exporting = exportJob.valid();
        const std::string against = comparisonFile(panel);
        host.difference = against.empty() ? std::nullopt : meter.difference(against, panel.chosenTrack);
        host.waves.clear();
        for (const TrackRow& r : panel.tracks)
            if (auto w = waves.get(r.track.file)) host.waves[r.track.file.string()] = std::move(w);
        applied = panel.prefs;

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        drawPanel(panel, host, theme, fonts);
        ImGui::Render();
        int w = 0, h = 0;
        SDL_GL_GetDrawableSize(window.get(), &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(theme.background.x, theme.background.y, theme.background.z, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window.get());

        const Uint32 flags = SDL_GetWindowFlags(window.get());
        if (!(flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)))
            SDL_GetWindowSize(window.get(), &panel.prefs.windowWidth, &panel.prefs.windowHeight);
        const bool visible = (flags & SDL_WINDOW_SHOWN) && !(flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN));
        const double spent = static_cast<double>(SDL_GetTicks64() - frameStart) / 1000.0;
        waitMs = frameWaitMs(frameInterval(static_cast<double>(frameStart - lastInput) / 1000.0, visible), spent);
        // Save half a second after the last change, so dragging a knob doesn't write a file per frame.
        const double time = ImGui::GetTime();
        if (!(panel.prefs == applied)) changedAt = time;
        if ((time - changedAt > 0.5 || !running) && !(sanitizePrefs(panel.prefs) == saved)) {
            saved = sanitizePrefs(panel.prefs);
            if (!saveUiPrefs(saved)) std::fprintf(stderr, "Can't save %s\n", uiPrefsPath().c_str());
        }
    }

    renderJob.reset();  // stops a running Render and waits for it; a stopped Render saves nothing
    recorder.stop();
    audio.close();
    recorder.settle();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(gl);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string preset;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--help") == 0) {
            std::fputs(kUsage, stdout);
            return 0;
        }
        if (std::strcmp(argv[i], "--preset") == 0 && i + 1 < argc) {
            preset = argv[++i];
        } else {
            std::fprintf(stderr, "unknown or incomplete argument: %s\n%s", argv[i], kUsage);
            return 2;
        }
    }
    SDL_SetHint(SDL_HINT_APP_NAME, "Voice Changer");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_APP_NAME, "Voice Changer");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        // Without sound the panel still works and says what is wrong, so only a missing display is fatal.
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            std::fprintf(stderr, "Can't start: %s\n", SDL_GetError());
            return 1;
        }
    }
    const int code = run(preset);
    SDL_Quit();
    return code;
}
