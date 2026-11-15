// SPDX-License-Identifier: GPL-2.0-or-later
// xBR (plan 7, task 8). Until then it reports that it is not part of this build, through the normal failure path.
#include "output/scaling_chain.h"

namespace yavcu {

bool ScalingChain::buildXbr(std::string *error)
{
	if (error)
		*error = "xBR is not part of this build yet.";
	return false;
}

bool ScalingChain::runXbr(const ScalingPass &, const PassIo &)
{
	return false;
}

} // namespace yavcu
