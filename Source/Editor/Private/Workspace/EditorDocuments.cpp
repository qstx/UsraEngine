#include <Ui/EditorIcons.hpp>
#include <Workspace/EditorDocuments.hpp>
#include <Assets/MaterialDraft.hpp>
#include <Assets/SceneDraft.hpp>
#include <Serialization/JsonResource.hpp>
#include <Serialization/PrefabCapture.hpp>
#include <Core/Log.hpp>
#include <Serialization/ResourceFile.hpp>
#include <Serialization/TextureResource.hpp>
#include <Core/StringInterop.hpp>
#include <imgui.h>
#include <Vfs/MemoryFileProvider.hpp>
#include <iterator>
#include <string>
#include <utility>

namespace Ursa::Editor
{
namespace
{
const char* ExtensionFor(ResourceKind kind)
{
	switch (kind)
	{
		case ResourceKind::Texture:
			return ".ursatex";
		case ResourceKind::Material:
			return ".ursamat";
		case ResourceKind::Scene:
			return ".ursascene";
		case ResourceKind::Prefab:
			return ".ursaprefab";
		case ResourceKind::Shader:
			return ".ursashaderasset";
		case ResourceKind::Mesh:
			return ".ursamesh";
	}
	return "";
}

String VirtualFileName(const VirtualPath& path)
{
	const auto slash = path.relative.rfind('/');
	return slash == String::npos ? path.relative : path.relative.substr(slash + 1);
}

using Json = nlohmann::json;
constexpr Size maxInspectorSteps = 64;

Result<Json> CaptureInspectorImage(const EditorDocument& document, SceneDraft& draft, const ComponentRegistry& registry)
{
	const String path = document.Path().ToString();
	const MaterialIdResolver materials = [&draft](const auto& material) { return draft.MaterialId(material); };
	try
	{
		if (auto* linked = draft.LinkedScene())
		{
			// The save capture updates only these three fields, not the live Scene. Restore them even if capture fails.
			struct RestoreLinkedCapture
			{
				LinkedSceneResource& linked;
				Json document;
				Json snapshot;
				Map<String, Map<String, String>> scopes;

				~RestoreLinkedCapture()
				{
					linked.document = std::move(document);
					linked.snapshot = std::move(snapshot);
					linked.scopedIds = std::move(scopes);
				}
			} restore{*linked, linked->document, linked->snapshot, linked->scopedIds};

			auto captured = CaptureLinkedSceneChanges(path, *linked, registry, materials);
			return captured ? Result<Json>::Success({{"document", std::move(linked->document)},
			                                         {"expanded", std::move(linked->snapshot)}})
			                : Result<Json>::Failure(captured.error);
		}
		if (auto* prefab = draft.GetPrefabAsset())
		{
			// The encoder checks the filename extension, not a VFS URI (':' is a stream separator on Windows).
			return EncodePrefabAssetDocument(document.Path().relative, PrefabAsset(document.Id(), prefab->Root()),
			                                 registry, materials);
		}
		return EncodeSceneDocument(path, document.Id(), draft.GetScene(), registry, materials);
	}
	catch (const Json::exception& error)
	{
		return Result<Json>::Failure(ToUrsaString(error.what()));
	}
}

bool SameInspectorStructure(const Json& before, const Json& after)
{
	// Linked scenes have a second, fully expanded image. Comparing only the source document would miss
	// structure changes inside an instance. The identical parent/order/ID checks also guard array patch paths.
	const auto& leftNodes = (before.contains("expanded") ? before.at("expanded") : before).at("gameObjects");
	const auto& rightNodes = (after.contains("expanded") ? after.at("expanded") : after).at("gameObjects");
	if (leftNodes.size() != rightNodes.size())
	{
		return false;
	}
	for (Size index = 0; index < leftNodes.size(); ++index)
	{
		const auto& left = leftNodes[index];
		const auto& right = rightNodes[index];
		if (left.at("id") != right.at("id") || left.at("parentId") != right.at("parentId"))
		{
			return false;
		}
		const auto& leftComponents = left.at("components");
		const auto& rightComponents = right.at("components");
		if (leftComponents.size() != rightComponents.size())
		{
			return false;
		}
		for (Size slot = 0; slot < leftComponents.size(); ++slot)
		{
			const auto& leftComponent = leftComponents[slot];
			const auto& rightComponent = rightComponents[slot];
			if (leftComponent.at("id") != rightComponent.at("id") ||
			    leftComponent.at("type") != rightComponent.at("type") ||
			    leftComponent.at("version") != rightComponent.at("version"))
			{
				return false;
			}
			if (leftComponent.at("type") == "ursa.ScriptBehaviour" &&
			    leftComponent.at("data").at("typeName") != rightComponent.at("data").at("typeName"))
			{
				return false;
			}
		}
	}
	return true;
}

} // namespace

void EditorDocument::InvalidateInspectorHistory()
{
	inspectorHistory.clear();
	inspectorCursor = 0;
	inspectorSavePoint = dirty ? std::nullopt : std::optional<Size>{0};
	inspectorState = nullptr;
	inspectorGesture.reset();
	inspectorPicker.reset();
}

void EditorDocument::MarkDirty()
{
	if (inspectorCaptureActive)
	{
		// Managed serialized editors may request Dirty during Invoke. Let the enclosing edit classify the result.
		inspectorDirtyRequested = true;
		return;
	}
	dirty = true;
	++revision;
	InvalidateInspectorHistory();
}

void EditorDocument::UpdateInspectorDirty()
{
	dirty = inspectorSavePoint != inspectorCursor || (inspectorGesture && inspectorGesture->image != inspectorState);
}

void EditorDocument::FinishInspectorGesture()
{
	if (!inspectorGesture)
	{
		return;
	}
	if (inspectorGesture->image != inspectorState)
	{
		if (inspectorSavePoint && *inspectorSavePoint > inspectorCursor)
		{
			inspectorSavePoint.reset();
		}
		inspectorHistory.resize(inspectorCursor);
		inspectorHistory.push_back(
		    {Json::diff(inspectorState, inspectorGesture->image), Json::diff(inspectorGesture->image, inspectorState)});
		++inspectorCursor;
		if (inspectorHistory.size() > maxInspectorSteps)
		{
			inspectorHistory.erase(inspectorHistory.begin());
			--inspectorCursor;
			if (inspectorSavePoint == 0)
			{
				inspectorSavePoint.reset();
			}
			else if (inspectorSavePoint)
			{
				--*inspectorSavePoint;
			}
		}
	}
	inspectorGesture.reset();
	UpdateInspectorDirty();
}

InspectorEditCapture EditorDocuments::BeginInspectorEdit(EditorDocument& document, const ComponentRegistry& registry,
                                                         InspectorEditGesture gesture, bool inspecting)
{
	if (&document != current.get() || saveBlocked || promptPending)
	{
		return {};
	}
	if (document.inspectorGesture && (!inspecting || document.inspectorGesture->gesture != gesture))
	{
		document.FinishInspectorGesture();
	}
	InspectorEditCapture before;
	before.revision = document.Revision();
	before.gesture = gesture;
	auto draft =
	    inspecting && document.Path().scheme == projectResourceScheme ? document.Payload<SceneDraft>() : nullptr;
	if (draft && document.inspectorPicker)
	{
		// A managed picker may mark the document dirty before this frame returns its commit status.
		document.inspectorCaptureActive = true;
	}
	else if (draft)
	{
		// Keep a single clean baseline until the next write. An idle Inspector must not serialize the scene every frame.
		if (document.inspectorState.is_null())
		{
			auto captured = CaptureInspectorImage(document, *draft, registry);
			if (!captured)
			{
				return before;
			}
			document.inspectorState = std::move(captured.value);
		}
		before.image = std::move(document.inspectorState);
		document.inspectorCaptureActive = true;
	}
	return before;
}

void EditorDocuments::EndInspectorEdit(EditorDocument& document, const ComponentRegistry& registry,
                                       InspectorEditCapture before, InspectorEditGesture gesture, bool published,
                                       bool pickerActive)
{
	document.inspectorCaptureActive = false;
	const bool dirtyRequested = std::exchange(document.inspectorDirtyRequested, false);
	if (&document != current.get() || saveBlocked)
	{
		return;
	}
	if (pickerActive)
	{
		document.FinishInspectorGesture();
		if (!document.inspectorPicker && !before.image.is_null())
		{
			document.inspectorPicker.emplace(std::move(before));
		}
		return;
	}
	if (document.inspectorPicker)
	{
		// Native pickers may preview on the live target. Replay starts from the opening value, not the preview.
		before = std::move(*document.inspectorPicker);
		document.inspectorPicker.reset();
		gesture = {};
	}
	if (!published && !before.image.is_null() && before.revision == document.Revision())
	{
		document.inspectorState = std::move(before.image);
	}
	if (!published && dirtyRequested)
	{
		document.MarkDirty();
		return;
	}
	if (published)
	{
		auto draft = document.Payload<SceneDraft>();
		auto after = draft && !before.image.is_null() && before.revision == document.Revision()
		                 ? CaptureInspectorImage(document, *draft, registry)
		                 : Result<Json>::Failure("Inspector replay capture unavailable");
		if (!after || !SameInspectorStructure(before.image, after.value))
		{
			document.MarkDirty();
			return;
		}
		if (before.image == after.value)
		{
			document.inspectorState = std::move(after.value);
		}
		else
		{
			if (!document.inspectorGesture)
			{
				before.gesture = gesture;
				document.inspectorGesture.emplace(std::move(before));
			}
			document.inspectorState = std::move(after.value);
			++document.revision;
			document.UpdateInspectorDirty();
		}
	}
	if (document.inspectorGesture && (!gesture.widget || document.inspectorGesture->gesture != gesture))
	{
		document.FinishInspectorGesture();
	}
}

bool EditorDocuments::CanReplayInspectorEdit(bool redo) const
{
	return !saveBlocked && !promptPending && current && !current->inspectorCaptureActive &&
	       !current->inspectorGesture && !current->inspectorPicker &&
	       (redo ? current->inspectorCursor < current->inspectorHistory.size() : current->inspectorCursor > 0);
}

Result<void> EditorDocuments::ReplayInspectorEdit(ComponentRegistry& registry, bool redo)
{
	if (!CanReplayInspectorEdit(redo))
	{
		return Result<void>::Failure("No Inspector history is available in this direction");
	}
	auto& document = *current;
	auto draft = document.Payload<SceneDraft>();
	auto writable = workspace.CheckWritable(document.Path());
	if (!draft || !writable)
	{
		return Result<void>::Failure(!writable ? writable.error : String("No Scene or Prefab draft is open"));
	}
	auto actual = CaptureInspectorImage(document, *draft, registry);
	if (!actual || actual.value != document.inspectorState)
	{
		document.MarkDirty();
		return Result<void>::Failure(actual ? "The Inspector history no longer matches the draft" : actual.error);
	}
	try
	{
		const auto& step = document.inspectorHistory[redo ? document.inspectorCursor : document.inspectorCursor - 1];
		auto image = actual.value.patch(redo ? step.redo : step.undo);
		const auto& serialized = image.contains("document") ? image.at("document") : image;
		VirtualFileSystem staging;
		auto written = staging.MountProvider(document.Path().scheme, std::make_shared<MemoryFileProvider>(),
		                                     MountAccess::ReadWrite);
		if (written)
		{
			written = WriteJsonResource(staging, document.Path(), serialized);
		}
		if (!written)
		{
			return written;
		}
		auto prepared =
		    SceneDraft::Load(staging, document.Path(), document.Kind(), registry, Session(), draft->ContextSetup());
		if (!prepared)
		{
			return Result<void>::Failure(prepared.error);
		}
		auto validated = CaptureInspectorImage(document, *prepared.value, registry);
		if (!validated || validated.value != image)
		{
			return Result<void>::Failure(validated ? "Inspector replay would change other serialized data"
			                                       : validated.error);
		}
		// Publish the validated multi-target draft and its matching writer together. No asset is written here.
		document.writer = [draft = prepared.value](VirtualFileSystem& files, const VirtualPath& path, ResourceId id)
		{ return draft->Save(files, path, id); };
		document.SetPayload(std::move(prepared.value));
		document.inspectorState = std::move(image);
		document.inspectorCursor = redo ? document.inspectorCursor + 1 : document.inspectorCursor - 1;
		++document.revision;
		document.UpdateInspectorDirty();
		return {};
	}
	catch (const Json::exception& error)
	{
		return Result<void>::Failure(ToUrsaString(error.what()));
	}
}

void EditorDocuments::SetSaveBlocked(bool blocked)
{
	if (blocked && current)
	{
		current->FinishInspectorGesture();
	}
	saveBlocked = blocked;
}

Result<std::unique_ptr<EditorDocument>> EditorDocument::Create(ResourceKind documentKind, ResourceId documentId,
                                                               VirtualPath documentPath, DocumentWriter documentWriter)
{
	const auto matched = ResourceKindForPath(documentPath);
	if (!documentId || !documentWriter || !matched || matched.value != documentKind)
	{
		return Result<std::unique_ptr<EditorDocument>>::Failure("Invalid Editor document ID, path, or writer");
	}
	return Result<std::unique_ptr<EditorDocument>>::Success(std::unique_ptr<EditorDocument>(
	    new EditorDocument(documentKind, documentId, std::move(documentPath), std::move(documentWriter))));
}

Result<std::unique_ptr<EditorDocuments>> EditorDocuments::Create(ProjectWorkspace& projectWorkspace)
{
	auto session = ResourceSession::Open(projectWorkspace.ContentFiles(), projectWorkspace.AssetResolver());
	if (!session)
	{
		return Result<std::unique_ptr<EditorDocuments>>::Failure(session.error);
	}
	auto documents = std::unique_ptr<EditorDocuments>(new EditorDocuments(projectWorkspace));
	documents->sessions.push_back(std::move(session.value));
	return Result<std::unique_ptr<EditorDocuments>>::Success(std::move(documents));
}

Result<void> EditorDocuments::RequestOpen(std::unique_ptr<EditorDocument> document)
{
	if (!document)
	{
		return Result<void>::Failure("Cannot open an empty Editor document");
	}
	if (promptPending)
	{
		return Result<void>::Failure("Resolve the unsaved changes prompt first");
	}
	if (!workspace.Index().Filesystem().IsMounted(document->Path().scheme))
	{
		return Result<void>::Failure("Document scheme is not mounted");
	}
	pending = std::move(document);
	pendingClose = false;
	if (current)
	{
		current->FinishInspectorGesture();
	}
	if (current && current->Dirty())
	{
		promptPending = true;
	}
	else
	{
		FinishPending();
	}
	return {};
}

Result<void> EditorDocuments::RequestClose()
{
	if (promptPending)
	{
		return Result<void>::Failure("Resolve the unsaved changes prompt first");
	}
	pending.reset();
	pendingClose = true;
	if (current)
	{
		current->FinishInspectorGesture();
	}
	if (current && current->Dirty())
	{
		promptPending = true;
	}
	else
	{
		FinishPending();
	}
	return {};
}

void EditorDocuments::FinishPending()
{
	if (pendingClose)
	{
		current.reset();
	}
	else
	{
		current = std::move(pending);
	}
	pendingClose = false;
	promptPending = false;
	lastError.clear();
}

Result<void> EditorDocuments::ResolvePrompt(UnsavedChoice choice)
{
	if (!promptPending)
	{
		return Result<void>::Failure("No unsaved changes prompt is active");
	}
	if (choice == UnsavedChoice::Cancel)
	{
		pending.reset();
		pendingClose = false;
		promptPending = false;
		return {};
	}
	if (choice == UnsavedChoice::Save)
	{
		auto saved = SaveCurrent();
		if (!saved)
		{
			return saved;
		}
	}
	FinishPending();
	return {};
}

Result<void> EditorDocuments::SaveCurrent()
{
	if (saveBlocked)
	{
		return Result<void>::Failure("Saving is disabled while Play mode is active");
	}
	if (!current)
	{
		return Result<void>::Failure("No Editor document is open");
	}
	if (current->inspectorPicker)
	{
		return Result<void>::Failure("Finish the Inspector reference picker before saving");
	}
	current->FinishInspectorGesture();
	auto& filesystem = workspace.Index().Filesystem();
	auto writable = filesystem.CheckWritable(current->Path());
	if (!writable || current->Path().scheme != projectResourceScheme)
	{
		return Result<void>::Failure(writable ? "Only project resources are writable" : writable.error);
	}
	auto indexed = workspace.Index().Resolve(current->Id());
	if (indexed && indexed.value.path != current->Path())
	{
		return Result<void>::Failure("Document ID is already used by " + indexed.value.path.ToString());
	}
	auto provider = std::make_shared<MemoryFileProvider>();
	VirtualFileSystem staging;
	auto mounted = staging.MountProvider(current->Path().scheme, provider, MountAccess::ReadWrite);
	auto written = mounted ? current->writer(staging, current->Path(), current->Id()) : mounted;
	auto fail = [&](const String& error)
	{
		lastError = error;
		URSA_LOG_ERROR("Editor", "Cannot save asset " + current->Path().ToString() + ": " + error);
		return Result<void>::Failure(error);
	};
	if (!written)
	{
		return fail(written.error);
	}
	auto sidecar = VirtualPath::Parse(current->Path().ToString() + ".meta");
	if (!sidecar)
	{
		return fail(sidecar.error);
	}
	auto existingMetadata = filesystem.Read(sidecar.value);
	Vector<UInt8> metadataBytes;
	if (existingMetadata)
	{
		metadataBytes = std::move(existingMetadata.value);
	}
	else
	{
		const nlohmann::json metadata = {{"version", assetMetadataVersion},
		                                 {"guid", ToStdString(current->Id().ToString())},
		                                 {"folder", false},
		                                 {"importer", ""},
		                                 {"importerVersion", 0},
		                                 {"settings", nlohmann::json::object()}};
		const std::string text = metadata.dump(2);
		metadataBytes.reserve(text.size());
		for (unsigned char value : text)
		{
			metadataBytes.push_back(value);
		}
	}
	written = staging.WriteAtomic(sidecar.value, metadataBytes);
	if (!written)
	{
		return fail(written.error);
	}
	auto header = ReadResourceHeader(staging, current->Path());
	if (!header || header.value.id != current->Id() || header.value.kind != current->Kind())
	{
		return fail(header ? "Editor writer produced the wrong resource ID or kind" : header.error);
	}
	Vector<ResourceMount> mounts;
	mounts.push_back({current->Path().scheme, {}, MountAccess::ReadOnly, provider});
	for (const auto& mount : workspace.ContentFiles().Providers())
	{
		mounts.push_back({mount.scheme, {}, mount.access, mount.provider});
	}
	auto assetResolver = workspace.AssetResolver();
	auto validated = ResourceSession::Open(mounts,
	                                       [assetResolver, currentId = current->Id(),
	                                        currentPath = current->Path()](ResourceId guid, Ursa::UInt64 localFileId)
	                                       {
		                                       if (guid == currentId && localFileId == 0)
		                                       {
			                                       return Result<VirtualPath>::Success(currentPath);
		                                       }
		                                       return assetResolver(guid, localFileId);
	                                       });
	if (!validated)
	{
		return fail(validated.error);
	}
	if (current->Kind() == ResourceKind::Texture)
	{
		auto texture = LoadTextureResource(staging, current->Path());
		if (!texture)
		{
			return fail(texture.error);
		}
	}
	if (current->Kind() == ResourceKind::Material)
	{
		auto material = validated.value->LoadMaterial(current->Id());
		if (!material)
		{
			return fail(material.error);
		}
	}
	auto existed = filesystem.Exists(current->Path());
	if (!existed)
	{
		return fail(existed.error);
	}
	auto original = existed.value ? filesystem.Read(current->Path()) : Result<Vector<UInt8>>::Success({});
	auto bytes = staging.Read(current->Path());
	if (!original || !bytes)
	{
		return fail(!original ? original.error : bytes.error);
	}
	auto metadataExisted = filesystem.Exists(sidecar.value);
	if (!metadataExisted)
	{
		return fail(metadataExisted.error);
	}
	auto originalMetadata = metadataExisted.value ? filesystem.Read(sidecar.value) : Result<Vector<UInt8>>::Success({});
	if (!originalMetadata)
	{
		return fail(originalMetadata.error);
	}
	written = filesystem.WriteAtomic(current->Path(), bytes.value);
	if (!written)
	{
		return fail(written.error);
	}
	auto refreshed = workspace.Refresh();
	auto session = refreshed ? ResourceSession::Open(workspace.ContentFiles(), workspace.AssetResolver())
	                         : Result<std::unique_ptr<ResourceSession>>::Failure(refreshed.error);
	if (!session)
	{
		auto restored = existed.value ? filesystem.WriteAtomic(current->Path(), original.value)
		                              : filesystem.Remove(current->Path());
		auto restoredMetadata = metadataExisted.value ? filesystem.WriteAtomic(sidecar.value, originalMetadata.value)
		                                              : filesystem.Remove(sidecar.value);
		workspace.Refresh();
		String rollbackError;
		if (!restored)
		{
			rollbackError = "; asset rollback failed: " + restored.error;
		}
		if (!restoredMetadata)
		{
			rollbackError += "; metadata rollback failed: " + restoredMetadata.error;
		}
		return fail(session.error + rollbackError);
	}
	sessions.push_back(std::move(session.value));
	current->dirty = false;
	current->inspectorSavePoint = current->inspectorCursor;
	++current->saveVersion;
	lastError.clear();
	URSA_LOG_INFO("Editor", "Saved asset " + current->Path().ToString());
	return {};
}

void EditorDocuments::DrawUnsavedPrompt()
{
	if (!promptPending)
	{
		return;
	}
	if (!ImGui::IsPopupOpen("Unsaved changes"))
	{
		ImGui::OpenPopup("Unsaved changes");
	}
	if (!ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		return;
	}
	const String name = current ? VirtualFileName(current->Path()) : String("document");
	ImGui::Text("Save changes to %s?", name.c_str());
	if (!lastError.empty())
	{
		ImGui::TextWrapped("%s", lastError.c_str());
	}
	if (Icons::Button("Save"))
	{
		ResolvePrompt(UnsavedChoice::Save);
	}
	ImGui::SameLine();
	if (Icons::Button("Discard"))
	{
		ResolvePrompt(UnsavedChoice::Discard);
	}
	ImGui::SameLine();
	if (Icons::Button("Cancel"))
	{
		ResolvePrompt(UnsavedChoice::Cancel);
	}
	ImGui::EndPopup();
}

Result<void> EditorDocuments::RenameCurrent(const VirtualPath& path)
{
	if (saveBlocked || promptPending || !current)
	{
		return Result<void>::Failure("Cannot rename the current document now");
	}
	auto kind = ResourceKindForPath(path);
	if (!kind || kind.value != current->Kind() || path.scheme != projectResourceScheme)
	{
		return Result<void>::Failure("Rename must retain the resource kind and project scheme");
	}
	if (path == current->Path())
	{
		return {};
	}
	auto& files = workspace.Index().Filesystem();
	auto writable = workspace.CheckWritable(path);
	if (!writable)
	{
		return writable;
	}
	auto exists = files.Exists(path);
	if (!exists || exists.value)
	{
		return Result<void>::Failure(exists ? "Rename destination already exists" : exists.error);
	}
	if (current->Dirty())
	{
		auto saved = SaveCurrent();
		if (!saved)
		{
			return saved;
		}
	}
	const auto previous = current->Path();
	auto* database = workspace.Database();
	if (!database)
	{
		return Result<void>::Failure("AssetDatabase is unavailable for project asset rename");
	}
	auto renamed = database->Move(previous, path);
	if (!renamed)
	{
		return renamed;
	}
	auto refreshed = workspace.Refresh();
	auto session = refreshed ? ResourceSession::Open(workspace.ContentFiles(), workspace.AssetResolver())
	                         : Result<std::unique_ptr<ResourceSession>>::Failure(refreshed.error);
	if (!session)
	{
		auto restored = database->Move(path, previous);
		workspace.Refresh();
		return Result<void>::Failure(session.error +
		                             (restored ? String{} : "; rename rollback failed: " + restored.error));
	}
	sessions.push_back(std::move(session.value));
	current->path = path;
	current->dirty = false;
	return {};
}

Result<void> EditorDocuments::FollowMovedSource()
{
	if (!current)
	{
		return {};
	}
	auto indexed = workspace.Index().Resolve(current->Id());
	if (!indexed)
	{
		return Result<void>::Failure("The open document source no longer resolves by GUID after Move");
	}
	auto kind = ResourceKindForPath(indexed.value.path);
	if (indexed.value.path.scheme != projectResourceScheme || !kind || kind.value != current->Kind())
	{
		return Result<void>::Failure("The moved source no longer matches the open document identity");
	}
	current->path = indexed.value.path;
	return {};
}

Result<void> EditorDocuments::RefreshResources()
{
	const MaterialInstance* protectedMaterial = nullptr;
	if (current && current->Dirty())
	{
		auto material = current->Payload<MaterialDraft>();
		if (material)
		{
			protectedMaterial = material->MaterialPtr().get();
		}
	}
	Vector<std::shared_ptr<ResourceReload>> reloads;
	for (const auto& existing : sessions)
	{
		auto reloaded = existing->PrepareResourceReload(workspace.ContentFiles(), protectedMaterial);
		if (!reloaded)
		{
			return Result<void>::Failure(reloaded.error);
		}
		reloads.push_back(std::move(reloaded.value));
	}
	std::unique_ptr<EditorDocument> refreshedMaterial;
	if (current && !current->Dirty() && current->Kind() == ResourceKind::Material)
	{
		auto candidate = ResourceSession::Open(workspace.ContentFiles(), workspace.AssetResolver());
		if (!candidate)
		{
			return Result<void>::Failure(candidate.error);
		}
		auto opened = OpenMaterialDocument(current->Path(), *candidate.value, workspace);
		if (!opened)
		{
			return Result<void>::Failure(opened.error);
		}
		refreshedMaterial = std::move(opened.value);
	}
	for (Size index = 0; index < sessions.size(); ++index)
	{
		sessions[index]->CommitResourceReload(std::move(reloads[index]));
	}
	if (refreshedMaterial)
	{
		current = std::move(refreshedMaterial);
	}

	return {};
}
} // namespace Ursa::Editor
