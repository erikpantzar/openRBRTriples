#pragma once

#include <cstdint>

// Two-way link to the camera editor of the Pacenote plugin.
//
// Pacenote keeps its own copy of the camera settings, so a FoV changed elsewhere does not show up in its editor, and is
// lost when anything else is edited there. There is no public API for this, so it is only done for a known build.
namespace pacenote {
    // True if a user defined camera (Plugins\Pacenote\Cameras.ini) replaces the camera of the car
    bool is_custom_camera_active(uint32_t camera_id);

    // Sets the FoV of the active camera in Pacenote, in the game and in the camera editor. Returns false if Pacenote is
    // not a supported version, or not ready.
    bool set_camera_fov(uint32_t camera_id, float fov_rad);
}
