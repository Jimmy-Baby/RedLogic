#include <algorithm>
#include <cassert>
#include <cstdint>
#include <vector>

#include <imgui.h>
#include <SDL_scancode.h>

#include "NodeEditor.h"
#include <ImNodes.h>

namespace Editor
{
	class NodeBlock
	{
	public:
		NodeBlock(const int32_t InIdentifier)
			: Identifier(InIdentifier)
		{
		}

		[[nodiscard]] auto GetIdentifier() const { return Identifier; }

		float Value = 0.0f;

	private:
		int Identifier = 0;
	};

	struct NodeLink
	{
		int Id = 0;
		int StartAttr = 0;
		int EndAttr = 0;
	};

	ImNodesEditorContext* GEditorContext = nullptr;
	std::vector<NodeBlock> GNodesBlocks;
	std::vector<NodeLink> GNodeLinks;
	int GCurrentId = 0;

	void NodeEditorInitialise()
	{
		GEditorContext = ImNodes::EditorContextCreate();
		ImNodes::PushAttributeFlag(ImNodesAttributeFlags_EnableLinkDetachWithDragClick);

		ImNodesIO& Io = ImNodes::GetIO();
		Io.LinkDetachWithModifierClick.Modifier = &ImGui::GetIO().KeyCtrl;
		Io.MultipleSelectModifier.Modifier = &ImGui::GetIO().KeyCtrl;

		ImNodesStyle& NodesStyle = ImNodes::GetStyle();
		NodesStyle.Flags |= ImNodesStyleFlags_GridLinesPrimary | ImNodesStyleFlags_GridSnapping;
	}

	void NodeEditorRender()
	{
		ImNodes::EditorContextSet(GEditorContext);

		ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
		ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);

		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
		ImGui::Begin("NodeEditor", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoResize);

		ImGui::TextUnformatted("Add a new node using 'A'");

		ImNodes::BeginNodeEditor();

		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImNodes::IsEditorHovered() && ImGui::IsKeyReleased(ImGuiKey_A))
		{
			const int NodeId = ++GCurrentId;
			ImNodes::SetNodeScreenSpacePos(NodeId, ImGui::GetMousePos());
			ImNodes::SnapNodeToGrid(NodeId);
			GNodesBlocks.emplace_back(NodeId);
		}

		for (NodeBlock& Block : GNodesBlocks)
		{
			ImNodes::BeginNode(Block.GetIdentifier());

			ImNodes::BeginNodeTitleBar();
			ImGui::TextUnformatted("TestNode");
			ImNodes::EndNodeTitleBar();

			ImNodes::BeginInputAttribute(Block.GetIdentifier() << 8);
			ImGui::TextUnformatted("Input");
			ImNodes::EndInputAttribute();

			ImNodes::BeginStaticAttribute(Block.GetIdentifier() << 16);
			ImGui::PushItemWidth(120.0f);
			ImGui::DragFloat("Value", &Block.Value, 0.01f);
			ImGui::PopItemWidth();
			ImNodes::EndStaticAttribute();

			ImNodes::BeginOutputAttribute(Block.GetIdentifier() << 24);
			const float TextWidth = ImGui::CalcTextSize("Output").x;
			ImGui::Indent(120.f + ImGui::CalcTextSize("Value").x - TextWidth);
			ImGui::TextUnformatted("Output");
			ImNodes::EndOutputAttribute();

			ImNodes::EndNode();
		}

		for (const NodeLink& Link : GNodeLinks)
		{
			ImNodes::Link(Link.Id, Link.StartAttr, Link.EndAttr);
		}

		ImNodes::EndNodeEditor();

		{
			NodeLink Link;

			if (ImNodes::IsLinkCreated(&Link.StartAttr, &Link.EndAttr))
			{
				Link.Id = ++GCurrentId;
				GNodeLinks.push_back(Link);
			}
		}

		{
			int LinkId;

			if (ImNodes::IsLinkDestroyed(&LinkId))
			{
				const auto Iterator = std::find_if(GNodeLinks.begin(), GNodeLinks.end(), [LinkId](const NodeLink& Link) -> bool
				{
					return Link.Id == LinkId;
				});

				assert(Iterator != GNodeLinks.end());

				GNodeLinks.erase(Iterator);
			}
		}

		ImGui::End();
		ImGui::PopStyleVar();
	}

	void NodeEditorShutdown()
	{
		ImNodes::PopAttributeFlag();
		ImNodes::EditorContextFree(GEditorContext);
	}
}
