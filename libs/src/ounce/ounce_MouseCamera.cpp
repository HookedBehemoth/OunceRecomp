#include "ounce/ounce_MouseCamera.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <span>

#include "game/game_PlayerCamera.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "host/os.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_PlayerInput.h"

namespace ounce {

namespace {

constexpr s64 kViewNs = 150000000;   // (a camera updated this recently is still the view)
constexpr double kDegreesPerCount = 0.1;

constinit MouseCamera s_MouseCamera;

/// The angles as the game keeps them: limits in order within +-90, angles finite
bool HasAngles(const game::PlayerCamera& camera) {
    const f32 low = camera.pitchMin, high = camera.pitchMax;
    return low >= -90.0f && low < high && high <= 90.0f && std::isfinite(camera.pitch) && std::fabs(camera.yaw) <= 360.0f;
}

f32 WrapDegrees(f32 angle) {
    while (angle > 180.0f) angle -= 360.0f;
    while (angle < -180.0f) angle += 360.0f;
    return angle;
}

}  // namespace

MouseCamera& GetMouseCamera() { return s_MouseCamera; }

// Aiming the slingshot in first person leaves this camera updating with state 0 while another one draws (traced at Hyrule Castle); shops
// are reported the same. In any other state the mouse is the right stick, which those views turn by
bool MouseCamera::IsView(const game::PlayerCamera& camera) {
    if (camera.state == game::PlayerCamera::State_Follows || camera.state == game::PlayerCamera::State_TurnedByPlayer) return true;
    // (each such state once: what another view, Z-targeting, climbing or swimming, is, to add here if one of them should turn with the mouse)
    const std::span<const u32> logged(m_Others, static_cast<size_t>(m_OtherStates));
    if (m_OtherStates < kLogged && std::ranges::find(logged, camera.state) == logged.end()) {
        m_Others[m_OtherStates++] = camera.state;
        host::Log("mouse native: camera state %u: the mouse is the right stick", static_cast<u32>(camera.state));
    }
    return false;
}

void MouseCamera::Turn(game::PlayerCamera& camera) {
    if (!HasAngles(camera)) return;
    m_pCamera.store(&camera);
    const host::Settings& settings = host::GetSettings();
    if (settings.Get(setting::MOUSE_CAMERA) != static_cast<int>(MouseCameraSetting::Native)) return;
    if (!IsView(camera)) {
        m_LastTurnNs.store(0);   // (at once: the stick takes the next motion, not one burst once the time is over)
        return;
    }
    m_LastTurnNs.store(host::NowNs());
    if (m_pTurned != &camera) {
        m_pTurned = &camera;
        if (m_Cameras++ < kLogged) host::Log("mouse native: the player camera at %p turns with the mouse", static_cast<const void*>(&camera));
    }
    const CameraMotion motion = TakeCameraMotion();
    if (!motion.isCaptured || (motion.x == 0 && motion.y == 0)) return;
    const double degrees = kDegreesPerCount * motion.sensitivity;
    const s32 down = settings.Get(setting::MOUSE_INVERT_Y) ? -motion.y : motion.y;
    camera.yaw = WrapDegrees(camera.yaw - static_cast<f32>(motion.x * degrees));
    camera.pitch = std::clamp(camera.pitch + static_cast<f32>(down * degrees), camera.pitchMin, camera.pitchMax);
    if ((m_Moves++ & 4095) == 0) {
        host::Log("mouse native: %lld moves applied; pitch %.2f yaw %.2f", static_cast<long long>(m_Moves), static_cast<double>(camera.pitch), static_cast<double>(camera.yaw));
    }
}

MouseCamera::Owner MouseCamera::GetOwner() {
    if (!m_IsLogged.exchange(true)) host::Log("mouse native: on (the menu's Mouse camera, or mouse_camera=native)");
    if (host::NowNs() - m_LastTurnNs.load() >= kViewNs) return Owner::Stick;
    s32 x, y;   // (only to know the capture: the motion is the camera's)
    const bool isCaptured = hos_mouse_take(&x, &y) != 0;
    if (x != 0 || y != 0) hos_mouse_give_back(x, y);
    return isCaptured ? Owner::Camera : Owner::Nobody;
}

bool MouseCamera::WriteState(char* pOut, size_t size) const {
    const game::PlayerCamera* const pCamera = m_pCamera.load();
    if (pCamera == nullptr) return false;
    f32 values[sizeof(*pCamera) / sizeof(f32)];
    std::memcpy(values, pCamera, sizeof(values));
    double sum = 0;
    for (const f32 value : values) {
        // (a word of an address is no such float)
        if (std::fabs(value) > 1e-3f && std::fabs(value) < 1e5f) sum += static_cast<double>(value);
    }
    std::snprintf(pOut, size, "camera yaw %.4f pitch %.4f | sum %.4f", static_cast<double>(pCamera->yaw), static_cast<double>(pCamera->pitch), sum);
    return true;
}

}  // namespace ounce
