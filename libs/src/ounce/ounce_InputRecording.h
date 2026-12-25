#pragma once

#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

#include "host/host_Mutex.h"
#include "host/media/host_Motion.h"
#include "ounce_PadState.h"

namespace ounce {

/// input.record=<dir>: everything that a player decides and the game is given goes to <dir>/input.rec, a line each, flushed (a
/// kill loses nothing); hos_main.c copies the saves to <dir>/user before the game starts. input.replay=<file>: the file's
/// states in place of the devices', until its last line of any kind.
///
/// Format 3, by the game's frames (its clock moved), each kind of input one state a frame, taken at its first read in it: the
/// game reads its inputs on several threads in no fixed order. Frames in a load do not count, as a load takes another number
/// of frames each run; in one the game is given controls that are let go and a gyroscope that lies still, recorded or not. While recording or replaying, the game's
/// time steps a fixed 1/<cap> s a frame (input.fixed_step), as no replay can match a step that follows the clock.
/// - '#': notes. The first, "# ounce input record 3 build=<version> <key>=<value> ...", has every setting that the session was
///   given but a run's own, window_size and input.fixed_step. ounce run --replay passes them as --set.
/// - "<frame> <present> <ms> <buttons hex> <lx> <ly> <rx> <ry> <play> <loading>": the pad, when it changes, once a second and
///   when a load begins or ends. `play`: the frames so far that were not in a load.
/// - "m <play> <k> <loading> <n> <newest>": the frame's six-axis readings (k 0): n live ones, the newest numbered <newest>; n 0:
///   a pad lying still. "M <number> <interval ns> <18 floats' bits, hex>" after it: each reading that no line had before
///   (acceleration, angular velocity, angle, direction).
/// - "c <play> <k> <dx> <dy> <sensitivity>": the mouse's motion that the frame's k-th mouse camera update took.
/// - "r <present> <w> <h>": the window's new size; a replay resizes at that present (debug.resize).
/// - "p <play> <text>": every 60 frames the game's state (game_state_text); a replay compares its own.
/// Format 2, pad lines alone, is replayed by the read's number, or by input.replay_key.
class InputRecording {
public:
    constexpr InputRecording() = default;

    /// Whether input.record or input.replay is given. Without them the reads are the devices' as they come
    static bool IsWanted();

    /// The frame's pad state: the devices', or the replay's
    void PassPad(PadState* pState);
    /// The frame's readings, newest first: how many. In: `liveCount` of them are the devices'
    int PassMotion(std::span<host::media::MotionSample> samples, int liveCount);
    /// The motion that the mouse camera takes, and its sensitivity (in: the setting's); the devices' by takeMouse. Whether the
    /// mouse is captured
    bool PassMouse(int32_t* pX, int32_t* pY, double* pSensitivity, bool (*takeMouse)(int32_t* pX, int32_t* pY));
    void NoteResize(int width, int height);

private:
    struct PadLine {
        int64_t keys[4];   ///< the read, the present, the ms, the frame outside loads
        PadState state;
    };
    struct MotionLine {
        int64_t play, newest;
        int k, count;
        size_t defined;   ///< the readings up to it, its own too
    };
    struct MouseLine {
        int64_t play;
        int k;
        int32_t x, y;
        double sensitivity;   ///< 0: a recording without it
    };
    struct StateLine {
        int64_t play;
        std::string text;
    };
    /// input.replay's file
    struct Replay {
        int version = 2;
        std::vector<PadLine> pads;
        std::vector<MotionLine> motions;
        std::vector<host::media::MotionSample> samples;
        std::vector<MouseLine> mouse;
        std::vector<StateLine> states;
        bool isDefining = false;   ///< the last motion line was kept: the readings that follow are its own
        // Where it is
        size_t nextPad = 0, nextMotion = 0, nextMouse = 0, nextState = 0;
        int64_t checked = 0, different = 0;
        int64_t lastPlay = 0;   ///< the last frame that a line is of

        void ReadLine(const char* pLine);
        bool HasFrames() const { return version >= 3; }
    };

    void Open();
    void WriteHead();
    void OpenReplay();
    void EnterFrame();
    /// In a load the frames are not the recording's
    bool IsAtRest() const { return m_IsLoading && (m_pFile || (m_pReplay && m_pReplay->HasFrames())); }
    bool ReplayPad(const int64_t (&keys)[4], PadState* pState);
    int ReplayMotion(std::span<host::media::MotionSample> samples, int k);
    void WritePad(const int64_t (&keys)[4], const PadState& state);
    void WriteMotion(std::span<const host::media::MotionSample> samples, int k);
    void CheckState();

    host::Mutex m_Mutex;
    bool m_IsOpen = false;
    std::FILE* m_pFile = nullptr;
    Replay* m_pReplay = nullptr;   ///< null: none, or over

    // The frame
    double m_Clock = -1;
    int64_t m_Reads = 0, m_Play = 0, m_StartNs = 0;
    bool m_IsLoading = false;
    int m_MotionReads = 0, m_MouseReads = 0;

    // What each kind was given in it
    int64_t m_PadFrame = 0, m_MotionFrame = 0;
    PadState m_Pad;
    host::media::MotionSample m_Motion[host::media::kMotionHistory]{};
    int m_MotionCount = 0;

    // The last written
    PadState m_WrittenPad;
    int64_t m_WrittenMs = 0;
    int m_WrittenLoading = -1;   ///< (-1: nothing yet)
    int64_t m_WrittenSample = -1;
};
InputRecording& GetInputRecording();

}  // namespace ounce
