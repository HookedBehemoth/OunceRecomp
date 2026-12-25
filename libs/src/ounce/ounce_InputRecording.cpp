#include "ounce_InputRecording.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cinttypes>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string_view>

#include "game_hooks.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "host/os.h"
#include "ounce/ounce_SettingKeys.h"

extern "C" {
extern volatile int64_t hos_present_count;            // (ounce_Presents.cpp)
int hos_boot_window_w = 0, hos_boot_window_h = 0;   // (the picture's size at the start: hos_main.c sets it)
const char* hos_version(void);
int hos_input_fixed_step(void);
}

namespace ounce {

namespace {

using host::media::MotionSample;

constexpr int kVersion = 3;
constexpr int kStateEvery = 60;
constexpr int kFloats = 18;
static_assert(sizeof(host::media::MotionState) == kFloats * sizeof(float));

int64_t GetPresentCount() { return __atomic_load_n(&hos_present_count, __ATOMIC_RELAXED); }

/// A setting that the session was given and a replay is to have too: not the run's own
bool IsKept(std::string_view key) {
    constexpr std::string_view kOwn[] = {"shots",         "shot_every", "shots_from",    "headless",    "audio",         "present_trace",
                                         "bench",         "debug.dump", "debug.dumpdir", "debug.dumpw", "debug.dumpraw", "debug.resize"};
    return !key.starts_with("input.") && std::find(std::begin(kOwn), std::end(kOwn), key) == std::end(kOwn);
}

constinit InputRecording s_Recording;

}  // namespace

InputRecording& GetInputRecording() { return s_Recording; }

bool InputRecording::IsWanted() {
    const host::Settings& settings = host::GetSettings();
    return *settings.Get(setting::INPUT_RECORD) != 0 || *settings.Get(setting::INPUT_REPLAY) != 0;
}

void InputRecording::Open() {
    if (m_IsOpen) return;
    m_IsOpen = true;
    OpenReplay();
    const char* pFolder = host::GetSettings().Get(setting::INPUT_RECORD);
    if (*pFolder == 0) return;
    const std::string path = std::string(pFolder) + "/input.rec";
    m_pFile = std::fopen(path.c_str(), "w");
    if (!m_pFile) {
        host::Log("hid: cannot write %s", path.c_str());
        return;
    }
    WriteHead();
    host::Log("hid: recording input (format %d: pads, six-axis, mouse camera, window sizes; game time steps the same each frame) to %s", kVersion, path.c_str());
}

void InputRecording::WriteHead() {
    const host::Settings& settings = host::GetSettings();
    std::fprintf(m_pFile, "# ounce input record %d build=%s", kVersion, hos_version());
    for (int i = 0; i < SET_COUNT; ++i) {
        const char* pKey = settings.GetInfo(i).pKey;
        if (!settings.IsGiven(i) || !IsKept(pKey)) continue;
        char value[512];
        settings.Format(i, value, sizeof(value));
        if (*value == 0 || std::strpbrk(value, " \t\r\n")) {
            host::Log("hid: recording: %s = \"%s\" is not kept in the recording's settings (empty or with a space)", pKey, value);
            continue;
        }
        std::fprintf(m_pFile, " %s=%s", pKey, value);
    }
    if (!settings.IsGiven(SET_WINDOW_SIZE) && hos_boot_window_w > 0) std::fprintf(m_pFile, " window_size=%dx%d", hos_boot_window_w, hos_boot_window_h);
    // (frame_rate=vsync paces to the display: a replay without a window to the same rate)
    const int hz = (hos_display_refresh_mhz() + 500) / 1000;
    if (!settings.IsGiven(SET_DISPLAY_HZ) && hz > 0) std::fprintf(m_pFile, " display_hz=%d", hz);
    std::fprintf(m_pFile, " input.fixed_step=%d\n# frame present ms buttons lx ly rx ry play loading\n", hos_input_fixed_step());
    std::fflush(m_pFile);
}

void InputRecording::Replay::ReadLine(const char* pLine) {
    switch (*pLine) {
    case 'm': {
        int64_t play, newest;
        int k, isLoading, count;
        if (std::sscanf(pLine, "m %" SCNd64 " %d %d %d %" SCNd64, &play, &k, &isLoading, &count, &newest) != 5) return;
        isDefining = isLoading == 0;
        if (!isDefining) return;
        motions.push_back({play, newest, k, count, samples.size()});
        return;
    }
    case 'M': {
        MotionSample sample{};
        char* pAt = const_cast<char*>(pLine + 1);
        sample.number = std::strtoll(pAt, &pAt, 10), sample.intervalNs = std::strtoll(pAt, &pAt, 10);
        uint32_t words[kFloats];
        for (uint32_t& word : words) {
            char* pEnd;
            word = static_cast<uint32_t>(std::strtoul(pAt, &pEnd, 16));
            if (pEnd == pAt) return;
            pAt = pEnd;
        }
        std::memcpy(&sample.state, words, sizeof(words));
        samples.push_back(sample);
        if (isDefining) motions.back().defined = samples.size();
        return;
    }
    case 'c': {
        MouseLine line;
        line.sensitivity = 0;
        if (std::sscanf(pLine, "c %" SCNd64 " %d %" SCNd32 " %" SCNd32 " %lf", &line.play, &line.k, &line.x, &line.y, &line.sensitivity) >= 4) mouse.push_back(line);
        return;
    }
    case 'p': {
        int64_t play;
        int length;
        if (std::sscanf(pLine, "p %" SCNd64 " %n", &play, &length) == 1) states.push_back({play, std::string(pLine + length, std::strcspn(pLine + length, "\r\n"))});
        return;
    }
    default: break;
    }
    if (*pLine < '0' || *pLine > '9') return;
    PadLine line{};
    int isLoading = 0;
    const int count = std::sscanf(pLine, "%" SCNd64 " %" SCNd64 " %" SCNd64 " %" SCNx64 " %" SCNd32 " %" SCNd32 " %" SCNd32 " %" SCNd32 " %" SCNd64 " %d",
                                  &line.keys[0], &line.keys[1], &line.keys[2], &line.state.buttons, &line.state.sticks[0], &line.state.sticks[1],
                                  &line.state.sticks[2], &line.state.sticks[3], &line.keys[3], &isLoading);
    if (HasFrames() ? count == 10 && isLoading == 0 : count >= 8) pads.push_back(line);
}

void InputRecording::OpenReplay() {
    const char* pPath = host::GetSettings().Get(setting::INPUT_REPLAY);
    if (*pPath == 0) return;
    std::FILE* pFile = std::fopen(pPath, "r");
    if (!pFile) host::Fatal("hid: replay: cannot read %s", pPath);
    Replay* pReplay = new Replay;
    char line[1024];
    for (bool isFirst = true; std::fgets(line, sizeof(line), pFile); isFirst = false) {
        if (isFirst && std::sscanf(line, "# ounce input record %d", &pReplay->version) == 1 && pReplay->version > kVersion) {
            host::Fatal("hid: replay: %s is format %d, this build reads up to %d", pPath, pReplay->version, kVersion);
        }
        pReplay->ReadLine(line);
    }
    std::fclose(pFile);
    if (!pReplay->pads.empty()) pReplay->lastPlay = pReplay->pads.back().keys[3];
    if (!pReplay->motions.empty()) pReplay->lastPlay = std::max(pReplay->lastPlay, pReplay->motions.back().play);
    if (!pReplay->mouse.empty()) pReplay->lastPlay = std::max(pReplay->lastPlay, pReplay->mouse.back().play);
    if (!pReplay->states.empty()) pReplay->lastPlay = std::max(pReplay->lastPlay, pReplay->states.back().play);
    if (pReplay->HasFrames()) {
        host::Log("hid: replaying %s (format %d): %zu pad states by the reads not in a load, %zu six-axis reads (%zu readings), %zu mouse camera moves, "
                  "%zu state checks",
                  pPath, pReplay->version, pReplay->pads.size(), pReplay->motions.size(), pReplay->samples.size(), pReplay->mouse.size(), pReplay->states.size());
    } else {
        constexpr const char* kKeys[] = {"read", "present", "ms"};
        host::Log("hid: replaying %zu states from %s (format %d: pads only) by %s number", pReplay->pads.size(), pPath, pReplay->version,
                  kKeys[host::GetSettings().Get(setting::INPUT_REPLAY_KEY)]);
    }
    if (pReplay->pads.empty()) delete pReplay;
    else m_pReplay = pReplay;
}

void InputRecording::EnterFrame() {
    Open();
    const double clock = game_clock();
    if (clock != 0 && clock == m_Clock) return;   // (0: not known, each read is a frame)
    m_Clock = clock;
    m_IsLoading = game_loading() == 1;
    if (m_Reads == 0) m_StartNs = host::NowNs();
    ++m_Reads;
    if (!m_IsLoading) ++m_Play;
    m_MotionReads = m_MouseReads = 0;
}

bool InputRecording::ReplayPad(const int64_t (&keys)[4], PadState* pState) {
    Replay& replay = *m_pReplay;
    const int by = replay.HasFrames() ? 3 : host::GetSettings().Get(setting::INPUT_REPLAY_KEY);
    if (IsAtRest()) return true;
    while (replay.nextPad < replay.pads.size() && replay.pads[replay.nextPad].keys[by] <= keys[by]) ++replay.nextPad;
    const PadLine* pLine = replay.nextPad != 0 ? &replay.pads[replay.nextPad - 1] : nullptr;
    if (replay.nextPad == replay.pads.size() && keys[by] > (replay.HasFrames() ? replay.lastPlay : pLine->keys[by])) {
        host::Log("hid: replay over at read %" PRId64 " (%" PRId64 " not in a load), present %" PRId64 ", %.1f s (%zu states; the file's last at read %" PRId64
                  ", present %" PRId64 "); state checks: %" PRId64 ", %" PRId64 " of them differ",
                  keys[0], keys[3], keys[1], static_cast<double>(keys[2]) / 1000, replay.pads.size(), pLine->keys[0], pLine->keys[1], replay.checked, replay.different);
        return false;
    }
    *pState = pLine ? pLine->state : PadState{};
    return true;
}

void InputRecording::WritePad(const int64_t (&keys)[4], const PadState& state) {
    if (state == m_WrittenPad && m_WrittenLoading == m_IsLoading && keys[2] - m_WrittenMs < 1000) return;
    std::fprintf(m_pFile, "%" PRId64 " %" PRId64 " %" PRId64 " %" PRIx64 " %d %d %d %d %" PRId64 " %d\n", keys[0], keys[1], keys[2], state.buttons, state.sticks[0],
                 state.sticks[1], state.sticks[2], state.sticks[3], keys[3], m_IsLoading ? 1 : 0);
    std::fflush(m_pFile);
    m_WrittenPad = state, m_WrittenMs = keys[2], m_WrittenLoading = m_IsLoading;
}

void InputRecording::CheckState() {
    if (m_IsLoading || m_Play % kStateEvery != 0) return;
    char text[192];
    if (game_state_text(text, sizeof(text)) == 0) return;
    if (m_pFile) {
        std::fprintf(m_pFile, "p %" PRId64 " %s\n", m_Play, text);
        std::fflush(m_pFile);
    }
    if (!m_pReplay || !m_pReplay->HasFrames()) return;
    Replay& replay = *m_pReplay;
    while (replay.nextState < replay.states.size() && replay.states[replay.nextState].play < m_Play) ++replay.nextState;
    if (replay.nextState == replay.states.size() || replay.states[replay.nextState].play != m_Play) return;
    // (what follows a '|' was seen to differ between runs of one build: told, not counted)
    const std::string& recorded = replay.states[replay.nextState].text;
    const std::string_view now = text;
    const size_t bar = now.find('|');
    const bool isSame = bar == now.npos ? recorded == now : std::string_view(recorded).starts_with(now.substr(0, bar));
    ++replay.checked;
    if (!isSame && replay.different++ < 10) {
        host::Log("hid: replay check at read %" PRId64 ": DIFFERS: recorded \"%s\", now \"%s\"", m_Play, recorded.c_str(), text);
    }
    if (replay.checked % 10 == 0) {
        host::Log("hid: replay check at read %" PRId64 ": %" PRId64 " of %" PRId64 " states as recorded", m_Play, replay.checked - replay.different, replay.checked);
    }
}

void InputRecording::PassPad(PadState* pState) {
    const host::ScopedLock lock(m_Mutex);
    EnterFrame();
    if (m_PadFrame != m_Reads) {
        m_PadFrame = m_Reads;
        const int64_t keys[4] = {m_Reads, GetPresentCount(), (host::NowNs() - m_StartNs) / 1000000, m_Play};
        const bool isAtRest = IsAtRest();
        m_Pad = *pState;
        if (m_pReplay && !ReplayPad(keys, &m_Pad)) {
            delete m_pReplay;
            m_pReplay = nullptr;
        }
        if (isAtRest) m_Pad = {};
        if (m_pFile) WritePad(keys, m_Pad);
        CheckState();
    }
    *pState = m_Pad;
}

int InputRecording::ReplayMotion(std::span<MotionSample> samples, int k) {
    Replay& replay = *m_pReplay;
    const auto isBefore = [&](const MotionLine& line) { return line.play < m_Play || (line.play == m_Play && line.k < k); };
    while (replay.nextMotion < replay.motions.size() && isBefore(replay.motions[replay.nextMotion])) ++replay.nextMotion;
    if (m_IsLoading || replay.nextMotion == replay.motions.size()) return 0;
    const MotionLine& line = replay.motions[replay.nextMotion];
    if (line.play != m_Play || line.k != k) return 0;
    int count = 0;
    for (size_t at = line.defined; count < std::min(line.count, static_cast<int>(samples.size())); ++count) {
        const int64_t number = line.newest - count;
        const size_t first = line.defined > 4 * host::media::kMotionHistory ? line.defined - 4 * host::media::kMotionHistory : 0;
        while (at > first && replay.samples[at - 1].number != number) --at;
        if (at == first) break;
        samples[static_cast<size_t>(count)] = replay.samples[at - 1];
    }
    return count;
}

void InputRecording::WriteMotion(std::span<const MotionSample> samples, int k) {
    std::fprintf(m_pFile, "m %" PRId64 " %d %d %zu %" PRId64 "\n", m_Play, k, m_IsLoading ? 1 : 0, samples.size(), samples.empty() ? 0 : samples.front().number);
    // (numbers that go back are another pad's)
    if (!samples.empty() && samples.front().number < m_WrittenSample) m_WrittenSample = samples.back().number - 1;
    for (size_t i = samples.size(); i-- > 0;) {
        const MotionSample& sample = samples[i];
        if (sample.number <= m_WrittenSample) continue;
        std::fprintf(m_pFile, "M %" PRId64 " %" PRId64, sample.number, sample.intervalNs);
        uint32_t words[kFloats];
        std::memcpy(words, &sample.state, sizeof(words));
        for (const uint32_t word : words) std::fprintf(m_pFile, " %x", word);
        std::fputc('\n', m_pFile);
        m_WrittenSample = sample.number;
    }
    std::fflush(m_pFile);
}

int InputRecording::PassMotion(std::span<MotionSample> samples, int liveCount) {
    const host::ScopedLock lock(m_Mutex);
    EnterFrame();
    if (m_MotionFrame != m_Reads) {
        m_MotionFrame = m_Reads;
        const int k = m_MotionReads++;
        if (m_pReplay && m_pReplay->HasFrames()) liveCount = ReplayMotion(samples, k);
        else if (IsAtRest()) liveCount = 0;
        const auto live = samples.first(static_cast<size_t>(liveCount));
        if (m_pFile) WriteMotion(live, k);
        m_MotionCount = liveCount;
        std::copy(live.begin(), live.end(), m_Motion);
        return liveCount;
    }
    const int count = std::min(m_MotionCount, static_cast<int>(samples.size()));
    std::copy_n(m_Motion, count, samples.begin());
    return count;
}

bool InputRecording::PassMouse(int32_t* pX, int32_t* pY, double* pSensitivity, bool (*takeMouse)(int32_t* pX, int32_t* pY)) {
    const host::ScopedLock lock(m_Mutex);
    EnterFrame();
    const int k = m_MouseReads++;
    bool isCaptured = true;
    if (m_pReplay && m_pReplay->HasFrames()) {
        Replay& replay = *m_pReplay;
        *pX = *pY = 0;
        const auto isBefore = [&](const MouseLine& line) { return line.play < m_Play || (line.play == m_Play && line.k < k); };
        while (!m_IsLoading && replay.nextMouse < replay.mouse.size() && isBefore(replay.mouse[replay.nextMouse])) ++replay.nextMouse;
        if (!m_IsLoading && replay.nextMouse < replay.mouse.size()) {
            const MouseLine& line = replay.mouse[replay.nextMouse];
            if (line.play == m_Play && line.k == k) {
                *pX = line.x, *pY = line.y;
                if (line.sensitivity > 0) *pSensitivity = line.sensitivity;
            }
        }
    } else {
        isCaptured = takeMouse(pX, pY);
        if (IsAtRest()) *pX = *pY = 0;
    }
    if (m_pFile && (*pX != 0 || *pY != 0)) {
        std::fprintf(m_pFile, "c %" PRId64 " %d %d %d %.17g\n", m_Play, k, *pX, *pY, *pSensitivity);
        std::fflush(m_pFile);
    }
    return isCaptured;
}

void InputRecording::NoteResize(int width, int height) {
    const host::ScopedLock lock(m_Mutex);
    Open();
    if (!m_pFile) return;
    std::fprintf(m_pFile, "r %" PRId64 " %d %d\n", GetPresentCount(), width, height);
    std::fflush(m_pFile);
}

}  // namespace ounce
