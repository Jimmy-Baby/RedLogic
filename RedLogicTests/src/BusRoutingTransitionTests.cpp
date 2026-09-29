// =============================================
// RedLogic - RedLogicTests
// File: BusRoutingTransitionTests.cpp
// Author: jimbab
// ----------------------------------------------------------------------------

#include "Editor/BusRoutingTransition.h"

#include <cmath>

bool BusRoutingTransitionInterruptionTest()
{
	RedLogic::BusRoutingTransition transition;
	transition.Update(false, 1.0, false);
	transition.Update(true, 2.0, false);
	transition.Update(true, 2.09, false);
	const float expanding = transition.Amount();

	if (!transition.IsActive() || std::fabs(expanding - 0.5F) > 0.001F)
		return false;

	transition.Update(false, 2.09, false);

	if (transition.Amount() != expanding)
		return false;

	transition.Update(false, 2.18, false);

	if (!transition.IsActive() || std::fabs(transition.Amount() - 0.25F) > 0.001F)
		return false;

	transition.Update(false, 3.0, false);

	return !transition.IsActive() && transition.Amount() == 0.0F;
}

bool BusRoutingTransitionSnapTest()
{
	RedLogic::BusRoutingTransition transition;
	transition.Update(true, 1.0, false);

	if (transition.IsActive() || transition.Amount() != 1.0F)
		return false;

	transition.Update(false, 2.0, false);
	transition.Update(false, 2.05, false);

	if (!transition.IsActive())
		return false;

	transition.Update(false, 2.06, true);
	transition.Update(false, 2.07, false);

	if (transition.IsActive() || transition.Amount() != 0.0F)
		return false;

	transition.Update(true, 2.08, false);
	transition.Update(true, 0.0, false);

	return !transition.IsActive() && transition.Amount() == 1.0F;
}
