#include <Scene/SceneSelectionCommands.hpp>
#include <Assets/SceneDraft.hpp>
#include <Inspector/SceneInspectorObjectOperations.hpp>
#include <Serialization/PrefabAsset.hpp>
#include <Workspace/EditorDocuments.hpp>
#include <algorithm>

namespace Ursa::Editor
{
bool SceneSelectionCommands::CanCopy() const
{
	const EditorDocument* current = documents ? documents->Current() : nullptr;
	return !playing && current && current->Kind() == ResourceKind::Scene && !selectionContext.entries.empty() &&
	       selectionContext.activeDocumentId == current->Id() &&
	       std::all_of(selectionContext.entries.begin(), selectionContext.entries.end(),
	                   [current](const EditorSelectionEntry& entry)
	                   {
		                   return entry.kind == EditorSelectionKind::GameObject && entry.documentId == current->Id() &&
		                          !entry.playSession && !entry.IsMissing();
	                   });
}

bool SceneSelectionCommands::CanPaste() const
{
	const EditorDocument* current = documents ? documents->Current() : nullptr;
	if (playing || !current || current->Kind() != ResourceKind::Scene || !clipboard.snapshot)
	{
		return false;
	}
	return selectionContext.entries.empty() ||
	       (selectionContext.activeDocumentId == current->Id() &&
	        std::all_of(selectionContext.entries.begin(), selectionContext.entries.end(),
	                    [current](const EditorSelectionEntry& entry)
	                    {
		                    return entry.kind == EditorSelectionKind::GameObject && entry.documentId == current->Id() &&
		                           !entry.playSession && !entry.IsMissing();
	                    }));
}

bool SceneSelectionCommands::CanPasteAsChild() const
{
	const auto* parent = selectionContext.PrimaryEntry();
	const EditorDocument* current = documents ? documents->Current() : nullptr;
	return CanPaste() && current && selectionContext.entries.size() == 1 && parent &&
	       parent->kind == EditorSelectionKind::GameObject && parent->documentId == current->Id() &&
	       !parent->playSession && !parent->IsMissing();
}

Result<void> SceneSelectionCommands::Copy()
{
	if (!CanCopy() || !components || !documents)
	{
		return Result<void>::Failure("Copy requires selected GameObjects in an editable Scene");
	}
	EditorDocument* current = documents->Current();
	auto draft = current ? current->Payload<SceneDraft>() : nullptr;
	if (!draft)
	{
		return Result<void>::Failure("The active Scene draft is unavailable");
	}
	Vector<ResourceId> copiedIds;
	copiedIds.reserve(selectionContext.entries.size());
	for (const EditorSelectionEntry& entry : selectionContext.entries)
	{
		copiedIds.push_back(entry.objectId);
	}
	const auto* primary = selectionContext.PrimaryEntry();
	Vector<Mat4> copiedWorldTransforms;
	auto snapshot = CaptureGameObjectSelection(draft->GetScene(), copiedIds, primary ? primary->objectId : ResourceId{},
	                                           *components, *documents, *draft, &copiedWorldTransforms);
	if (!snapshot)
	{
		return Result<void>::Failure(snapshot.error);
	}
	clipboard.snapshot = std::move(snapshot.value);
	clipboard.worldTransforms = std::move(copiedWorldTransforms);
	clipboard.primary = primary ? primary->objectId : ResourceId{};
	return {};
}

Result<void> SceneSelectionCommands::Cut()
{
	if (!CanCopy() || !components || !documents)
	{
		return Result<void>::Failure("Cut requires selected GameObjects in an editable Scene");
	}
	auto copied = Copy();
	if (!copied)
	{
		return copied;
	}
	EditorDocument* current = documents->Current();
	auto draft = current ? current->Payload<SceneDraft>() : nullptr;
	if (!draft)
	{
		return Result<void>::Failure("The active Scene draft is unavailable");
	}
	Vector<ResourceId> ids;
	ids.reserve(selectionContext.entries.size());
	for (const EditorSelectionEntry& entry : selectionContext.entries)
	{
		ids.push_back(entry.objectId);
	}
	auto deleted = DeleteGameObjectSelection(draft->GetScene(), ids, *components, *draft, &selectionContext);
	if (deleted)
	{
		current->MarkDirty();
	}
	return deleted;
}

Result<void> SceneSelectionCommands::Paste(bool asChild)
{
	if (!(asChild ? CanPasteAsChild() : CanPaste()) || !components || !documents)
	{
		return Result<void>::Failure(asChild ? "Paste as Child requires one selected GameObject in the current Scene"
		                                     : "Paste requires a copied GameObject selection");
	}
	EditorDocument* current = documents->Current();
	auto draft = current ? current->Payload<SceneDraft>() : nullptr;
	if (!draft)
	{
		return Result<void>::Failure("The active Scene cannot accept the copied GameObjects");
	}
	ResourceId parentOverride;
	if (asChild)
	{
		parentOverride = selectionContext.PrimaryEntry()->objectId;
	}
	auto pasted = DuplicateGameObjectSelection(draft->GetScene(), {}, clipboard.primary, *components, *documents,
	                                           *draft, &selectionContext, parentOverride, clipboard.snapshot.get(),
	                                           &clipboard.worldTransforms);
	if (pasted)
	{
		current->MarkDirty();
	}
	return pasted;
}
} // namespace Ursa::Editor
