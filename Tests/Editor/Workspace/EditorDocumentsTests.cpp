#include <Vfs/LogSession.hpp>
#include <ResourceFixtures.hpp>
#include <Workspace/EditorDocuments.hpp>
#include <Assets/MaterialDraft.hpp>
#include <Assets/SceneDraft.hpp>
#include <Inspector/SceneInspectorGameObjectProperties.hpp>
#include <Serialization/JsonResource.hpp>
#include <Serialization/MaterialResource.hpp>
#include <Core/StringInterop.hpp>
#include <Core/Log.hpp>
#include <Vfs/MemoryFileProvider.hpp>
#include <Vfs/AssetRoots.hpp>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace
{
using namespace Ursa;

template <class T> T Take(Result<T> value)
{
	if (!value)
	{
		throw std::runtime_error(ToStdString(value.error));
	}
	return std::move(value.value);
}

void done(Result<void> value)
{
	if (!value)
	{
		throw std::runtime_error(ToStdString(value.error));
	}
}

void Expect(bool value, const char* message)
{
	if (!value)
	{
		throw std::runtime_error(message);
	}
}

std::string bytes(const std::filesystem::path& path)
{
	std::ifstream input(path, std::ios::binary);
	return {std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
}

void TestInspectorHistory(Editor::EditorDocuments& documents, Editor::ProjectWorkspace& workspace)
{
	using namespace Editor;
	ComponentRegistry registry;
	done(RegisterBuiltinComponents(registry));
	const auto scenePath = Take(VirtualPath::Parse("prj:history.ursascene"));
	bool allowLoad = true;
	auto sceneDocument = Take(NewSceneDocument(
	    scenePath, ResourceKind::Scene, registry, documents.Session(), [&allowLoad](ComponentLoadContext&)
	    { return allowLoad ? Result<void>{} : Result<void>::Failure("Replay validation failed"); }));
	const ResourceId sceneId = sceneDocument->Id();
	auto draft = sceneDocument->Payload<SceneDraft>();
	const auto first = draft->GetScene().RootGameObjects().front();
	const auto second = Take(draft->GetScene().CreateGameObject("Other"));
	const auto firstId = first->Id();
	const auto secondId = second->Id();
	LocalTransform secondTransform;
	secondTransform.position = {2.f, 3.f, 4.f};
	done(second->SetLocalTransform(secondTransform));
	using Json = nlohmann::json;
	const auto reference = [](ResourceId id) -> Json
	{ return {{"$ursaReference", {{"Kind", "GameObject"}, {"Id", ToStdString(id.ToString())}}}}; };
	auto* script = Take(first->AddComponent<Scripting::ScriptBehaviourComponent>("Demo.Link"));
	const auto scriptId = script->PersistentId();
	script->SetSerializedPayload(ToUrsaString(Json{
	    {"FormatVersion", 1},
	    {"ScriptType", "demo.link"},
	    {"Version", 1},
	    {"Fields", {{"target", reference(secondId)}}},
	    {"FieldTypes", {{"target", {{"Kind", "GameObjectReference"}, {"ElementKind", "Unsupported"}}}}},
	    {"FutureData", {{"preserve", true}}}}.dump()));
	done(documents.RequestOpen(std::move(sceneDocument)));
	done(documents.SaveCurrent());
	auto& document = *documents.Current();
	const auto initialBytes = Take(workspace.Index().Filesystem().Read(scenePath));
	const auto currentDraft = [&] { return document.Payload<SceneDraft>(); };
	const auto object = [&](ResourceId id) { return Take(currentDraft()->GetScene().GameObjectById(id)); };
	const auto position = [&](ResourceId id) { return Take(object(id)->GetLocalTransform()).position; };
	const auto setX = [&](Float32 x, InspectorEditGesture gesture)
	{
		auto capture = documents.BeginInspectorEdit(document, registry, gesture, true);
		Vector<std::unique_ptr<SerializedObject>> targets;
		auto primary = object(firstId);
		auto group = Take(CreateGameObjectGroup({primary, object(secondId)}, primary, targets));
		done(group.SetValue("/Fields/position/0", x));
		done(group.Apply());
		documents.EndInspectorEdit(document, registry, std::move(capture), gesture, true);
	};
	const auto currentScript = [&]
	{
		auto* component = object(firstId)->FindComponent<Scripting::ScriptBehaviourComponent>();
		Expect(component && component->PersistentId() == scriptId, "Script component lost its persistent ID");
		return component;
	};
	const auto currentReference = [&]()
	{
		const auto payload = Json::parse(ToStdString(currentScript()->SerializedPayload()));
		Expect(payload.at("FutureData").at("preserve") == true, "Replay lost unknown script payload data");
		return payload.at("Fields").at("target");
	};
	const auto changeReference = [&](ResourceId id, bool published, bool pickerActive)
	{
		auto capture = documents.BeginInspectorEdit(document, registry, {}, true);
		ComponentLoadContext context(documents.Session());
		done(context.MapGameObject(firstId, object(firstId)));
		done(context.MapGameObject(secondId, object(secondId)));
		auto target = Take(SerializedObject::Create(*currentScript(), registry, context));
		auto group = Take(SerializedObjectGroup::Create({target.get()}));
		done(group.SetValue("/Fields/target", reference(id)));
		done(group.Apply());
		if (published)
		{
			document.MarkDirty(); // Some managed Inspector commits notify Dirty before returning to the panel.
		}
		documents.EndInspectorEdit(document, registry, std::move(capture), {}, published, pickerActive);
	};
	const InspectorEditGesture drag{123, 4};
	setX(5.f, drag);
	setX(6.f, drag);
	Expect(document.Dirty() && !documents.CanReplayInspectorEdit(false), "Open drag was published as a step");
	auto released = documents.BeginInspectorEdit(document, registry, {}, true);
	documents.EndInspectorEdit(document, registry, std::move(released), {}, false);
	const auto beforeFailure = document.Revision();
	allowLoad = false;
	Expect(!documents.ReplayInspectorEdit(registry, false) && document.Revision() == beforeFailure &&
	           document.Dirty() && position(firstId).x == 6.f && position(secondId).x == 6.f &&
	           documents.CanReplayInspectorEdit(false),
	       "Failed replay published part of the draft or consumed the step");
	allowLoad = true;
	done(documents.ReplayInspectorEdit(registry, false));
	Expect(document.Id() == sceneId && !document.Dirty() && position(firstId).x == 0.f && position(secondId).x == 2.f &&
	           position(secondId).y == 3.f && position(secondId).z == 4.f && !documents.CanReplayInspectorEdit(false),
	       "One undo did not restore both drag targets and the original save point");
	Expect(Take(workspace.Index().Filesystem().Read(scenePath)) == initialBytes, "Undo wrote to the scene asset");
	setX(0.f, {});
	Expect(document.Dirty() && !documents.CanReplayInspectorEdit(true), "New edit did not discard redo");
	done(documents.SaveCurrent());
	done(documents.ReplayInspectorEdit(registry, false));
	Expect(document.Dirty() && position(secondId).x == 2.f, "Undo across a save point did not become dirty");
	done(documents.ReplayInspectorEdit(registry, true));
	Expect(!document.Dirty() && position(secondId).x == 0.f, "Redo did not return to the save point");

	const auto savedRevision = document.Revision();
	setX(0.f, {});
	auto rejected = documents.BeginInspectorEdit(document, registry, {}, true);
	{
		auto serialized = Take(CreateGameObjectSerializedObject(object(firstId)));
		auto group = Take(SerializedObjectGroup::Create({serialized.get()}));
		Expect(!group.SetValue("/Fields/layer", "bad") || !group.Apply(), "Invalid Inspector field type was accepted");
	}
	documents.EndInspectorEdit(document, registry, std::move(rejected), {}, false);
	Expect(!document.Dirty() && document.Revision() == savedRevision, "No-op or rejected edit modified the document");

	changeReference(firstId, false, true);
	Expect(!document.Dirty() && !documents.CanReplayInspectorEdit(false) && !documents.SaveCurrent(),
	       "Reference preview could be saved or traversed by history");
	changeReference(secondId, false, false);
	Expect(!document.Dirty() && document.Revision() == savedRevision && documents.CanReplayInspectorEdit(false),
	       "Picker cancel invalidated history or dirtied the document");
	changeReference(firstId, false, true);
	changeReference(firstId, true, false);
	done(documents.ReplayInspectorEdit(registry, false));
	Expect(currentReference() == reference(secondId) && !document.Dirty(), "Picker undo restored a preview value");

	// Play only blocks the edit stack; a runtime Scene is a separate graph.
	documents.SetSaveBlocked(true);
	Scene runtime;
	const auto runtimeObject = Take(runtime.CreateGameObject("Play"));
	done(runtimeObject->SetName("Edited during Play"));
	Expect(!documents.CanReplayInspectorEdit(false) && !documents.CanReplayInspectorEdit(true) &&
	           !documents.ReplayInspectorEdit(registry, true) && currentReference() == reference(secondId),
	       "Play exposed or modified edit history");
	documents.SetSaveBlocked(false);
	done(documents.ReplayInspectorEdit(registry, true));
	Expect(currentReference() == reference(firstId), "Stopping Play lost edit history");

	auto structural = documents.BeginInspectorEdit(document, registry, {}, true);
	Take(currentDraft()->GetScene().CreateGameObject("Unsupported structure"));
	documents.EndInspectorEdit(document, registry, std::move(structural), {}, true);
	Expect(!documents.CanReplayInspectorEdit(false) && !documents.CanReplayInspectorEdit(true) && document.Dirty(),
	       "Structural edit did not invalidate Inspector history");
	setX(2.f, {});
	done(documents.ReplayInspectorEdit(registry, false));
	Expect(document.Dirty() && currentDraft()->GetScene().RootGameObjects().size() == 3,
	       "Undo crossed an untracked dirty baseline");
	setX(9.f, {});
	document.MarkDirty();
	Expect(!documents.CanReplayInspectorEdit(false), "A non-Inspector change did not invalidate history");
	done(documents.RequestClose());
	done(documents.ResolvePrompt(UnsavedChoice::Discard));
}

void TestPrefabInspectorHistory(Editor::EditorDocuments& documents, Editor::ProjectWorkspace& workspace)
{
	using namespace Editor;
	ComponentRegistry registry;
	done(RegisterBuiltinComponents(registry));
	done(workspace.SetRuntimeContentView(workspace.Index().Filesystem()));
	const auto prefabPath = Take(VirtualPath::Parse("prj:history.ursaprefab"));
	auto prefab = Take(NewSceneDocument(prefabPath, ResourceKind::Prefab, registry, documents.Session()));
	const auto prefabId = prefab->Id();
	const auto rootId = prefab->Payload<SceneDraft>()->GetPrefabAsset()->Root()->Id();
	done(documents.RequestOpen(std::move(prefab)));
	done(documents.SaveCurrent());
	auto& document = *documents.Current();
	auto capture = documents.BeginInspectorEdit(document, registry, {}, true);
	Expect(!capture.image.is_null(), "No Prefab before image");
	done(document.Payload<SceneDraft>()->GetPrefabAsset()->Root()->SetName("New prefab name"));
	documents.EndInspectorEdit(document, registry, std::move(capture), {}, true);
	Expect(documents.CanReplayInspectorEdit(false), "No history after detached Prefab rename");
	done(documents.ReplayInspectorEdit(registry, false));
	const auto restored = document.Payload<SceneDraft>();
	Expect(!document.Dirty() && restored->GetPrefabAsset()->Root()->Id() == rootId &&
	           Take(restored->GetPrefabAsset()->Root()->Name()) == "Prefab" &&
	           Take(Take(restored->PreviewGameObject(rootId))->Name()) == "Prefab",
	       "Prefab undo failed to restore detached identity and preview");
	Expect(documents.CanReplayInspectorEdit(true), "No redo after detached Prefab undo");
	done(documents.ReplayInspectorEdit(registry, true));
	done(documents.SaveCurrent());
	const auto originalPrefab = Take(workspace.Index().Filesystem().Read(prefabPath));

	const auto linkedPath = Take(VirtualPath::Parse("prj:linked-history.ursascene"));
	auto linked = Take(NewSceneDocument(linkedPath, ResourceKind::Scene, registry, documents.Session()));
	auto linkedDraft = linked->Payload<SceneDraft>();
	const auto instance = Take(linkedDraft->PlacePrefab(prefabId, {}, linkedPath, linked->Id()));
	const auto instanceRoot =
	    Take(ResourceId::Parse(linkedDraft->LinkedScene()->scopedIds.at(instance.ToString()).at(rootId.ToString())));
	done(documents.RequestOpen(std::move(linked)));
	done(documents.SaveCurrent());
	auto& linkedDocument = *documents.Current();
	const auto overrides = [&]()
	{ return linkedDocument.Payload<SceneDraft>()->LinkedScene()->document.at("instances").at(0).at("overrides"); };
	const auto inheritedOverrides = overrides();
	capture = documents.BeginInspectorEdit(linkedDocument, registry, {}, true);
	done(Take(linkedDraft->GetScene().GameObjectById(instanceRoot))->SetName("Instance only"));
	done(linkedDraft->SetInstanceProperty(instance, rootId, "/name", "Instance only"));
	documents.EndInspectorEdit(linkedDocument, registry, std::move(capture), {}, true);
	const auto editedOverrides = overrides();
	Expect(editedOverrides != inheritedOverrides, "Expected a Prefab instance override");
	done(documents.ReplayInspectorEdit(registry, false));
	Expect(!linkedDocument.Dirty() && overrides() == inheritedOverrides &&
	           Take(Take(linkedDocument.Payload<SceneDraft>()->GetScene().GameObjectById(instanceRoot))->Name()) ==
	               "New prefab name",
	       "Undo did not restore inherited value and exact Prefab overrides");
	done(documents.ReplayInspectorEdit(registry, true));
	Expect(overrides() == editedOverrides && Take(workspace.Index().Filesystem().Read(prefabPath)) == originalPrefab,
	       "Redo lost the instance override or changed the source Prefab");
	done(documents.RequestClose());
	done(documents.ResolvePrompt(UnsavedChoice::Discard));
}
} // namespace

int main()
{
	const auto root =
	    std::filesystem::current_path() / ("editor_documents_" + ToStdString(ResourceId::Generate().ToString()));
	const auto logPath = root.parent_path() / (root.filename().string() + ".log");
	try
	{
		std::filesystem::create_directories(root / "Assets");
		LogConfig config;
		config.filePath = logPath;
		config.level = LogLevel::Debug;
		done(LogSession::Initialize(root / "EditorDocumentsTests.exe", config));
		ConfigureEngineFileSystem(std::make_shared<VirtualFileSystem>(Take(OpenEngineFileSystem())));

		struct EngineFilesCleanup
		{
			~EngineFilesCleanup()
			{
				ConfigureEngineFileSystem({});
			}
		} engineFilesCleanup;

		const auto firstPath = root / "Assets" / "first.ursamat";
		const auto firstId = ResourceId::Generate();
		MaterialInstance original(MaterialType::Unlit);
		done(SaveMaterialResource(firstPath, firstId, original, {}));
		const std::string oldBytes = bytes(firstPath);
		auto workspace = Take(Editor::ProjectWorkspace::Open(root));
		auto documents = Take(Editor::EditorDocuments::Create(*workspace));
		auto edited = std::make_shared<MaterialInstance>(MaterialType::Unlit);
		done(edited->SetBaseColor({0.2f, 0.7f, 0.3f, 1.f}));
		bool failWrite = true;
		const Editor::DocumentWriter writer =
		    [edited, &failWrite](VirtualFileSystem& filesystem, const VirtualPath& path, ResourceId id)
		{
			if (failWrite)
			{
				return Result<void>::Failure("simulated material save failure");
			}
			return SaveMaterialResource(filesystem, path, id, *edited, {});
		};
		auto first = Take(Editor::EditorDocument::Create(ResourceKind::Material, firstId,
		                                                 Take(VirtualPath::Parse("prj:first.ursamat")), writer));
		done(documents->RequestOpen(std::move(first)));
		documents->Current()->MarkDirty();
		const auto secondId = ResourceId::Generate();
		auto makeSecond = [&]
		{
			return Take(Editor::EditorDocument::Create(
			    ResourceKind::Material, secondId, Take(VirtualPath::Parse("prj:second.ursamat")),
			    [edited](VirtualFileSystem& filesystem, const VirtualPath& path, ResourceId id)
			    { return SaveMaterialResource(filesystem, path, id, *edited, {}); }));
		};
		done(documents->RequestOpen(makeSecond()));
		Expect(documents->PromptPending(), "Switching a dirty document did not request a choice");
		done(documents->ResolvePrompt(Editor::UnsavedChoice::Cancel));
		Expect(documents->Current() && documents->Current()->Id() == firstId && documents->Current()->Dirty(),
		       "Cancel did not preserve the dirty document");
		done(documents->RequestClose());
		Expect(!documents->ResolvePrompt(Editor::UnsavedChoice::Save), "Failed save was accepted");
		Expect(documents->PromptPending() && documents->Current() && documents->Current()->Dirty(),
		       "Failed save dropped pending changes");
		Expect(bytes(firstPath) == oldBytes, "Failed save modified the existing file");
		Expect(bytes(logPath).find("simulated material save failure") != std::string::npos,
		       "Failed asset save did not record a diagnostic");
		failWrite = false;
		done(documents->ResolvePrompt(Editor::UnsavedChoice::Cancel));
		done(documents->SaveCurrent());
		Expect(!documents->Current()->Dirty() && documents->Current()->Id() == firstId,
		       "Successful save changed the ID or left the document dirty");
		Expect(static_cast<bool>(documents->Session().Index().Resolve(firstId)),
		       "Session was not refreshed after save");
		auto loaded = Take(LoadMaterialResource(firstPath, {}));
		Expect(loaded.id == firstId && loaded.material->Parameters().baseColor.green > 0.6f,
		       "Saved material did not reopen with edited values");
		documents->Current()->MarkDirty();
		done(documents->RequestOpen(makeSecond()));
		done(documents->ResolvePrompt(Editor::UnsavedChoice::Discard));
		Expect(documents->Current() && documents->Current()->Id() == secondId &&
		           !std::filesystem::exists(root / "Assets" / "second.ursamat"),
		       "Discard did not switch documents without writing the old one");
		done(documents->SaveCurrent());
		Expect(static_cast<bool>(documents->Session().Index().Resolve(secondId)), "New document ID was not indexed");
		const auto renamedPath = Take(VirtualPath::Parse("prj:renamed.ursamat"));
		done(documents->RenameCurrent(renamedPath));
		Expect(documents->Current()->Path() == renamedPath &&
		           documents->Session().Index().Resolve(secondId).value.path == renamedPath &&
		           !std::filesystem::exists(root / "Assets" / "second.ursamat"),
		       "Rename lost the stable resource ID or old path");
		const auto movedPath = Take(VirtualPath::Parse("prj:Moved/renamed.ursamat"));
		done(workspace->Database()->CreateFolder(Take(VirtualPath::Parse("prj:Moved"))));
		documents->Current()->MarkDirty();
		done(workspace->Database()->Move(renamedPath, movedPath));
		done(workspace->Refresh());
		done(documents->FollowMovedSource());
		Expect(documents->Current()->Path() == movedPath && documents->Current()->Dirty() &&
		           documents->Current()->Id() == secondId,
		       "Open dirty document did not follow its source GUID through a Project Move");
		done(documents->SaveCurrent());
		Expect(workspace->Index().Resolve(secondId).value.path == movedPath &&
		           !std::filesystem::exists(root / "Assets" / "renamed.ursamat"),
		       "Saving a moved dirty draft did not write to the GUID's new path");
		auto provider = std::make_shared<MemoryFileProvider>();
		done(provider->WriteAtomic("renamed.ursamat", Take(workspace->Index().Filesystem().Read(movedPath)), true));
		VirtualFileSystem readOnly;
		done(readOnly.MountProvider(projectScheme, provider, MountAccess::ReadOnly));
		auto readOnlyWorkspace = Take(Editor::ProjectWorkspace::FromFilesystem(root, readOnly));
		auto readOnlyDocuments = Take(Editor::EditorDocuments::Create(*readOnlyWorkspace));
		auto openedReadOnly =
		    Take(Editor::OpenMaterialDocument(renamedPath, readOnlyDocuments->Session(), *readOnlyWorkspace));
		done(readOnlyDocuments->RequestOpen(std::move(openedReadOnly)));
		readOnlyDocuments->Current()->MarkDirty();
		const auto before = Take(readOnly.Read(renamedPath));
		Expect(!readOnlyDocuments->SaveCurrent() && readOnlyDocuments->Current()->Dirty() &&
		           Take(readOnly.Read(renamedPath)) == before,
		       "Read-only save damaged content or discarded dirty state");
		TestInspectorHistory(*documents, *workspace);
		TestPrefabInspectorHistory(*documents, *workspace);
		Log::Shutdown();
		Expect(bytes(logPath).find("Saved asset") != std::string::npos,
		       "Successful asset save did not record its path");
		std::filesystem::remove_all(root);
		std::filesystem::remove(logPath);
		std::cout << "Editor document safety test passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		Log::Shutdown();
		std::filesystem::remove_all(root);
		std::filesystem::remove(logPath);
		std::cerr << error.what() << '\n';
		return 1;
	}
}
