#include <Scene/EditorHierarchyDragDrop.hpp>
#include <Workspace/EditorDragSession.hpp>
#include <Core/StringInterop.hpp>
#include <algorithm>
#include <cmath>
#include <exception>
#include <optional>

namespace Ursa::Editor
{
namespace
{
float VectorLength3(float x, float y, float z)
{
	return std::sqrt(x * x + y * y + z * z);
}

Quat HierarchyRotationFromMatrix(const Mat4& matrix)
{
	const float trace = matrix.At(0, 0) + matrix.At(1, 1) + matrix.At(2, 2);
	if (trace > 0.0f)
	{
		const float s = std::sqrt(trace + 1.0f) * 2.0f;
		return {(matrix.At(2, 1) - matrix.At(1, 2)) / s, (matrix.At(0, 2) - matrix.At(2, 0)) / s,
		        (matrix.At(1, 0) - matrix.At(0, 1)) / s, s / 4.0f};
	}
	if (matrix.At(0, 0) > matrix.At(1, 1) && matrix.At(0, 0) > matrix.At(2, 2))
	{
		const float s = std::sqrt(1.0f + matrix.At(0, 0) - matrix.At(1, 1) - matrix.At(2, 2)) * 2.0f;
		return {s / 4.0f, (matrix.At(0, 1) + matrix.At(1, 0)) / s, (matrix.At(0, 2) + matrix.At(2, 0)) / s,
		        (matrix.At(2, 1) - matrix.At(1, 2)) / s};
	}
	if (matrix.At(1, 1) > matrix.At(2, 2))
	{
		const float s = std::sqrt(1.0f + matrix.At(1, 1) - matrix.At(0, 0) - matrix.At(2, 2)) * 2.0f;
		return {(matrix.At(0, 1) + matrix.At(1, 0)) / s, s / 4.0f, (matrix.At(1, 2) + matrix.At(2, 1)) / s,
		        (matrix.At(0, 2) - matrix.At(2, 0)) / s};
	}
	const float s = std::sqrt(1.0f + matrix.At(2, 2) - matrix.At(0, 0) - matrix.At(1, 1)) * 2.0f;
	return {(matrix.At(0, 2) + matrix.At(2, 0)) / s, (matrix.At(1, 2) + matrix.At(2, 1)) / s, s / 4.0f,
	        (matrix.At(1, 0) - matrix.At(0, 1)) / s};
}

Result<LocalTransform> DecomposeHierarchyLocal(const Mat4& matrix)
{
	for (const float value : matrix.values)
	{
		if (!std::isfinite(value))
		{
			return Result<LocalTransform>::Failure("The destination transform is singular or non-finite");
		}
	}
	if (std::abs(matrix.At(3, 0)) > 0.0001f || std::abs(matrix.At(3, 1)) > 0.0001f ||
	    std::abs(matrix.At(3, 2)) > 0.0001f || std::abs(matrix.At(3, 3) - 1.0f) > 0.0001f)
	{
		return Result<LocalTransform>::Failure("The destination transform is not affine");
	}
	LocalTransform local;
	local.position = {matrix.At(0, 3), matrix.At(1, 3), matrix.At(2, 3)};
	const float scales[3] = {VectorLength3(matrix.At(0, 0), matrix.At(1, 0), matrix.At(2, 0)),
	                         VectorLength3(matrix.At(0, 1), matrix.At(1, 1), matrix.At(2, 1)),
	                         VectorLength3(matrix.At(0, 2), matrix.At(1, 2), matrix.At(2, 2))};
	for (const float scale : scales)
	{
		if (!std::isfinite(scale) || scale <= 0.00001f)
		{
			return Result<LocalTransform>::Failure("The destination transform has a singular scale");
		}
	}
	local.scale = {scales[0], scales[1], scales[2]};
	Mat4 rotation = Mat4::Identity();
	for (int column = 0; column < 3; ++column)
	{
		for (int row = 0; row < 3; ++row)
		{
			rotation.At(row, column) = matrix.At(row, column) / scales[column];
		}
	}
	for (int a = 0; a < 3; ++a)
	{
		for (int b = a + 1; b < 3; ++b)
		{
			float dot = 0.0f;
			for (int row = 0; row < 3; ++row)
			{
				dot += rotation.At(row, a) * rotation.At(row, b);
			}
			if (std::abs(dot) > 0.001f)
			{
				return Result<LocalTransform>::Failure("The destination transform would introduce shear");
			}
		}
	}
	const float determinant =
	    rotation.At(0, 0) * (rotation.At(1, 1) * rotation.At(2, 2) - rotation.At(1, 2) * rotation.At(2, 1)) -
	    rotation.At(0, 1) * (rotation.At(1, 0) * rotation.At(2, 2) - rotation.At(1, 2) * rotation.At(2, 0)) +
	    rotation.At(0, 2) * (rotation.At(1, 0) * rotation.At(2, 1) - rotation.At(1, 1) * rotation.At(2, 0));
	if (determinant < 0.999f || determinant > 1.001f)
	{
		return Result<LocalTransform>::Failure("The destination transform contains a reflection");
	}
	local.rotation = HierarchyRotationFromMatrix(rotation);
	const Mat4 rebuilt = local.Matrix();
	for (Size index = 0; index < matrix.values.size(); ++index)
	{
		if (std::abs(rebuilt.values[index] - matrix.values[index]) >
		    0.001f * std::max(1.0f, std::abs(matrix.values[index])))
		{
			return Result<LocalTransform>::Failure("The destination transform cannot be represented as local TRS");
		}
	}
	return Result<LocalTransform>::Success(local);
}
} // namespace

HierarchyDropZone ClassifyHierarchyDropZone(float rowY, float rowTop, float rowBottom)
{
	if (rowBottom <= rowTop)
	{
		return HierarchyDropZone::Into;
	}
	constexpr float halfDropBetweenHeight = 4.f;
	if (rowY >= rowBottom - halfDropBetweenHeight)
	{
		return HierarchyDropZone::Below;
	}
	if (rowY <= rowTop + halfDropBetweenHeight)
	{
		return HierarchyDropZone::Above;
	}
	return HierarchyDropZone::Into;
}

Result<Vector<EditorSelectionEntry>>
NormalizeHierarchyDragSources(const EditorDragSession& session, ResourceId documentId, bool playSession,
                              const std::function<ResourceId(ResourceId)>& parentOf)
{
	if (!documentId || session.sources.empty() || !parentOf)
	{
		return Result<Vector<EditorSelectionEntry>>::Failure("Hierarchy drag source is empty or has no document");
	}
	Vector<EditorSelectionEntry> sources;
	for (const auto& source : session.sources)
	{
		const auto& entry = source.identity;
		if (source.componentId || entry.kind != EditorSelectionKind::GameObject || entry.IsMissing() ||
		    entry.documentId != documentId || entry.playSession != playSession || !entry.objectId)
		{
			return Result<Vector<EditorSelectionEntry>>::Failure(
			    "Hierarchy drag sources must be GameObjects from this document");
		}
		if (std::none_of(sources.begin(), sources.end(), [&](const auto& item) { return item.SameIdentity(entry); }))
		{
			sources.push_back(entry);
		}
	}
	Vector<EditorSelectionEntry> normalized;
	for (const auto& candidate : sources)
	{
		bool hasSelectedAncestor = false;
		ResourceId ancestor = parentOf(candidate.objectId);
		Size depth = 0;
		while (ancestor && depth++ <= sources.size() + 1024)
		{
			if (std::any_of(sources.begin(), sources.end(),
			                [&](const auto& source) { return source.objectId == ancestor; }))
			{
				hasSelectedAncestor = true;
				break;
			}
			const ResourceId parent = parentOf(ancestor);
			if (parent == ancestor)
			{
				return Result<Vector<EditorSelectionEntry>>::Failure("Hierarchy parent chain contains a cycle");
			}
			ancestor = parent;
		}
		if (depth > sources.size() + 1024)
		{
			return Result<Vector<EditorSelectionEntry>>::Failure("Hierarchy parent chain is invalid");
		}
		if (!hasSelectedAncestor)
		{
			normalized.push_back(candidate);
		}
	}
	return Result<Vector<EditorSelectionEntry>>::Success(std::move(normalized));
}

std::pair<ResourceId, HierarchyDropZone>
ResolveHierarchyDropAtCursor(const Vector<EditorSelectionEntry>& visibleRows, ResourceId documentId, bool playSession,
                             const std::function<ResourceId(ResourceId)>& parentOf, const EditorDragSession& session,
                             ResourceId targetId, HierarchyDropZone zone, float cursorX, float contentStartX,
                             float indentWidth)
{
	if (zone == HierarchyDropZone::Into || !targetId || visibleRows.empty() || indentWidth <= 0.0f)
	{
		return {targetId, zone};
	}
	const auto target = std::find_if(visibleRows.begin(), visibleRows.end(),
	                                 [&](const EditorSelectionEntry& entry) { return entry.objectId == targetId; });
	if (target == visibleRows.end())
	{
		return {targetId, zone};
	}
	Vector<ResourceId> draggedIds;
	if (auto normalized = NormalizeHierarchyDragSources(session, documentId, playSession, parentOf))
	{
		for (const auto& entry : normalized.value)
		{
			draggedIds.push_back(entry.objectId);
		}
	}
	const Size targetIndex = static_cast<Size>(std::distance(visibleRows.begin(), target));
	Size previousIndex = zone == HierarchyDropZone::Above ? targetIndex : targetIndex + 1;
	Size nextIndex = zone == HierarchyDropZone::Above ? targetIndex : targetIndex + 1;
	std::optional<Size> previous;
	std::optional<Size> next;
	while (previousIndex > 0)
	{
		--previousIndex;
		if (std::find(draggedIds.begin(), draggedIds.end(), visibleRows[previousIndex].objectId) == draggedIds.end())
		{
			previous = previousIndex;
			break;
		}
	}
	while (nextIndex < visibleRows.size())
	{
		if (std::find(draggedIds.begin(), draggedIds.end(), visibleRows[nextIndex].objectId) == draggedIds.end())
		{
			next = nextIndex;
			break;
		}
		++nextIndex;
	}
	if (!previous)
	{
		return {targetId, zone};
	}
	auto depthOf = [&](ResourceId objectId)
	{
		Size depth = 0;
		ResourceId ancestor = parentOf(objectId);
		while (ancestor && depth <= visibleRows.size())
		{
			++depth;
			const ResourceId parent = parentOf(ancestor);
			if (parent == ancestor)
			{
				break;
			}
			ancestor = parent;
		}
		return depth;
	};
	const ResourceId previousId = visibleRows[*previous].objectId;
	const Size previousDepth = depthOf(previousId);
	const Size nextDepth = next ? depthOf(visibleRows[*next].objectId) : 0;
	const bool previousExpanded =
	    std::any_of(visibleRows.begin(), visibleRows.end(),
	                [&](const EditorSelectionEntry& entry) { return parentOf(entry.objectId) == previousId; });
	const bool betweenParentAndFirstChild =
	    previousExpanded && next && parentOf(visibleRows[*next].objectId) == previousId;
	const Size minimumDepth = next ? nextDepth : 0;
	const Size maximumDepth = previousDepth + (betweenParentAndFirstChild ? 1 : 0);
	ResourceId resolvedTarget = previousId;
	HierarchyDropZone resolvedZone = HierarchyDropZone::Below;
	const float requestedDepth = std::floor((cursorX - contentStartX) / indentWidth);
	if (maximumDepth <= minimumDepth || requestedDepth >= static_cast<float>(maximumDepth))
	{
		if (betweenParentAndFirstChild)
		{
			resolvedTarget = visibleRows[*next].objectId;
			resolvedZone = HierarchyDropZone::Above;
		}
		return {resolvedTarget, resolvedZone};
	}
	ResourceId ancestor = previousId;
	Size ancestorDepth = previousDepth;
	while (ancestorDepth > minimumDepth && static_cast<float>(ancestorDepth) != requestedDepth)
	{
		ancestor = parentOf(ancestor);
		if (!ancestor)
		{
			break;
		}
		--ancestorDepth;
	}
	return {ancestor ? ancestor : previousId, resolvedZone};
}

Result<void> SetSceneGameObjectWorldTransform(Scene& scene, const GameObject::Ptr& object, const Mat4& worldTransform)
{
	if (!object || !scene.Contains(object))
	{
		return Result<void>::Failure("Cannot set the world transform of a missing GameObject");
	}
	auto parent = scene.ParentOf(object);
	if (!parent)
	{
		return Result<void>::Failure(parent.error);
	}
	Mat4 localMatrix = worldTransform;
	if (parent.value)
	{
		auto parentWorld = scene.WorldTransform(parent.value);
		if (!parentWorld)
		{
			return Result<void>::Failure(parentWorld.error);
		}
		try
		{
			localMatrix = parentWorld.value.InverseAffine() * worldTransform;
		}
		catch (const std::exception& error)
		{
			return Result<void>::Failure(String("Cannot preserve GameObject world transform: ") +
			                             ToUrsaString(error.what()));
		}
	}
	auto local = DecomposeHierarchyLocal(localMatrix);
	return local ? scene.SetLocalTransform(object, local.value) : Result<void>::Failure(local.error);
}

Result<void> ApplyHierarchyDrop(Scene& scene, const EditorDragSession& session, ResourceId targetId,
                                HierarchyDropZone zone, ResourceId documentId)
{
	auto parentIdOf = [&](ResourceId objectId)
	{
		auto object = scene.GameObjectById(objectId);
		if (!object)
		{
			return ResourceId{};
		}
		auto parent = object.value->Parent();
		if (!parent)
		{
			return ResourceId{};
		}
		auto id = scene.PersistentId(parent);
		return id ? id.value : ResourceId{};
	};
	auto normalized = NormalizeHierarchyDragSources(session, documentId, false, parentIdOf);
	if (!normalized)
	{
		return Result<void>::Failure(normalized.error);
	}
	Vector<GameObject::Ptr> sources;
	for (const auto& entry : normalized.value)
	{
		auto source = scene.GameObjectById(entry.objectId);
		if (!source)
		{
			return Result<void>::Failure("A hierarchy drag source no longer exists");
		}
		sources.push_back(source.value);
	}
	GameObject::Ptr target;
	if (targetId)
	{
		auto found = scene.GameObjectById(targetId);
		if (!found)
		{
			return Result<void>::Failure("The hierarchy drop target no longer exists");
		}
		target = found.value;
	}
	GameObject::Ptr destinationParent;
	Ursa::Size insertionIndex = 0;
	Vector<GameObject::Ptr> destinationSiblings;
	if (zone == HierarchyDropZone::Into)
	{
		destinationParent = target;
		destinationSiblings = target ? scene.ChildrenOf(target).value : scene.RootGameObjects();
		insertionIndex = destinationSiblings.size();
	}
	else
	{
		if (!target)
		{
			return Result<void>::Failure("An above/below drop needs a hierarchy row target");
		}
		auto parent = scene.ParentOf(target);
		if (!parent)
		{
			return Result<void>::Failure(parent.error);
		}
		destinationParent = parent.value;
		destinationSiblings = destinationParent ? scene.ChildrenOf(destinationParent).value : scene.RootGameObjects();
		const auto targetPosition = std::find(destinationSiblings.begin(), destinationSiblings.end(), target);
		if (targetPosition == destinationSiblings.end())
		{
			return Result<void>::Failure("The hierarchy target is missing from its sibling list");
		}
		insertionIndex = static_cast<Ursa::Size>(std::distance(destinationSiblings.begin(), targetPosition));
		if (zone == HierarchyDropZone::Below)
		{
			++insertionIndex;
		}
	}
	for (auto ancestor = destinationParent; ancestor; ancestor = ancestor->Parent())
	{
		if (std::find(sources.begin(), sources.end(), ancestor) != sources.end())
		{
			return Result<void>::Failure("Cannot move a GameObject into itself or one of its descendants");
		}
	}

	struct OriginalState
	{
		GameObject::Ptr object;
		GameObject::Ptr parent;
		LocalTransform local;
		Mat4 world;
		Ursa::Size index = 0;
	};

	Vector<OriginalState> original;
	Vector<GameObject::Ptr> originalParents;
	for (const auto& source : sources)
	{
		auto parent = scene.ParentOf(source);
		auto local = scene.GetLocalTransform(source);
		auto world = scene.WorldTransform(source);
		if (!parent || !local || !world)
		{
			return Result<void>::Failure(!parent ? parent.error : !local ? local.error : world.error);
		}
		Vector<GameObject::Ptr> siblings =
		    parent.value ? scene.ChildrenOf(parent.value).value : scene.RootGameObjects();
		const auto position = std::find(siblings.begin(), siblings.end(), source);
		if (position == siblings.end())
		{
			return Result<void>::Failure("A hierarchy drag source is missing from its sibling list");
		}
		original.push_back({source, parent.value, local.value, world.value,
		                    static_cast<Ursa::Size>(std::distance(siblings.begin(), position))});
		if (std::find(originalParents.begin(), originalParents.end(), parent.value) == originalParents.end())
		{
			originalParents.push_back(parent.value);
		}
	}
	if (std::find(originalParents.begin(), originalParents.end(), destinationParent) == originalParents.end())
	{
		originalParents.push_back(destinationParent);
	}

	struct SiblingSnapshot
	{
		GameObject::Ptr parent;
		Vector<GameObject::Ptr> siblings;
	};

	Vector<SiblingSnapshot> siblingSnapshots;
	for (const auto& parent : originalParents)
	{
		siblingSnapshots.push_back({parent, parent ? scene.ChildrenOf(parent).value : scene.RootGameObjects()});
	}
	Ursa::Size removedBeforeInsertion = 0;
	for (Ursa::Size index = 0; index < destinationSiblings.size() && index < insertionIndex; ++index)
	{
		if (std::find(sources.begin(), sources.end(), destinationSiblings[index]) != sources.end())
		{
			++removedBeforeInsertion;
		}
	}
	Vector<GameObject::Ptr> desiredSiblings;
	for (const auto& sibling : destinationSiblings)
	{
		if (std::find(sources.begin(), sources.end(), sibling) == sources.end())
		{
			desiredSiblings.push_back(sibling);
		}
	}
	insertionIndex -= std::min(insertionIndex, removedBeforeInsertion);
	insertionIndex = std::min(insertionIndex, desiredSiblings.size());
	desiredSiblings.insert(desiredSiblings.begin() + static_cast<Ursa::PtrDiff>(insertionIndex), sources.begin(),
	                       sources.end());
	Mat4 destinationWorld = Mat4::Identity();
	if (destinationParent)
	{
		auto world = scene.WorldTransform(destinationParent);
		if (!world)
		{
			return Result<void>::Failure(world.error);
		}
		destinationWorld = world.value;
	}
	Vector<LocalTransform> destinationLocals;
	destinationLocals.reserve(original.size());
	for (const auto& state : original)
	{
		Mat4 localMatrix = state.world;
		if (destinationParent)
		{
			try
			{
				localMatrix = destinationWorld.InverseAffine() * state.world;
			}
			catch (const std::exception& error)
			{
				return Result<void>::Failure(String("The destination transform is singular: ") + error.what());
			}
		}
		auto local = DecomposeHierarchyLocal(localMatrix);
		if (!local)
		{
			return Result<void>::Failure(local.error);
		}
		destinationLocals.push_back(local.value);
	}
	const auto rollback = [&]()
	{
		for (const auto& state : original)
		{
			scene.SetParent(state.object, state.parent);
			scene.SetLocalTransform(state.object, state.local);
		}
		for (const auto& snapshot : siblingSnapshots)
		{
			for (Ursa::Size index = 0; index < snapshot.siblings.size(); ++index)
			{
				scene.ReorderGameObject(snapshot.siblings[index], index);
			}
		}
	};
	for (Ursa::Size index = 0; index < original.size(); ++index)
	{
		auto reparented = scene.SetParent(original[index].object, destinationParent);
		if (!reparented)
		{
			rollback();
			return Result<void>::Failure(reparented.error);
		}
		auto transformed = scene.SetLocalTransform(original[index].object, destinationLocals[index]);
		if (!transformed)
		{
			rollback();
			return Result<void>::Failure(transformed.error);
		}
	}
	for (Ursa::Size index = 0; index < desiredSiblings.size(); ++index)
	{
		auto reordered = scene.ReorderGameObject(desiredSiblings[index], index);
		if (!reordered)
		{
			rollback();
			return Result<void>::Failure(reordered.error);
		}
	}
	return {};
}

Result<ResourceId> CreateEmptyParent(Scene& scene, const Vector<EditorSelectionEntry>& selection, ResourceId documentId)
{
	if (selection.empty())
	{
		return Result<ResourceId>::Failure("Select one or more GameObjects to create a parent");
	}
	Vector<GameObject::Ptr> children;
	GameObject::Ptr commonParent;
	for (const EditorSelectionEntry& entry : selection)
	{
		if (entry.kind != EditorSelectionKind::GameObject || entry.documentId != documentId || entry.playSession ||
		    entry.IsMissing())
		{
			return Result<ResourceId>::Failure("Create Empty Parent requires editable GameObjects from one scene");
		}
		auto resolved = scene.GameObjectById(entry.objectId);
		if (!resolved)
		{
			return Result<ResourceId>::Failure("A selected GameObject no longer exists");
		}
		if (children.empty())
		{
			commonParent = resolved.value->Parent();
		}
		else if (resolved.value->Parent() != commonParent)
		{
			return Result<ResourceId>::Failure("Create Empty Parent requires selected siblings");
		}
		children.push_back(resolved.value);
	}
	Vector<GameObject::Ptr> siblings = commonParent ? scene.ChildrenOf(commonParent).value : scene.RootGameObjects();
	std::sort(children.begin(), children.end(),
	          [&](const auto& left, const auto& right)
	          {
		          return std::find(siblings.begin(), siblings.end(), left) <
		                 std::find(siblings.begin(), siblings.end(), right);
	          });

	struct SavedTransform
	{
		GameObject::Ptr object;
		LocalTransform local;
		Mat4 world;
	};

	Vector<SavedTransform> saved;
	for (const auto& child : children)
	{
		auto local = scene.GetLocalTransform(child);
		auto world = scene.WorldTransform(child);
		if (!local || !world)
		{
			return Result<ResourceId>::Failure(!local ? local.error : world.error);
		}
		saved.push_back({child, local.value, world.value});
	}
	const auto insertion = std::find(siblings.begin(), siblings.end(), children.front());
	if (insertion == siblings.end())
	{
		return Result<ResourceId>::Failure("A selected GameObject is missing from its sibling list");
	}
	auto created = scene.CreateGameObject("GameObject", commonParent);
	if (!created)
	{
		return Result<ResourceId>::Failure(created.error);
	}
	auto newParentId = scene.PersistentId(created.value);
	if (!newParentId)
	{
		scene.DestroyGameObject(created.value);
		return Result<ResourceId>::Failure(newParentId.error);
	}
	auto parentWorld = scene.WorldTransform(created.value);
	if (!parentWorld)
	{
		scene.DestroyGameObject(created.value);
		return Result<ResourceId>::Failure(parentWorld.error);
	}
	Vector<LocalTransform> childLocals;
	for (const SavedTransform& state : saved)
	{
		Result<LocalTransform> local = Result<LocalTransform>::Failure("Could not decompose child transform");
		try
		{
			local = DecomposeHierarchyLocal(parentWorld.value.InverseAffine() * state.world);
		}
		catch (const std::exception& error)
		{
			scene.DestroyGameObject(created.value);
			return Result<ResourceId>::Failure(String("Could not preserve child world transform: ") + error.what());
		}
		if (!local)
		{
			scene.DestroyGameObject(created.value);
			return Result<ResourceId>::Failure(local.error);
		}
		childLocals.push_back(local.value);
	}
	auto rollback = [&]()
	{
		for (const SavedTransform& state : saved)
		{
			scene.SetParent(state.object, commonParent);
			scene.SetLocalTransform(state.object, state.local);
		}
		for (Ursa::Size index = 0; index < siblings.size(); ++index)
		{
			scene.ReorderGameObject(siblings[index], index);
		}
		scene.DestroyGameObject(created.value);
	};
	for (Ursa::Size index = 0; index < saved.size(); ++index)
	{
		auto reparented = scene.SetParent(saved[index].object, created.value);
		if (!reparented)
		{
			rollback();
			return Result<ResourceId>::Failure(reparented.error);
		}
		auto transformed = scene.SetLocalTransform(saved[index].object, childLocals[index]);
		if (!transformed)
		{
			rollback();
			return Result<ResourceId>::Failure(transformed.error);
		}
		auto reordered = scene.ReorderGameObject(saved[index].object, index);
		if (!reordered)
		{
			rollback();
			return Result<ResourceId>::Failure(reordered.error);
		}
	}
	const Ursa::Size insertionIndex = static_cast<Ursa::Size>(std::distance(siblings.begin(), insertion));
	auto reorderedParent = scene.ReorderGameObject(created.value, insertionIndex);
	if (!reorderedParent)
	{
		rollback();
		return Result<ResourceId>::Failure(reorderedParent.error);
	}
	return Result<ResourceId>::Success(newParentId.value);
}
} // namespace Ursa::Editor
