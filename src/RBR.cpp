#include "RBR.hpp"
#include "Dx.hpp"
#include "Globals.hpp"
#include "HedgeHog.hpp"
#include "Pacenote.hpp"
#include "UI.hpp"
#include "Util.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <numeric>
#include <optional>
#include <ranges>
#include <unordered_map>

// Compilation unit global variables
namespace g {
    static uint32_t* camera_type_ptr;
    static uint32_t* car_id_ptr;
    static uint32_t* stage_id_ptr;

    static rbr::GameMode game_mode;
    static rbr::GameMode previous_game_mode;
    static uint32_t current_stage_id;
    static uint32_t current_camera_id;
    static bool is_rendering;
    static bool skip_cube_map;
    static bool is_rendering_cube_map;
    static bool is_rendering_car_shadow;
}

namespace rbr {
    static uintptr_t get_base_address()
    {
        // If ASLR is enabled, the base address is randomized
        static uintptr_t addr;
        addr = reinterpret_cast<uintptr_t>(GetModuleHandle(nullptr));
        if (!addr) {
            dbg("Could not retrieve RBR base address, this may be bad.");
        }
        return addr;
    }

    static uintptr_t get_hedgehog_base_address()
    {
        // If ASLR is enabled, the base address is randomized
        static uintptr_t addr;
        addr = reinterpret_cast<uintptr_t>(GetModuleHandle("HedgeHog3D.dll"));
        if (!addr) {
            dbg("Could not retrieve RBR base address, this may be bad.");
        }
        return addr;
    }

    uintptr_t get_address(uintptr_t target)
    {
        constexpr uintptr_t RBR_ABSOLUTE_LOAD_ADDR = 0x400000;
        return get_base_address() + target - RBR_ABSOLUTE_LOAD_ADDR;
    }

    uintptr_t get_hedgehog_address(uintptr_t target)
    {
        constexpr uintptr_t HEDGEHOG_ABSOLUTE_LOAD_ADDR = 0x10000000;
        return get_hedgehog_base_address() + target - HEDGEHOG_ABSOLUTE_LOAD_ADDR;
    }

    static uintptr_t WNDPROC_ADDR = get_address(0x447AB0);
    static uintptr_t RENDER_FUNCTION_ADDR = get_address(0x47E1E0);
    static uintptr_t CAR_INFO_ADDR = get_address(0x165FC68);
    static uintptr_t HEDGEHOG_RENDER_ADDR = 0x100674e0;
    static uintptr_t RENDER_CUBE_MAP_ADDR = 0x10069cf0;
    static uintptr_t RENDER_CAR_SHADOW_ADDR = 0x10068a40;
    static uintptr_t* GAME_MODE_EXT_2_PTR = reinterpret_cast<uintptr_t*>(get_address(0x007EA678));

    using ChangeCameraFn = void(__thiscall*)(void* p, int cameraType, uint32_t a);
    using PrepareCameraFn = void(__thiscall*)(void* This, float a);
    using SomeFn = void(__thiscall*)(void* This);
    using PostPrepareCameraFn = void(__thiscall*)(void* This, float a);
    static PrepareCameraFn apply_camera_position = reinterpret_cast<PrepareCameraFn>(get_address(0x4825B0));
    static PrepareCameraFn apply_camera_fov = reinterpret_cast<PrepareCameraFn>(get_address(0x4BF690));
    static PostPrepareCameraFn post_prepare_camera = reinterpret_cast<PostPrepareCameraFn>(get_address(0x487320));

    uintptr_t get_wndproc_addr()
    {
        return WNDPROC_ADDR;
    }

    uintptr_t get_render_function_addr()
    {
        return RENDER_FUNCTION_ADDR;
    }

    GameMode get_game_mode()
    {
        return g::game_mode;
    }

    bool is_rendering_cube_map()
    {
        return g::is_rendering_cube_map;
    }

    void __attribute__((regparm(1))) render_cube_map(void* world)
    {
        if (g::skip_cube_map) {
            return;
        }

        g::is_rendering_cube_map = true;
        g::hooks::render_cube_map.call(world);
        g::is_rendering_cube_map = false;
    }

    bool is_rendering_car_shadow()
    {
        return g::is_rendering_car_shadow;
    }

    void __attribute__((regparm(1))) render_car_shadow(void* world)
    {
        g::is_rendering_car_shadow = true;
        g::hooks::render_car_shadow.call(world);
        g::is_rendering_car_shadow = false;
    }

    bool is_rendering()
    {
        return g::is_rendering;
    }

    bool is_using_cockpit_camera()
    {
        if (!g::camera_type_ptr) {
            return false;
        }

        const auto camera = *g::camera_type_ptr;
        return (camera >= 3) && (camera <= 6);
    }

    static bool is_using_cfh_camera()
    {
        if (!g::camera_type_ptr) {
            return false;
        }
        return *g::camera_type_ptr == 13;
    }

    uint32_t get_current_stage_id()
    {
        return g::current_stage_id;
    }

    static uintptr_t get_camera_info_ptr()
    {
        uintptr_t cameraData = *reinterpret_cast<uintptr_t*>(*reinterpret_cast<uintptr_t*>(CAR_INFO_ADDR) + 0x758);
        return *reinterpret_cast<uintptr_t*>(cameraData + 0x10);
    }

    static void write_byte(uint8_t* address, uint8_t newValue)
    {
        DWORD oldProtect;

        // Change memory protection to allow writing
        if (VirtualProtect(address, sizeof(BYTE), PAGE_EXECUTE_READWRITE, &oldProtect)) {
            *address = newValue; // Modify the byte
            // Restore the original protection
            VirtualProtect(address, sizeof(BYTE), oldProtect, &oldProtect);
        } else {
            std::cerr << "Failed to change memory protection." << std::endl;
        }
    }

    static void rebuild_projection(RenderTarget rt, float znear, double eye_distance)
    {
        // Builds the projection of one screen from the screen setup and the per-screen adjustments.

        if (rt > Right || !g::cfg.cameras[rt].has_value() || znear <= 0.0f) {
            return;
        }

        const auto& cam = *g::cfg.cameras[rt];
        const auto& primary = *g::cfg.cameras[Primary];

        const auto& setup = g::cfg.screen_setup;
        const float E = static_cast<float>(eye_distance);
        const float W = static_cast<float>(setup.monitor_width);
        const float H = W * static_cast<float>(primary.h()) / static_cast<float>(primary.w());

        float theta = 0.0f;
        if (rt == Left) {
            theta = -glm::radians(static_cast<float>(setup.side_angle));
        } else if (rt == Right) {
            theta = glm::radians(static_cast<float>(setup.side_angle));
        }

        const float st = std::sin(theta);
        const float ct = std::cos(theta);

        // Screen edge positions in world space (side screens hinged on the center screen edges)
        float x_left_w, x_right_w, z_left_w, z_right_w;
        if (rt == Primary) {
            x_left_w = -W / 2.0f;
            z_left_w = E;
            x_right_w = W / 2.0f;
            z_right_w = E;
        } else if (rt == Left) {
            x_right_w = -W / 2.0f;
            z_right_w = E;
            x_left_w = -W / 2.0f - W * ct;
            z_left_w = E + W * st;
        } else {
            x_left_w = W / 2.0f;
            z_left_w = E;
            x_right_w = W / 2.0f + W * ct;
            z_right_w = E - W * st;
        }

        // The geometry can't be projected if a screen edge is at or behind the eye in the view direction of the screen
        const auto depth = [&](float x, float z) { return x * st + z * ct; };
        if (depth(x_left_w, z_left_w) <= 0.0f || depth(x_right_w, z_right_w) <= 0.0f) {
            return;
        }

        // Angles of the screen edges relative to the rotated view direction
        const float rel_left = std::atan2(x_left_w, z_left_w) - theta;
        const float rel_right = std::atan2(x_right_w, z_right_w) - theta;

        // glm::frustumLH_ZO takes the edges mirrored
        float l = -std::tan(rel_right) * znear;
        float r = -std::tan(rel_left) * znear;

        // The vertical extent comes from the distance between the eye and the screen plane
        float d_perp = E;
        if (rt != Primary) {
            const float sr = std::abs(theta);
            d_perp = W / 2.0f * std::sin(sr) + E * std::cos(sr);
        }
        float t = (H / 2.0f) / d_perp * znear;
        float b = -t;

        // Bezel correction: shift in the screen plane (mm -> frustum units)
        const float dl = static_cast<float>(cam.bezel_x) / W * (r - l);
        const float db = static_cast<float>(cam.bezel_y) / H * (t - b);
        l += dl;
        r += dl;
        b += db;
        t += db;

        // Scale the horizon offset with the frustum height so it shifts every screen equally.
        const auto yoffs = znear * g::cfg.horizon_adjustment.value_or(0.0f) * (E / d_perp);
        b += yoffs;
        t += yoffs;

        g::projection_matrix[rt] = glm::frustumLH_ZO(l, r, b, t, znear, 10000.0f);
    }

    // Eye distance of one camera during a stage.
    //
    // The eye distance and the FoV of the camera are two ways to say the same thing, and they are kept in sync:
    // when the FoV is changed in the camera editor of Pacenote, the eye distance follows it, and when the eye distance is
    // changed in the F6 menu, the FoV follows that.
    struct CameraView {
        std::optional<double> saved; // Eye distance saved for the car. If unset, the default is used.
        std::optional<double> current;
        float fov = 0.0f; // FoV of the camera in the game, as last seen
        float saved_fov = 0.0f; // The same, when nothing was changed
        double file_fov = 0.0;
        ULONGLONG loaded_at = 0;
        std::filesystem::path ini_path;
        std::filesystem::file_time_type ini_time;

        bool is_changed() const { return current != saved; }
    };

    static std::unordered_map<uint32_t, CameraView> camera_views;
    static bool pacenote_sync_failed;
    static constexpr float CAMERA_FOV_TOLERANCE = 0.01f;
    static constexpr double CAMERA_FOV_FILE_TOLERANCE = 0.05;

    static const float* get_editable_camera_fov_ptr(uint32_t camera_id)
    {
        switch (camera_id) {
            case 3: return reinterpret_cast<const float*>(get_camera_info_ptr() + 0x348);
            case 4: return reinterpret_cast<const float*>(get_camera_info_ptr() + 0x380);
            case 5: return reinterpret_cast<const float*>(get_camera_info_ptr() + 0x3b8);
            default: return nullptr;
        }
    }

    static double primary_aspect()
    {
        const auto& primary = *g::cfg.cameras[Primary];
        return static_cast<double>(primary.w()) / primary.h();
    }

    static double eye_distance_to_fov(double eye_distance)
    {
        return ScreenSetup::game_fov_from_eye_distance(g::cfg.screen_setup.monitor_width, primary_aspect(), eye_distance);
    }

    static double fov_to_eye_distance(double fov)
    {
        return ScreenSetup::eye_distance_from_game_fov(g::cfg.screen_setup.monitor_width, primary_aspect(), fov);
    }

    static CameraView* get_current_view()
    {
        // The value belongs to the camera it was loaded for, not to e.g. replay cameras
        if (!g::camera_type_ptr || *g::camera_type_ptr != g::current_camera_id) {
            return nullptr;
        }

        const auto view = camera_views.find(g::current_camera_id);
        return view == camera_views.end() ? nullptr : &view->second;
    }

    static std::filesystem::file_time_type get_file_time(const std::filesystem::path& path)
    {
        std::error_code ec;
        const auto time = std::filesystem::last_write_time(path, ec);
        return ec ? std::filesystem::file_time_type {} : time;
    }

    // Writes the matching FoV to the car, so that the camera editor shows it the next time the car is loaded.
    // The FoV of cars that use the default eye distance is left as it is.
    static void save_matching_fov(uint32_t camera_id, CameraView& view)
    {
        if (view.saved && get_editable_camera_fov_ptr(camera_id)) {
            const auto fov = eye_distance_to_fov(*view.saved);
            const auto file_fov = Config::load_camera_fov(*g::car_id_ptr, camera_id);
            if (file_fov && std::abs(*file_fov - fov) > CAMERA_FOV_FILE_TOLERANCE) {
                Config::save_camera_fov(*g::car_id_ptr, camera_id, fov);
            }
        }
        view.ini_time = get_file_time(view.ini_path);
    }

    static bool save_view(uint32_t camera_id, CameraView& view)
    {
        if (!Config::update_car_eye_distance(*g::car_id_ptr, camera_id, view.current)) {
            return false;
        }

        view.saved = view.current;
        view.saved_fov = view.fov;
        save_matching_fov(camera_id, view);
        return true;
    }

    static void load_view(uint32_t camera_id)
    {
        if (camera_views.contains(camera_id) || !Config::camera_id_to_personal_ini_camera_name(camera_id)) {
            return;
        }

        CameraView view;
        view.saved = Config::load_car_eye_distance(*g::car_id_ptr, camera_id);
        view.current = view.saved;
        view.loaded_at = GetTickCount64();
        view.ini_path = Config::resolve_car_ini_path(*g::car_id_ptr).value_or("");
        view.file_fov = Config::load_camera_fov(*g::car_id_ptr, camera_id).value_or(0.0);
        if (const auto* fov = get_editable_camera_fov_ptr(camera_id)) {
            view.fov = view.saved_fov = *fov;
        }
        save_matching_fov(camera_id, view);
        camera_views[camera_id] = view;
    }

    // Keeps the eye distance and the camera FoV in sync. Called every frame.
    static void sync_view(CameraView& view)
    {
        const auto camera_id = g::current_camera_id;
        const auto* fov = get_editable_camera_fov_ptr(camera_id);
        if (!fov || !(*fov >= 1.0f && *fov < 180.0f) || pacenote::is_custom_camera_active(camera_id)) {
            return;
        }

        if (std::abs(*fov - view.fov) > CAMERA_FOV_TOLERANCE) {
            view.fov = *fov;

            // Pacenote may load the camera from the file after the stage has started. That is not an edit.
            const bool is_reload = std::abs(*fov - view.file_fov) < CAMERA_FOV_FILE_TOLERANCE && GetTickCount64() - view.loaded_at < 3000;
            if (!is_reload) {
                view.current = std::abs(*fov - view.saved_fov) < CAMERA_FOV_TOLERANCE ? view.saved : fov_to_eye_distance(*fov);
            }
        }

        const auto wanted_fov = eye_distance_to_fov(view.current.value_or(g::cfg.screen_setup.eye_distance));
        if (!pacenote_sync_failed && std::abs(wanted_fov - view.fov) > CAMERA_FOV_TOLERANCE
            && pacenote::set_camera_fov(camera_id, static_cast<float>(glm::radians(wanted_fov)))) {
            view.fov = *fov;
            if (!view.is_changed()) {
                view.saved_fov = view.fov;
            }
            if (std::abs(wanted_fov - view.fov) > CAMERA_FOV_TOLERANCE) {
                dbg("Pacenote did not accept the camera FoV");
                pacenote_sync_failed = true;
            }
        }

        // When the camera is saved in the camera editor, save the eye distance as well.
        // Only the timestamp of the file is checked here, as reading the file causes stuttering.
        static ULONGLONG last_check;
        const auto now = GetTickCount64();
        if (view.is_changed() && now - last_check > 250) {
            last_check = now;
            const auto ini_time = get_file_time(view.ini_path);
            if (ini_time != view.ini_time) {
                view.ini_time = ini_time;
                const auto file_fov = Config::load_camera_fov(*g::car_id_ptr, camera_id);
                if (file_fov && std::abs(*file_fov - view.fov) < CAMERA_FOV_FILE_TOLERANCE) {
                    save_view(camera_id, view);
                }
            }
        }
    }

    static std::optional<double> current_car_eye_distance()
    {
        const auto* view = get_current_view();
        if (!view) {
            return std::nullopt;
        }

        // Cameras made by the user have a FoV of their own, which is not saved for the car
        if (const auto* fov = get_editable_camera_fov_ptr(g::current_camera_id); fov && *fov >= 1.0f && pacenote::is_custom_camera_active(g::current_camera_id)) {
            return fov_to_eye_distance(*fov);
        }
        return view->current;
    }

    EyeDistanceInfo get_eye_distance_info()
    {
        const auto* view = get_current_view();
        const auto eye_distance = current_car_eye_distance().value_or(g::cfg.screen_setup.eye_distance);
        return {
            .eye_distance = eye_distance,
            .fov_rad = glm::radians(eye_distance_to_fov(eye_distance)),
            .is_editable = view && !pacenote::is_custom_camera_active(g::current_camera_id),
            .is_default = view && !view->current,
            .is_changed = view && view->is_changed(),
        };
    }

    void set_car_eye_distance(std::optional<double> eye_distance)
    {
        if (auto* view = get_current_view()) {
            view->current = eye_distance.transform([](double d) { return std::clamp(d, 50.0, 5000.0); });
        }
    }

    void set_car_fov(double fov_rad)
    {
        set_car_eye_distance(fov_to_eye_distance(glm::degrees(std::clamp(fov_rad, 0.1, 2.5))));
    }

    bool has_unsaved_eye_distances()
    {
        return std::ranges::any_of(camera_views, [](const auto& view) { return view.second.is_changed(); });
    }

    bool save_eye_distances()
    {
        bool ok = true;
        for (auto& [camera_id, view] : camera_views) {
            if (view.is_changed()) {
                ok = save_view(camera_id, view) && ok;
            }
        }
        return ok;
    }

    // Moves to a changed eye distance over a few frames, as the steps are clearly visible otherwise
    static double smooth_eye_distance(double target)
    {
        static double value;
        static uint32_t camera_id;
        static GameMode game_mode;
        static std::chrono::steady_clock::time_point previous;

        const auto now = std::chrono::steady_clock::now();
        const auto dt = std::chrono::duration<double>(now - previous).count();
        const bool is_same_view = camera_id == *g::camera_type_ptr && game_mode == g::game_mode;
        previous = now;
        camera_id = *g::camera_type_ptr;
        game_mode = g::game_mode;

        if (!is_same_view || dt > 0.25 || std::abs(target - value) < 0.05) {
            value = target;
        } else {
            value += (target - value) * (1.0 - std::exp(-dt / 0.06));
        }
        return value;
    }

    static void update_projections(uintptr_t p)
    {
        const auto* render_fov_ptr = reinterpret_cast<const float*>(p + 0x70 + 0x2c0);
        const float* original_fov_ptr;
        float* z_near_ptr = reinterpret_cast<float*>(p + 0x70 + 0x290);

        // Pacenote can set the FoV of the bumper, bonnet and internal cameras.
        switch (*g::camera_type_ptr) {
            case 3:
                original_fov_ptr = reinterpret_cast<float*>(get_camera_info_ptr() + 0x348);
                break;

            case 4:
                original_fov_ptr = reinterpret_cast<float*>(get_camera_info_ptr() + 0x380);
                break;

            case 5:
                original_fov_ptr = reinterpret_cast<float*>(get_camera_info_ptr() + 0x3b8);
                break;

            default:
                original_fov_ptr = render_fov_ptr;
        }

        const bool pre_stage = g::game_mode == GameMode::PreStage;
        if (!pre_stage && *original_fov_ptr == 0.0f) {
            return;
        }

        // Z-near at 0 breaks Z-buffer (and does not make sense anyway), so force it non-zero
        *z_near_ptr = std::max(0.01f, *z_near_ptr);

        if (g::cfg.needs_legacy_conversion && g::game_mode == GameMode::Driving) [[unlikely]] {
            // The game FoV is always relative to 4:3, regardless of the resolution
            g::cfg.convert_from_legacy_fov(glm::radians(*original_fov_ptr / (4.0f / 3.0f)));
            if (g::cfg.write("Plugins\\openRBRTriples.toml")) {
                g::saved_cfg = g::cfg;
            } else {
                dbg("Could not save the converted openRBRTriples.toml");
            }
        }

        double eye_distance = g::cfg.screen_setup.eye_distance;
        if (pre_stage || is_using_cfh_camera()) {
            // Use the game camera's FoV as a minimum
            const auto& primary = *g::cfg.cameras[Primary];
            const auto& setup = g::cfg.screen_setup;
            const double aspect = static_cast<double>(primary.w()) / primary.h();
            const auto vertical_fov = glm::radians(*render_fov_ptr / (4.0f / 3.0f));
            const auto camera_setup = ScreenSetup::from_fov(setup.monitor_width, aspect, vertical_fov);
            eye_distance = std::min(setup.eye_distance, camera_setup.eye_distance);
        } else if (g::game_mode != GameMode::MainMenu) {
            if (auto* view = get_current_view()) {
                sync_view(*view);
            }
            eye_distance = smooth_eye_distance(current_car_eye_distance().value_or(eye_distance));
        }

        // Rebuilt every frame so that all adjustments apply immediately
        for (size_t i = 0; i < g::cfg.cameras.size(); ++i) {
            rebuild_projection(static_cast<RenderTarget>(i), *z_near_ptr, eye_distance);
        }
    }

    static void write_bytes(uint8_t* address, uint8_t* data, int length)
    {
        DWORD oldProtect;

        // Change memory protection to allow writing
        if (VirtualProtect(address, length, PAGE_EXECUTE_READWRITE, &oldProtect)) {
            std::memcpy(address, data, length);
            // Restore the original protection
            VirtualProtect(address, length, oldProtect, &oldProtect);
        } else {
            std::cerr << "Failed to change memory protection." << std::endl;
        }
    }

    static bool init_or_update_game_data(uintptr_t ptr)
    {
        static bool window_resized = false;
        if (!window_resized) [[unlikely]] {
            D3DPRESENT_PARAMETERS params;
            g::swapchain->GetPresentParameters(&params);
            const auto valid_cameras = g::cfg.cameras | std::views::filter([](const auto& cam) { return cam.has_value(); }) | std::ranges::to<std::vector>();
            const auto xmin = (*std::min_element(valid_cameras.cbegin(), valid_cameras.cend(), [](const auto& a, const auto& b) { return a->x() < b->x(); }))->x();
            SetWindowPos(g::main_window, HWND_TOP, xmin, 0, params.BackBufferWidth, params.BackBufferHeight, SWP_NOREPOSITION | SWP_FRAMECHANGED);
            window_resized = true;
        }

        if (!g::hooks::hedgehog_render.call) {
            g::hooks::hedgehog_render = Hook(*reinterpret_cast<decltype(hedgehog_render)*>(get_hedgehog_address(HEDGEHOG_RENDER_ADDR)), hedgehog_render);
            g::hooks::render_cube_map = Hook(reinterpret_cast<decltype(render_cube_map)*>(get_hedgehog_address(RENDER_CUBE_MAP_ADDR)), &render_cube_map);
            g::hooks::render_car_shadow = Hook(reinterpret_cast<decltype(render_car_shadow)*>(get_hedgehog_address(RENDER_CAR_SHADOW_ADDR)), &render_car_shadow);
        }

        static bool fenceFixApplied = false;
        if (!fenceFixApplied) {
            // Apply (at most once) a patch that makes a point-in-frustum check that makes fences
            // not disppear at high FoVs.
            uint8_t patched_bytes[] { 0xB8, 0x01, 0x00, 0x00, 0x00, 0xC2, 0x08, 0x00 };
            write_bytes((uint8_t*)get_address(0x4bf9d0), patched_bytes, sizeof(patched_bytes));
            fenceFixApplied = true;
        }

        auto game_mode = *reinterpret_cast<GameMode*>(ptr + 0x728);
        if (game_mode != g::game_mode) [[unlikely]] {
            g::previous_game_mode = g::game_mode;
            g::game_mode = game_mode;
        }

        if (!g::camera_type_ptr) [[unlikely]] {
            g::camera_type_ptr = reinterpret_cast<uint32_t*>(get_camera_info_ptr());
        }

        if (!g::stage_id_ptr) [[unlikely]] {
            const auto game_mode_ext_2 = *reinterpret_cast<uintptr_t*>(*GAME_MODE_EXT_2_PTR + 0x70);
            g::car_id_ptr = reinterpret_cast<uint32_t*>(game_mode_ext_2 + 0x1C);
            g::stage_id_ptr = reinterpret_cast<uint32_t*>(game_mode_ext_2 + 0x20);
        }

        if (g::previous_game_mode != g::game_mode && g::game_mode == GameMode::PreStage) {
            g::cfg.horizon_adjustment = std::nullopt;
            camera_views.clear();
        }

        if (g::current_stage_id != *g::stage_id_ptr) {
            g::current_stage_id = *g::stage_id_ptr;
            g::cfg.horizon_adjustment = std::nullopt;
            camera_views.clear();
        }

        auto should_draw = *reinterpret_cast<uint32_t*>(ptr + 0x720) == 0;
        if (should_draw && (g::game_mode == GameMode::MainMenu || g::game_mode == GameMode::Driving || g::game_mode == GameMode::Replay || g::game_mode == GameMode::Pause || g::game_mode == GameMode::PreStage)) {
            if (g::game_mode == GameMode::Driving && g::car_id_ptr) {
                const auto camera_id = *g::camera_type_ptr;
                if (!g::cfg.horizon_adjustment.has_value() || g::current_camera_id != camera_id) {
                    g::cfg.horizon_adjustment = Config::load_horizon_adjustment(*g::car_id_ptr, camera_id);
                    g::current_camera_id = camera_id;
                    load_view(camera_id);
                }
            }

            update_projections(ptr);
            if (g::game_mode == GameMode::Driving) {
                ui::draw();
                ui::tick();
            }
        }

        return should_draw;
    }

    bool update_current_horizon_adjustment()
    {
        if (!g::car_id_ptr || !g::camera_type_ptr || !g::cfg.horizon_adjustment) {
            return false;
        }

        return Config::insert_or_update_horizon_adjustment(*g::car_id_ptr, *g::camera_type_ptr, g::cfg.horizon_adjustment.value());
    }

    // RBR 3D scene draw function is rerouted here
    void __fastcall render(void* p)
    {
        auto do_rendering = init_or_update_game_data(reinterpret_cast<uintptr_t>(p));

        if (!do_rendering) [[unlikely]] {
            return;
        }

        static RenderTarget render_target_to_skip = RenderTarget::Left;

        g::is_rendering = true;
        g::skip_cube_map = false;

        if (dx::is_using_multiview_rendering()) {
            dx::set_render_target(RenderTarget::Primary, true);
            g::hooks::render.call(p);
        } else {
            for (const auto& [i, c] : enumerate(g::cfg.cameras)) {
                if (!c.has_value()) {
                    continue;
                }

                if (g::cfg.side_monitors_half_hz && i == render_target_to_skip) {
                    continue;
                }

                dx::set_render_target(static_cast<RenderTarget>(i));
                g::hooks::render.call(p);
                g::skip_cube_map = true; // Render once per frame
            };
        }

        render_target_to_skip = (render_target_to_skip == RenderTarget::Right) ? RenderTarget::Left : RenderTarget::Right;
        dx::set_render_target(RenderTarget::UI, true);
        g::is_rendering = false;
    }

    void __fastcall hedgehog_render(void* world, void* edx)
    {
        (void)edx;
        if (dx::is_using_multiview_rendering()) {
            hedgehog::cull_all_screens(world);
        } else {
            hedgehog::cull_current_screen(world);
        }
        g::hooks::hedgehog_render.call(world, edx);
    }
}

namespace rbrhud {
    bool is_loaded()
    {
        static bool tried_to_obtain;
        static bool is_loaded;

        if (!tried_to_obtain) {
            auto handle = GetModuleHandle("Plugins\\RBRHUD.dll");
            is_loaded = (handle != nullptr);
        }
        return is_loaded;
    }
}
