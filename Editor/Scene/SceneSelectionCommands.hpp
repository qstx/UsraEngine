#pragma once

#include <Workspace/EditorSelectionContext.hpp>
#include <Serialization/ComponentRegistry.hpp>
#include <Math/Mat4.hpp>

namespace Ursa
{
class PrefabAsset;
}

namespace Ursa::Editor
{
class EditorDocuments;

struct SceneClipboard
{
	std::shared_ptr<Ursa::PrefabAsset> snapshot;
	ResourceId primary;
	Vector<Mat4> worldTransforms;
};

struct SceneSelectionCommands
{
	SceneClipboard& clipboard;
	EditorSelectionContext& selectionContext;
	EditorDocuments* documents;
	ComponentRegistry* components;
	bool playing;
	bool CanCopy() const;
	bool CanPaste() const;
	bool CanPasteAsChild() const;
	Result<void> Copy();
	Result<void> Cut();
	Result<void> Paste(bool asChild);
};
} // namespace Ursa::Editor
