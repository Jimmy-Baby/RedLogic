#include "Editor/DiagnosticsPanel.h"

#include "Editor/EditorTheme.h"
#include "RedLogicCore/Simulator.h"

#include <algorithm>

#include <imgui.h>

namespace RedLogic
{
    namespace
    {
        void RenderAffectedObjects(const SimulationDiagnostic& diagnostic)
        {
            if (!diagnostic.AffectedNodes.empty())
            {
                ImGui::TextDisabled("Nodes");
                ImGui::SameLine();

                for (std::size_t index = 0; index < diagnostic.AffectedNodes.size(); ++index)
                {
                    if (index != 0)
                    {
                        ImGui::SameLine(0.0F, 0.0F);
                        ImGui::TextUnformatted(", ");
                        ImGui::SameLine(0.0F, 0.0F);
                    }

                    ImGui::Text("%llu", static_cast<unsigned long long>(
                        diagnostic.AffectedNodes[index].Value()));
                }
            }

            if (!diagnostic.AffectedConnections.empty())
            {
                ImGui::TextDisabled("Connections");
                ImGui::SameLine();

                for (std::size_t index = 0; index < diagnostic.AffectedConnections.size(); ++index)
                {
                    if (index != 0)
                    {
                        ImGui::SameLine(0.0F, 0.0F);
                        ImGui::TextUnformatted(", ");
                        ImGui::SameLine(0.0F, 0.0F);
                    }

                    ImGui::Text("%llu", static_cast<unsigned long long>(
                        diagnostic.AffectedConnections[index].Value()));
                }
            }
        }
    }

    void DiagnosticsPanel::Render(const ImVec2& size, const SimulationDiagnostics& diagnostics,
        const std::span<const EditorDiagnostic> editorDiagnostics, const Simulator* const simulator)
    {
        const EditorColors& colors = EditorTheme::Colors();
        const std::size_t editorWarningCount = static_cast<std::size_t>(std::ranges::count_if(
            editorDiagnostics, [](const EditorDiagnostic& diagnostic)
            {
                return diagnostic.Severity == EDiagnosticSeverity::Warning;
            }));
        const std::size_t editorErrorCount = editorDiagnostics.size() - editorWarningCount;
        const std::size_t warningCount = diagnostics.WarningCount() + editorWarningCount;
        const std::size_t errorCount = diagnostics.ErrorCount() + editorErrorCount;
        ImGui::BeginChild("DiagnosticsPanel", size, true);
        ImGui::TextUnformatted("DIAGNOSTICS");
        ImGui::SameLine();
        ImGui::TextColored(colors.Warning, "%zu warning%s", warningCount,
            warningCount == 1 ? "" : "s");
        ImGui::SameLine();
        ImGui::TextColored(colors.Error, "%zu error%s", errorCount,
            errorCount == 1 ? "" : "s");

        if (simulator != nullptr)
        {
            const SimulationMetrics metrics = simulator->Metrics();
            ImGui::SameLine();
            ImGui::TextDisabled("| Tick %llu | Processed events %zu | Queued %zu | Last changed node ",
                static_cast<unsigned long long>(metrics.Tick.Value()), metrics.ProcessedEventCount,
                metrics.QueuedEventCount);
            ImGui::SameLine(0.0F, 0.0F);

            if (metrics.LastChangedNode.has_value())
            {
                ImGui::Text("%llu", static_cast<unsigned long long>(metrics.LastChangedNode->Value()));
            }
            else
            {
                ImGui::TextDisabled("none");
            }
        }

        ImGui::Separator();

        if (diagnostics.Empty() && editorDiagnostics.empty())
        {
            ImGui::TextDisabled("No diagnostics.");
            ImGui::EndChild();

            return;
        }

        for (std::size_t index = 0; index < editorDiagnostics.size(); ++index)
        {
            const EditorDiagnostic& diagnostic = editorDiagnostics[index];
            const ImVec4& color = diagnostic.Severity == EDiagnosticSeverity::Error
                ? colors.Error : colors.Warning;
            ImGui::PushID(static_cast<int>(index));
            ImGui::TextColored(color, "%s", diagnostic.Summary.c_str());
            ImGui::PushTextWrapPos(0.0F);
            ImGui::TextWrapped("%s", diagnostic.Explanation.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopID();
            ImGui::Separator();
        }

        for (std::size_t index = 0; index < diagnostics.Items().size(); ++index)
        {
            const SimulationDiagnostic& diagnostic = diagnostics.Items()[index];
            const ImVec4& color = diagnostic.Severity == EDiagnosticSeverity::Error
                ? colors.Error : colors.Warning;
            ImGui::PushID(static_cast<int>(index));
            ImGui::TextColored(color, "%s", diagnostic.Summary.c_str());

            if (diagnostic.Tick.has_value())
            {
                ImGui::SameLine();
                ImGui::TextDisabled("at tick %llu", static_cast<unsigned long long>(
                    diagnostic.Tick->Value()));
            }

            ImGui::PushTextWrapPos(0.0F);
            ImGui::TextWrapped("%s", diagnostic.Explanation.c_str());
            ImGui::PopTextWrapPos();
            RenderAffectedObjects(diagnostic);
            ImGui::PopID();

            if (index + 1 < diagnostics.Items().size())
            {
                ImGui::Separator();
            }
        }

        ImGui::EndChild();
    }
}
