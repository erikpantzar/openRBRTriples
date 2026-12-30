openRBRTriples with per-car eye distance (unofficial)
=====================================================

This is an unofficial modified version of openRBRTriples 1.0.2 by Detegr
(Antti Keranen). It is not made or supported by Detegr or Rallysimfans.
Please report problems with this version here, not to them:
https://github.com/erikpantzar/openRBRTriples

What is different
  The eye distance, which sets the field of view, can be saved separately for
  each car and camera. Cars without their own value use the default.
  The FOV in Pacenote's camera editor and the F6 menu are kept in sync, and
  both change all screens.

Before you install
  You need a working openRBRTriples from the Rallysimfans (RSF) installer.
  This version has been tested on one PC only.
  It has not been checked against the rules for online rallies.

Install
  1. Close Richard Burns Rally and the RSF launcher.
  2. In the game's Plugins folder, rename openRBRtriples.dll to
     openRBRtriples.dll.bak. This is your way back to the original.
  3. Extract this zip into the Richard Burns Rally folder, so that the new
     openRBRtriples.dll lands in Plugins.
  4. Start the game. Your existing settings are kept.

Use
  1. Drive a stage in the car, with the camera you want to set.
  2. Press F6. Change "Eye distance" or "Camera FoV", they are two ways to set
     the same thing. Hold Shift for bigger steps.
  3. Choose Save. Press Enter on the row to go back to the default instead.

  Or change the FOV in Pacenote's camera editor and save there. The F6 menu
  shows the same number.

  If your version of Pacenote is not the one from RSF (March 2025), the F6 menu
  follows the camera editor, but the camera editor does not follow the F6 menu.

  When a car has its own eye distance, the FOV in its camera settings is
  changed to match it. The saved FOV of other cars is not changed.

Go back to the original
  1. Close the game and delete Plugins\openRBRtriples.dll.
  2. Rename openRBRtriples.dll.bak back to openRBRtriples.dll.
  If the backup is gone, reinstall the plugin with the RSF installer.
  The saved per-car values stay in Cars\<car>\<car>_personal.ini as
  openRBRTriples_eyeDistance.

  An RSF update may put the original plugin back. If the per-car row is
  missing from the F6 menu, install this version again.

License and source code
  Mozilla Public License 2.0, see LICENSE.txt. The source code of this exact
  build is at:
  https://github.com/erikpantzar/openRBRTriples/tree/@SHA@
  Licenses of the libraries inside the plugin: THIRD-PARTY-LICENSES.txt.
  DXVK is not included. The one you already have stays in place.
