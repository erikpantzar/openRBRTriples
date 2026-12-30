Unofficial version of [Detegr's openRBRTriples](https://github.com/Detegr/openRBRTriples) 1.0.2 that saves the eye distance (FOV) per car and camera. Please report problems here, not to Detegr or RSF.

**New in per-car.2**
- The FOV in Pacenote's camera editor now works on triples. Changing it changes all screens live, and saving it there saves the eye distance for that car and camera.
- F6 shows the matching camera FOV next to the eye distance.
- Cars with their own eye distance get a matching FOV in their camera settings. The FOV of other cars is left alone until you edit it.

Eye distances saved with per-car.1 are kept.

**Install:** Close the game, rename `Plugins\openRBRTriples.dll` to `openRBRTriples.dll.bak`, then extract the zip into your Richard Burns Rally folder. You need openRBRTriples from RSF already working.

**Use:** On a stage, change the FOV in Pacenote's camera editor and save, or press F6, change "Eye distance (car and camera specific)" and save.

**Go back:** Delete the new DLL and rename the `.bak` file back.

The camera editor FOV had not been tested in the game when this was released. Not checked against the rules for online rallies. Licensed under MPL 2.0, source in branch `camera-fov-eye-distance`.
