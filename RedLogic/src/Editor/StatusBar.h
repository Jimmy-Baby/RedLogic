// =============================================
// RedLogic - RedLogic
// File: StatusBar.h
// Author: jimbab
// ----------------------------------------------------------------------------

#pragma once

#include <cstddef>
#include <string_view>

namespace RedLogic
{
class StatusBar final
{
  public:
	static void Render(float height, std::string_view documentName, std::string_view moduleName, bool documentDirty, std::string_view simulationStatus, std::size_t warningCount,
	                   std::size_t errorCount, std::string_view editorStatus, bool editorStatusIsError);
};
}
