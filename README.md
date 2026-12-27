# Hitbox Multipliers

Experimental Windows source project targeting Geometry Dash 2.2091 and Geode 6.2.0.

## Controls

Open the menu with F6. Change the Open hitbox menu keybind in Geode's mod settings. The three fields accept values from 0.10 to 5.00 and save valid edits. A value of 1.00 leaves the corresponding rectangle unchanged.

Player applies to the active player in the collision-check scope. Solid covers solid, slope and breakable object types. Hazard covers hazard and animated hazard types.

## Build

Use the Geode v6.2.0 SDK and its supported Windows C++ toolchain. Set GEODE_SDK to the SDK directory, then run:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

Use a Geode-compatible CMake generator and compiler if your installation requires them. The project includes a GitHub Actions Windows build workflow. Its artifact contains the packaged mod when the build succeeds. Install the resulting .geode file into the game's geode/mods directory with the game closed.

## Status and limitations

This source has not been compiled or tested in Geometry Dash. It hooks rectangle retrieval during collision checks. Rotated objects, oriented boxes, circles, slopes and cached spatial sections can use additional collision paths, so their scaling may be incomplete. Visual hitbox overlays may also remain unchanged. Test with other gameplay mods disabled first.

A universal Force Safe Mode Off option is not implemented. Geode's startup safe mode can prevent this mod from loading at all, and other mods may implement independent safe modes. There is no universal switch exposed by the SDK. Turning off game or mod progress protection can affect saved progress, so keep a backup when testing gameplay modifications.

Source project. No tested binary release is available yet.

