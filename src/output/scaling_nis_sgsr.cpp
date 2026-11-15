// SPDX-License-Identifier: GPL-2.0-or-later
// NVIDIA Image Scaling and SGSR (plan 7, task 6). Until then they report that they are not part of this build,
// through the normal failure path.
#include "output/scaling_chain.h"

namespace yavcu {

bool ScalingChain::buildNis(std::string *error)
{
	if (error)
		*error = "NVIDIA Image Scaling is not part of this build yet.";
	return false;
}

bool ScalingChain::buildSgsr(std::string *error)
{
	if (error)
		*error = "SGSR is not part of this build yet.";
	return false;
}

bool ScalingChain::runNis(const ScalingPass &, const PassIo &, float, std::string *)
{
	return false;
}

bool ScalingChain::runSgsr(const ScalingPass &, const PassIo &, float)
{
	return false;
}

} // namespace yavcu
