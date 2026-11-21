// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {
class OutputStage;

// Driver presents (plan 18) on the 30 fps pattern: with them on, every frame is presented with VSync off (and the tearing flag
// when the device allows tearing), about 30 a second; off again, with the VSync setting.
void CheckDriverPresents(OutputStage &stage);

} // namespace yavcu
