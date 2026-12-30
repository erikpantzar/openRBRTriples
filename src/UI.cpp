#define NK_IMPLEMENTATION
#define NK_D3D9_IMPLEMENTATION

#include "UI.hpp"

#include <backends/imgui_impl_dx9.h>
#include <backends/imgui_impl_win32.h>

#include "Globals.hpp"

#include <cmath>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

extern void toggle_side_monitor_setting(bool forward);
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace ui {
#include "Font.hpp"

    static IDirect3DDevice9* dev;
    static uint8_t show_on_camera = 0;
    static size_t selected_row = 0;
    static float x_pos = 0;
    static bool has_frame = false;
    static ImFontConfig font_cfg;
    static bool horizon_adjustment_changed;
    static bool save_failed;
    static ULONGLONG saved_at;

    struct Row {
        const char* section;
        std::string label;
        std::string value;
        const char* help;
        bool enabled = true;
        // The direction is -1 or 1, and it is multiplied by 10 when Shift is held
        std::function<void(double)> adjust = {};
        std::function<void()> select = {};
    };

    void init(HWND wnd, IDirect3DDevice9* device, int width, int height)
    {
        dev = device;

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags = ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NoMouse;

        ImGui_ImplWin32_Init(wnd);
        ImGui_ImplDX9_Init(device);

        font_cfg.FontDataOwnedByAtlas = false;
        io.Fonts->AddFontFromMemoryTTF(font, font_size, 18.0, &font_cfg);
    }

    static bool has_unsaved_changes()
    {
        return !(g::cfg == g::saved_cfg) || horizon_adjustment_changed || rbr::has_unsaved_eye_distances();
    }

    static void save()
    {
        save_failed = false;
        if (!(g::cfg == g::saved_cfg)) {
            if (g::cfg.write("Plugins\\openRBRTriples.toml")) {
                g::saved_cfg = g::cfg;
            } else {
                save_failed = true;
            }
        }
        if (horizon_adjustment_changed) {
            if (rbr::update_current_horizon_adjustment()) {
                horizon_adjustment_changed = false;
            } else {
                dbg("Unable to update current horizon adjustment");
                save_failed = true;
            }
        }
        if (!rbr::save_eye_distances()) {
            save_failed = true;
        }
        saved_at = GetTickCount64();
    }

    static const char* save_status()
    {
        if (save_failed) {
            return "Could not save";
        }
        if (has_unsaved_changes()) {
            return "Unsaved changes";
        }
        return (saved_at != 0 && GetTickCount64() - saved_at < 2000) ? "Saved" : "No changes";
    }

    static std::vector<Row> get_rows()
    {
        constexpr auto THIS_CAR = "THIS CAR AND CAMERA";
        constexpr auto ALL_CARS = "ALL CARS";
        constexpr auto SIDE_SCREENS = "SIDE SCREENS";

        std::vector<Row> rows;

        const auto eye = rbr::get_eye_distance_info();
        const auto reset_eye_distance = [] { rbr::set_car_eye_distance(std::nullopt); };
        rows.push_back({
            .section = THIS_CAR,
            .label = "Eye distance",
            .value = std::format("{}{:.0f} mm", eye.is_default ? "(default)  " : "", eye.eye_distance),
            .help = "Shorter gives a wider view. Changes the camera FoV as well. Enter: use the default.",
            .enabled = eye.is_editable,
            .adjust = [](double d) { rbr::set_car_eye_distance(std::round(rbr::get_eye_distance_info().eye_distance) + d); },
            .select = reset_eye_distance,
        });
        rows.push_back({
            .section = THIS_CAR,
            .label = "Camera FoV",
            .value = std::format("{:.3f}  ({:.1f} deg)", eye.fov_rad, glm::degrees(eye.fov_rad)),
            .help = "The same number as FOV in Pacenote's camera editor. Changes the eye distance as well. Enter: use the default.",
            .enabled = eye.is_editable,
            .adjust = [](double d) { rbr::set_car_fov(std::round(rbr::get_eye_distance_info().fov_rad * 1000.0) / 1000.0 + d * 0.001); },
            .select = reset_eye_distance,
        });
        rows.push_back({
            .section = THIS_CAR,
            .label = "Horizon",
            .value = std::format("{:.3f}", g::cfg.horizon_adjustment.value_or(0.0f)),
            .help = "Moves the horizon up or down on all screens. Enter: reset to 0.",
            .adjust = [](double d) {
                g::cfg.horizon_adjustment = g::cfg.horizon_adjustment.value_or(0.0f) + static_cast<float>(d * 0.001);
                horizon_adjustment_changed = true; },
            .select = [] {
                g::cfg.horizon_adjustment = 0.0f;
                horizon_adjustment_changed = true; },
        });

        rows.push_back({
            .section = ALL_CARS,
            .label = "Default eye distance",
            .value = std::format("{:.0f} mm", g::cfg.screen_setup.eye_distance),
            .help = "From your eyes to the center screen. Used by cars without a value of their own.",
            .adjust = [](double d) {
                g::cfg.screen_setup.eye_distance += d;
                g::cfg.screen_setup = g::cfg.screen_setup.clamped(); },
        });
        rows.push_back({
            .section = ALL_CARS,
            .label = "Monitor width",
            .value = std::format("{:.0f} mm", g::cfg.screen_setup.monitor_width),
            .help = "Width of the picture on one monitor, without the bezels.",
            .adjust = [](double d) {
                g::cfg.screen_setup.monitor_width += d;
                g::cfg.screen_setup = g::cfg.screen_setup.clamped(); },
        });
        rows.push_back({
            .section = ALL_CARS,
            .label = "Side monitor angle",
            .value = std::format("{:.1f} deg", g::cfg.screen_setup.side_angle),
            .help = "How far the side monitors are turned towards you. 0 is flat.",
            .adjust = [](double d) {
                g::cfg.screen_setup.side_angle += d * 0.5;
                g::cfg.screen_setup = g::cfg.screen_setup.clamped(); },
        });

        const auto add_screen_row = [&](RenderTarget tgt, const char* label, const char* unit, double CameraConfig::* member, double step, const char* help) {
            const auto& cam = g::cfg.cameras[tgt];
            rows.push_back({
                .section = SIDE_SCREENS,
                .label = label,
                .value = cam ? std::format("{:.1f} {}", (*cam).*member, unit) : std::string("no screen"),
                .help = help,
                .enabled = cam.has_value(),
                .adjust = [=](double d) { (*g::cfg.cameras[tgt]).*member += d * step; },
                .select = [=] { (*g::cfg.cameras[tgt]).*member = 0.0; },
            });
        };
        constexpr auto BEZEL_HELP = "Moves the picture to make up for the bezels. Enter: reset to 0.";
        constexpr auto ANGLE_HELP = "Fine tuning on top of the side monitor angle. Enter: reset to 0.";
        add_screen_row(Left, "Left bezel, horizontal", "mm", &CameraConfig::bezel_x, 0.5, BEZEL_HELP);
        add_screen_row(Left, "Left bezel, vertical", "mm", &CameraConfig::bezel_y, 0.5, BEZEL_HELP);
        add_screen_row(Left, "Left angle adjustment", "deg", &CameraConfig::angle_adjustment, 0.1, ANGLE_HELP);
        add_screen_row(Right, "Right bezel, horizontal", "mm", &CameraConfig::bezel_x, 0.5, BEZEL_HELP);
        add_screen_row(Right, "Right bezel, vertical", "mm", &CameraConfig::bezel_y, 0.5, BEZEL_HELP);
        add_screen_row(Right, "Right angle adjustment", "deg", &CameraConfig::angle_adjustment, 0.1, ANGLE_HELP);
        rows.push_back({
            .section = SIDE_SCREENS,
            .label = "Half FPS on side screens",
            .value = g::cfg.side_monitors_half_hz ? "On" : "Off",
            .help = "Better performance, but less smooth side screens. No effect with multiview rendering.",
            .adjust = [](double d) { toggle_side_monitor_setting(d > 0.0); },
            .select = [] { toggle_side_monitor_setting(true); },
        });

        rows.push_back({
            .section = "",
            .label = "Save",
            .value = save_status(),
            .help = "Enter: save everything. Eye distance, FoV and horizon are saved for the car.",
            .enabled = has_unsaved_changes(),
            .select = save,
        });
        return rows;
    }

    static void move_selection(const std::vector<Row>& rows, bool down)
    {
        for (size_t i = 0; i < rows.size(); ++i) {
            selected_row = (selected_row + (down ? 1 : rows.size() - 1)) % rows.size();
            if (rows[selected_row].enabled) {
                return;
            }
        }
    }

    void tick()
    {
        if (ImGui::IsKeyPressed(ImGuiKey_F6, false)) {
            show_on_camera = (show_on_camera + 1) % (g::cfg.valid_cameras.size() + 1);
            if (show_on_camera > 0) {
                float pos = 0;
                for (auto i = 0; i < show_on_camera - 1; ++i) {
                    pos += g::cfg.valid_cameras[i].get()->w();
                }
                x_pos = pos;
            } else {
                x_pos = 0;
            }
        }

        if (show_on_camera > 0 && rbr::get_game_mode() != rbr::GameMode::MainMenu) {
            const auto rows = get_rows();
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
                move_selection(rows, false);
            }
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
                move_selection(rows, true);
            }

            const auto& row = rows[selected_row];
            if (!row.enabled) {
                return;
            }

            const auto step = ImGui::GetIO().KeyShift ? 10.0 : 1.0;
            if (row.adjust && ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
                row.adjust(-step);
            }
            if (row.adjust && ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
                row.adjust(step);
            }
            if (row.select && ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
                row.select();
            }
        }
    }

    static void draw_menu()
    {
        constexpr auto WIDTH = 600.0f;
        constexpr auto PADDING = 20.0f;
        constexpr auto ROW_HEIGHT = 32.0f;
        constexpr auto SECTION_HEIGHT = 40.0f;
        constexpr auto FOOTER_HEIGHT = 94.0f;
        constexpr auto SMALL_FONT = 15.0f;
        constexpr auto TEXT = IM_COL32(240, 240, 240, 255);
        constexpr auto DIMMED = IM_COL32(150, 150, 155, 255);
        constexpr auto DISABLED = IM_COL32(95, 95, 100, 255);
        constexpr auto CHANGED = IM_COL32(255, 200, 90, 255);
        constexpr auto SELECTED = IM_COL32(178, 43, 43, 255);
        constexpr auto LINE = IM_COL32(255, 255, 255, 35);

        const auto rows = get_rows();

        float height = PADDING + FOOTER_HEIGHT;
        const char* section = "";
        for (const auto& row : rows) {
            height += ROW_HEIGHT + (std::string_view(row.section) != section ? (*row.section ? SECTION_HEIGHT : 12.0f) : 0.0f);
            section = row.section;
        }

        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, { 0.05f, 0.05f, 0.06f, 0.93f });
        ImGui::SetNextWindowPos({ x_pos, 0 });
        ImGui::SetNextWindowSize({ WIDTH, height });
        ImGui::Begin("Window", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoNav);

        auto* list = ImGui::GetWindowDrawList();
        auto* font = ImGui::GetFont();
        const auto font_size = ImGui::GetFontSize();
        const auto text_width = [&](const std::string& text) { return font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, text.c_str()).x; };

        float y = 8.0f;
        section = "";
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& row = rows[i];
            if (std::string_view(row.section) != section) {
                section = row.section;
                if (*section) {
                    list->AddText(font, SMALL_FONT, { x_pos + PADDING, y + 17.0f }, DIMMED, section);
                    y += SECTION_HEIGHT;
                } else {
                    y += 6.0f;
                    list->AddLine({ x_pos + PADDING, y }, { x_pos + WIDTH - PADDING, y }, LINE);
                    y += 6.0f;
                }
            }

            const bool is_selected = i == selected_row;
            if (is_selected) {
                list->AddRectFilled({ x_pos + 8.0f, y }, { x_pos + WIDTH - 8.0f, y + ROW_HEIGHT }, SELECTED, 4.0f);
            }

            const bool is_save = i == rows.size() - 1;
            const auto text_y = y + (ROW_HEIGHT - font_size) / 2.0f;
            const auto label_color = row.enabled ? TEXT : DISABLED;
            const auto value_color = is_save && (save_failed || has_unsaved_changes()) ? CHANGED : label_color;
            list->AddText({ x_pos + PADDING, text_y }, label_color, row.label.c_str());

            // Keep room for the arrows on every row so that the values stay aligned
            const auto value_right = x_pos + WIDTH - PADDING - 16.0f;
            const auto value_left = value_right - text_width(row.value);
            list->AddText({ value_left, text_y }, value_color, row.value.c_str());
            if (is_selected && row.enabled && row.adjust) {
                const auto mid = y + ROW_HEIGHT / 2.0f;
                list->AddTriangleFilled({ value_left - 18.0f, mid }, { value_left - 10.0f, mid - 5.0f }, { value_left - 10.0f, mid + 5.0f }, TEXT);
                list->AddTriangleFilled({ value_right + 18.0f, mid }, { value_right + 10.0f, mid + 5.0f }, { value_right + 10.0f, mid - 5.0f }, TEXT);
            }
            y += ROW_HEIGHT;
        }

        y += 10.0f;
        list->AddLine({ x_pos + PADDING, y }, { x_pos + WIDTH - PADDING, y }, LINE);
        list->AddText(font, SMALL_FONT, { x_pos + PADDING, y + 12.0f }, TEXT, rows[selected_row].help, nullptr, WIDTH - PADDING * 2.0f);
        list->AddText(font, SMALL_FONT, { x_pos + PADDING, y + 56.0f }, DIMMED, "Arrows: select and change     Shift: bigger steps     F6: next screen or close");

        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }

    void draw()
    {
        ImGui_ImplDX9_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        has_frame = true;

        if (show_on_camera > 0) {
            draw_menu();
        }
        ImGui::EndFrame();
    }

    void present(IDirect3DSurface9* surface)
    {
        if (!has_frame)
            return;

        g::d3d_dev->SetRenderTarget(0, surface);
        g::d3d_dev->SetVertexShader(nullptr);
        g::d3d_dev->SetPixelShader(nullptr);
        D3DMATRIX m = d3d_from_m4(glm::identity<M4>());
        g::d3d_dev->BeginScene();
        g::d3d_dev->SetTransform(D3DTS_VIEW, &m);
        g::d3d_dev->SetTransform(D3DTS_WORLD, &m);
        ImGui::Render();
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        g::d3d_dev->EndScene();
        g::d3d_dev->SetRenderTarget(0, nullptr);
        has_frame = false;
    }

    void wndproc(HWND hWindow, UINT uMsg, WPARAM wParam, LPARAM lParam)
    {
        ImGui_ImplWin32_WndProcHandler(hWindow, uMsg, wParam, lParam);
    }
}
