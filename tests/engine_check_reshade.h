// SPDX-License-Identifier: GPL-2.0-or-later
// The engine check's ReShade sections (plan 24): the effect runtime on the check's own Direct3D 11 device.
#pragma once
#include <string>

// "reshade runtime (plan 24)": the program's test effects run on a device of the check's own, in <temp>\yavcu-engine-check-reshade
// (removed at its end).
void CheckReshadeRuntime(const std::string &temp);
// Copies YAVCU_RESHADE_TESTS (the program's own test shaders) with its subfolders into <to>\Shaders; true when every file was
// copied.
bool CopyTestShaders(const std::string &to);
// Writes <folder>\Textures\yavcu_check_tint.png: 4 by 4 pixels of R 0, G 128, B 255, A 255 (a texture of the program's own,
// written at run time).
bool WriteTintTexture(const std::string &folder);
