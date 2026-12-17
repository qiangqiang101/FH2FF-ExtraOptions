// FF Extra Options' features, in the order they start.
#pragma once
#include "common.h"

namespace ffeo {

extern const Feature kSkipIntro;       // skip_intro.cpp: first, it has to be in within a second
extern const Feature kGaragePhotoFlow; // garage_photo.cpp: ui_screens.xml's parse, before the game reads it
extern const Feature kMinimapCamera;   // minimap_camera.cpp
extern const Feature kCameraFov;       // camera_fov.cpp
extern const Feature kPresentation;    // presentation.cpp: skill counter shake, speed zone vignette, vignette
extern const Feature kSunShadows;      // sun_shadows.cpp
extern const Feature kDriftCamera;     // drift_camera.cpp
extern const Feature kPhotoSamples;    // photo_samples.cpp
extern const Feature kDriverModel;     // driver_model.cpp
extern const Feature kUnlocks;         // unlocks.cpp: VIP, privileges
extern const Feature kPhotoMode;       // photo_mode.cpp: unrestricted camera, hide the driver
extern const Feature kDisplayUnits;    // display_units.cpp
extern const Feature kAudioVolume;     // audio_volume.cpp
extern const Feature kNitrous;         // nitrous.cpp
extern const Feature kReturnGarage;    // return_garage.cpp
extern const Feature kGaragePhoto;     // garage_photo.cpp: after photo_mode.cpp, which checks the Photo Mode slots both hook

inline const Feature* const kFeatures[] = {&kSkipIntro, &kGaragePhotoFlow, &kMinimapCamera, &kCameraFov, &kPresentation, &kSunShadows, &kDriftCamera, &kPhotoSamples, &kDriverModel, &kUnlocks, &kPhotoMode, &kDisplayUnits, &kAudioVolume, &kReturnGarage, &kNitrous, &kGaragePhoto};

} // namespace ffeo
