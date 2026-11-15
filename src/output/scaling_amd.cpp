// SPDX-License-Identifier: GPL-2.0-or-later
// Bilinear + CAS and AMD FSR 1 (plan 7, task 5). Until then they report that they are not part of this build,
// through the normal failure path.
#include "output/scaling_chain.h"

namespace yavcu {

bool ScalingChain::buildCas(std::string *error)
{
	if (error)
		*error = "Bilinear + CAS is not part of this build yet.";
	return false;
}

bool ScalingChain::buildFsr(std::string *error)
{
	if (error)
		*error = "AMD FSR 1 is not part of this build yet.";
	return false;
}

bool ScalingChain::runCas(const ScalingPass &, const PassIo &, float)
{
	return false;
}

bool ScalingChain::runFsrEasu(const ScalingPass &, const PassIo &)
{
	return false;
}

bool ScalingChain::runFsrRcas(const ScalingPass &, const PassIo &, float)
{
	return false;
}

} // namespace yavcu
