// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {
class Engine;
class OutputStage;
namespace selftest {
// The preview (plan 13) on the 30 fps test pattern: a second output stage on the preview source, in a window of its own,
// presents every frame as the main stage does; opening and closing it costs the main stage no frame.
void CheckPreviewStage(Engine &engine, OutputStage &main_stage);
} // namespace selftest
} // namespace yavcu
