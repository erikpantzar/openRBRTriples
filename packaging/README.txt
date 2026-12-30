openRBRTriples with per-car eye distance (unofficial)
=====================================================

This is an unofficial modified version of openRBRTriples 1.0.2 by Detegr
(Antti Keranen). It is not made or supported by Detegr or Rallysimfans.
Please report problems with this version here, not to them:
https://github.com/erikpantzar/openRBRTriples

What is different
  The eye distance, which sets the field of view, can be saved separately for
  each car and camera. Cars without their own value use the default.
  The FOV in Pacenote's camera editor also works: changing it changes the eye
  distance on all screens.

Before you install
  You need a working openRBRTriples from the Rallysimfans (RSF) installer.
  Version per-car.1 has been tested on one PC. The camera editor FOV in this
  version is new, and had not been tested in the game when it was released.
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
  2. Press F6 and choose "Eye distance (car and camera specific)".
  3. Press left or right to change it. A shorter distance gives a wider view.
  4. Choose "Save current settings". Press Enter on the eye distance row
     to go back to the default, then save again.

  Or change the FOV of the bumper, bonnet or internal camera in Pacenote's
  camera editor. Save there to keep it.

  When a car has its own eye distance, the FOV in its camera settings is
  changed to match it. The FOV of other cars is not changed until you edit it.
  The first time you edit the FOV of a car, the picture may jump to the FOV
  shown in the editor.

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
