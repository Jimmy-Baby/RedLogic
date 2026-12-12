#include "Editor/StatusBar.h"

#include "Editor/EditorDraw.h"
#include "Editor/EditorTheme.h"

#include <format>
#include <string>

#include <imgui.h>

namespace RedLogic
{
	void StatusBar::Render(const float height, const std::string_view documentName, const std::string_view moduleName, const bool documentDirty, const std::string_view simulationStatus, const std::size_t warningCount, const std::size_t errorCount, const std::string_view editorStatus, const bool editorStatusIsError)
	{
		ImGui::PushStyleColor(ImGuiCol_ChildBg, EditorTheme::Colors().MenuBar);
		ImGui::BeginChild("StatusBar", ImVec2(0.0f, height), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

		const EditorColors& colors = EditorTheme::Colors();
		const float width = ImGui::GetContentRegionAvail().x;
		const bool simulationFailure = simulationStatus.find("unavailable") != std::string_view::npos || simulationStatus.starts_with("Simulation stopped") || simulationStatus.starts_with("Simulation failed");
		const bool simulationNotice = simulationStatus.find("limit") != std::string_view::npos || simulationStatus.find("Breakpoint") != std::string_view::npos || simulationStatus.find("changed") != std::string_view::npos;
		const ImVec4& statusColor = simulationFailure ? colors.Error : simulationNotice ? colors.Warning : colors.TextPrimary;
		const std::string identity = std::string(documentName) + (documentDirty ? " * / " : " / ") + std::string(moduleName);
		std::string message(editorStatus);

		if (!message.empty() && !simulationStatus.empty())
			message += " | ";

		message += simulationStatus;

		std::string counts;

		if (warningCount > 0)
			counts += std::format("W {}  ", warningCount);

		if (errorCount > 0)
			counts += std::format("E {}  ", errorCount);

		if (!counts.empty())
			counts += "|  ";

		counts += std::format("UI {:.0f}%", EditorTheme::Metrics().UiScale * 100.0F);

		if (ImGui::BeginTable("StatusColumns", 3, ImGuiTableFlags_SizingStretchProp))
		{
			ImGui::TableSetupColumn("Project", ImGuiTableColumnFlags_WidthFixed, width * 0.26F);
			ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Counts", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize(counts.c_str()).x);
			ImGui::TableNextColumn();
			EditorDraw::TruncatedText(identity, ImGui::GetContentRegionAvail().x);
			ImGui::TableNextColumn();

			if (!message.empty())
			{
				ImGui::PushStyleColor(ImGuiCol_Text, editorStatusIsError ? colors.Error : statusColor);
				EditorDraw::TruncatedText(message, ImGui::GetContentRegionAvail().x);
				ImGui::PopStyleColor();
			}

			ImGui::TableNextColumn();
			ImGui::TextColored(errorCount > 0 ? colors.Error : warningCount > 0 ? colors.Warning : colors.TextSecondary, "%s", counts.c_str());
			ImGui::EndTable();
		}

		ImGui::EndChild();
		ImGui::PopStyleColor();
	}
}
