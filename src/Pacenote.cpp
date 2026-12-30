#include "Pacenote.hpp"
#include "Util.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstring>
#include <string_view>

#include <windows.h>

namespace pacenote {
    // PaceNote.dll shipped with RSF, built 2025-03-05. The addresses are relative to the module.
    static constexpr DWORD SUPPORTED_TIMESTAMP = 0x67c81e72;
    static constexpr DWORD SUPPORTED_IMAGE_SIZE = 0x2d9000;
    static constexpr uintptr_t CAMERA_MANAGER_INIT_RVA = 0x2b389c;
    static constexpr uintptr_t CAMERA_MANAGER_RVA = 0x2b38a0;
    static constexpr uintptr_t ACTIVATE_CAMERA_RVA = 0x15d20;
    static constexpr uint8_t ACTIVATE_CAMERA_CODE[] = { 0x53, 0x8b, 0xdc, 0x83, 0xec, 0x08, 0x83, 0xe4, 0xf8, 0x83, 0xc4, 0x04, 0x55, 0x8b, 0x6b, 0x04 };

    // std::string of the 32-bit Microsoft STL
    struct String {
        union {
            char buffer[16];
            const char* ptr;
        };
        uint32_t size;
        uint32_t capacity;

        std::string_view view() const { return { capacity > 15 ? ptr : buffer, size }; }
    };

    struct CameraConfig {
        uint8_t show_exterior;
        String ini_file;
        String section;
        float fov;
    };
    static_assert(offsetof(CameraConfig, section) == 0x1c);
    static_assert(offsetof(CameraConfig, fov) == 0x34);

    struct CameraManager {
        uint8_t unused[0x54];
        CameraConfig* active;
        void* active_ref_count;
        uint8_t is_activating;
        uint32_t camera_id;
    };
    static_assert(offsetof(CameraManager, camera_id) == 0x60);

    static uintptr_t get_supported_module()
    {
        static uintptr_t module;
        static bool checked;

        if (checked) {
            return module;
        }

        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleA("PaceNote.dll"));
        if (!base) {
            return 0;
        }

        checked = true;
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
        if (nt->FileHeader.TimeDateStamp == SUPPORTED_TIMESTAMP && nt->OptionalHeader.SizeOfImage == SUPPORTED_IMAGE_SIZE
            && std::memcmp(reinterpret_cast<const void*>(base + ACTIVATE_CAMERA_RVA), ACTIVATE_CAMERA_CODE, sizeof(ACTIVATE_CAMERA_CODE)) == 0) {
            module = base;
        } else {
            dbg("Unknown version of Pacenote, its camera editor will not follow the eye distance");
        }
        return module;
    }

    static CameraManager* get_camera_manager(uint32_t camera_id)
    {
        const auto module = get_supported_module();
        if (!module) {
            return nullptr;
        }

        // 0 before the manager is created, -1 while it is being created
        const auto init = *reinterpret_cast<const int32_t*>(module + CAMERA_MANAGER_INIT_RVA);
        if (init == 0 || init == -1) {
            return nullptr;
        }

        auto* manager = reinterpret_cast<CameraManager*>(module + CAMERA_MANAGER_RVA);
        if (!manager->active || manager->is_activating || manager->camera_id != camera_id) {
            return nullptr;
        }
        return manager;
    }

    static std::string_view builtin_section(uint32_t camera_id)
    {
        switch (camera_id) {
            case 3: return "Cam_bonnet";
            case 4: return "Cam_bonnet2";
            case 5: return "Cam_internal";
            default: return {};
        }
    }

    bool is_custom_camera_active(uint32_t camera_id)
    {
        const auto* manager = get_camera_manager(camera_id);
        if (!manager) {
            return false;
        }

        return !std::ranges::equal(manager->active->section.view(), builtin_section(camera_id), [](unsigned char a, unsigned char b) {
            return std::tolower(a) == std::tolower(b);
        });
    }

    bool set_camera_fov(uint32_t camera_id, float fov_rad)
    {
        auto* manager = get_camera_manager(camera_id);
        if (!manager || is_custom_camera_active(camera_id)) {
            return false;
        }

        // Activating the camera again writes it into the game and refreshes the camera editor
        using ActivateCameraFn = void(__thiscall*)(CameraManager* self, uint32_t camera_id, const String* section);
        manager->active->fov = fov_rad;
        reinterpret_cast<ActivateCameraFn>(get_supported_module() + ACTIVATE_CAMERA_RVA)(manager, camera_id, &manager->active->section);
        return true;
    }
}
