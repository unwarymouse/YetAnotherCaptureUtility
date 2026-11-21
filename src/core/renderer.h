// SPDX-License-Identifier: GPL-2.0-or-later
// Video > Renderer (plan 16): the graphics interface that presents the picture, its yavcu.ini value and its name, and the texts
// of a fallback from Direct3D 12 to Direct3D 11.
#pragma once
#include <string>

namespace yavcu {

enum class Renderer { D3D11, D3D12 };

// Checks only: where Direct3D 12 is made to fail (OutputStage::failRendererForCheck): building its device, or opening the
// capture's frames on it.
enum class RendererFailPoint { None, Device, Frames };

// "d3d11", "d3d12": the value of [video] renderer.
const char *RendererIniValue(Renderer renderer);
// The ini value back; false, with *renderer unchanged, for any other text (exact, lower case).
bool ParseRenderer(const std::string &text, Renderer *renderer);
// "Direct3D 11", "Direct3D 12": the Renderer status field, the status message and the reports.
const char *RendererName(Renderer renderer);
// The box shown once per run after a fallback from Direct3D 12, with the reason the output gave.
std::string RendererFallbackNoticeText(const std::string &reason);
const char *RendererFallbackNoticeTitle();

} // namespace yavcu
