// SPDX-License-Identifier: GPL-2.0-or-later
// Anime4K (plan 7, task 7). Until then it reports that it is not part of this build, through the normal failure path.
#include "output/scaling_chain.h"

namespace yavcu {

bool ScalingChain::buildAnime4K(std::string *error)
{
	if (error)
		*error = "Anime4K is not part of this build yet.";
	return false;
}

bool ScalingChain::runAnime4K(const ScalingPass &, const PassIo &, std::string *)
{
	return false;
}

} // namespace yavcu
