#include <Application/EditorApplication.hpp>
#include <Core/StringInterop.hpp>
#include <Core/Log.hpp>
#include <Ui/EditorIcons.hpp>
#include <Assets/SceneDraft.hpp>
#include <Scripting/DotNet/DotNetHost.hpp>
#include <Assets/ExternalProjectImport.hpp>
#include <Assets/ModelImporter.hpp>
#include <Assets/TextureDraft.hpp>
#include <Assets/MaterialDraft.hpp>
#include <Mesh/Primitive.hpp>
#include <Scene/Lighting.hpp>
#include <Scene/RenderingComponents.hpp>
#include <ScriptableAssets/ScriptableAssetFile.hpp>
#include <Serialization/PrefabAsset.hpp>
#include <Inspector/SceneInspectorPanel.hpp>
#include <Vfs/AssetRoots.hpp>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

namespace Ursa::Editor
{
namespace
{
bool IsTextureSource(const VirtualPath& path)
{
	const auto dot = path.relative.rfind('.');
	if (dot == String::npos)
	{
		return false;
	}
	String extension = path.relative.substr(dot);
	for (char& character : extension)
	{
		if (character >= 'A' && character <= 'Z')
		{
			character = static_cast<char>(character - 'A' + 'a');
		}
	}
	return extension == ".png" || extension == ".jpg" || extension == ".jpeg";
}

bool IsModelSource(const VirtualPath& path)
{
	return ModelImporter::IsSupportedSource(path);
}

} // namespace

Result<void> EditorApplication::OpenEditorAsset(const VirtualPath& path)
{
	if (!workspace || !documents || !project || play.Active())
	{
		return Result<void>::Failure("Asset opening requires Stop mode and an open project");
	}
	if (assetInspectorPanel.HasModifiedSource())
	{
		auto next = selectionContext;
		next.beforeChange = {};
		next.SelectAsset(path);
		pendingImporterSelection = std::move(next);
		pendingSourceAsset = true;
		pendingImporterOpen = path;
		importerSelectionPopup = true;
		return {};
	}
	if (assetImporterInspector && assetImporterInspector->HasModified() &&
	    path != assetImporterInspector->SourcePath() && !selectionContext.SelectAsset(path))
	{
		pendingImporterOpen = path;
		return {};
	}
	auto kind = ResourceKindForPath(path);
	if (path.scheme == projectResourceScheme &&
	    ((kind && kind.value != ResourceKind::Scene) || IsTextureSource(path) || IsModelSource(path)))
	{
		projectBrowser.SelectAsset(path);
		selectionContext.SelectAsset(path);
		panels.showInspectorPanel = true;
	}
	Result<std::unique_ptr<EditorDocument>> opened =
	    Result<std::unique_ptr<EditorDocument>>::Failure("This asset has no editing document");
	if (kind && (kind.value == ResourceKind::Scene || kind.value == ResourceKind::Prefab))
	{
		opened =
		    OpenSceneDocument(path, kind.value, project->components, documents->Session(), project->editContextSetup);
	}
	else if (kind && kind.value == ResourceKind::Texture)
	{
		opened = OpenTextureDocument(path, workspace->Index());
	}
	else if (kind && kind.value == ResourceKind::Material)
	{
		opened = OpenMaterialDocument(path, documents->Session(), *workspace);
	}
	else if ((kind && kind.value == ResourceKind::Mesh) ||
	         PathFromUrsaString(path.relative).extension() == ".ursaasset")
	{
		projectBrowser.SelectAsset(path);
		selectionContext.SelectAsset(path);
		panels.showInspectorPanel = true;
		return {};
	}
	else if (IsTextureSource(path) && workspace->Database() && gui)
	{
		auto settings = TextureImporter::Settings(*workspace->Database(), path);
		if (!settings)
		{
			return Result<void>::Failure(settings.error);
		}
		auto view = TextureImportView::Open(path, settings.value);
		if (!view)
		{
			return Result<void>::Failure(view.error);
		}
		if (textureImportView)
		{
			textureImportView->Close(*gui);
		}
		textureImportView = std::move(view.value);
		auto preview = textureImportView->Reimport(*workspace->Database(), workspace->Importer(), device, *gui, true);
		if (!preview)
		{
			RequestAssetImport(path);
		}
		return preview;
	}
	else if (IsModelSource(path) && workspace->Database())
	{
		auto settings = ModelImporter::Settings(*workspace->Database(), path);
		if (!settings)
		{
			return Result<void>::Failure(settings.error);
		}
		auto view = ModelImportView::Open(path, settings.value);
		if (!view)
		{
			return Result<void>::Failure(view.error);
		}
		modelImportView = std::move(view.value);
		auto preview = modelImportView->Reimport(*workspace->Database(), workspace->Importer(), true);
		if (!preview)
		{
			RequestAssetImport(path);
		}
		return preview;
	}
	else if (path.relative.size() >= 11 && path.relative.substr(path.relative.size() - 11) == ".ursashader")
	{
		auto view = ShaderImportView::Open(workspace->Index().Filesystem(), path);
		if (!view)
		{
			return Result<void>::Failure(view.error);
		}
		shaderImportView = std::move(view.value);
		return {};
	}
	else if (path.scheme == projectResourceScheme && workspace->Database())
	{
		const auto metadata = workspace->Database()->Metadata(path);
		const auto importer = workspace->ImportRuleDescriptions()->FindImporter(
		    PathToUrsaString(PathFromUrsaString(path.relative).extension()));
		if ((metadata && metadata.value.importer.find("script:") == 0) || (importer && importer.value->scriptType))
		{
			projectBrowser.SelectAsset(path);
			selectionContext.SelectAsset(path);
			panels.showInspectorPanel = true;
			return {};
		}
	}
	if (!opened)
	{
		return Result<void>::Failure(opened.error);
	}
	return documents->RequestOpen(std::move(opened.value));
}

Result<void> EditorApplication::OpenProjectBrowserAsset(const ProjectBrowserEntry& asset)
{
	if (!workspace || !documents || asset.folder)
	{
		return Result<void>::Failure("Project asset cannot be opened in the current workspace");
	}
	if (!selectionContext.SelectAsset(asset.path))
	{
		pendingImporterOpen = asset.path;
		return {};
	}
	projectBrowser.SelectAsset(asset.path);
	if (PathFromUrsaString(asset.path.relative).extension() == ".cs")
	{
		return OpenCSharpProject(asset.path);
	}
	const auto openDocument = [&](Result<std::unique_ptr<EditorDocument>> opened) -> Result<void>
	{
		if (!opened)
		{
			return Result<void>::Failure(opened.error);
		}
		return documents->RequestOpen(std::move(opened.value));
	};
	if (asset.kind)
	{
		switch (*asset.kind)
		{
			case ResourceKind::Texture:
				return openDocument(OpenTextureDocument(asset.path, workspace->Index()));
			case ResourceKind::Material:
				return openDocument(OpenMaterialDocument(asset.path, documents->Session(), *workspace));
			case ResourceKind::Scene:
			case ResourceKind::Prefab:
				return openDocument(OpenSceneDocument(asset.path, *asset.kind, project->components,
				                                      documents->Session(), project->editContextSetup));
			case ResourceKind::Shader:
			{
				auto opened = ShaderImportView::Open(workspace->Index().Filesystem(), asset.path);
				if (!opened)
				{
					return Result<void>::Failure(opened.error);
				}
				shaderImportView = std::move(opened.value);
				return {};
			}
		}
	}
	if (PathFromUrsaString(asset.path.relative).extension() == ".ursaasset")
	{
		return {};
	}
	if (IsTextureSource(asset.path) && workspace->Database())
	{
		auto settings = TextureImporter::Settings(*workspace->Database(), asset.path);
		auto opened = settings ? TextureImportView::Open(asset.path, settings.value)
		                       : Result<std::unique_ptr<TextureImportView>>::Failure(settings.error);
		if (!opened)
		{
			return Result<void>::Failure(opened.error);
		}
		if (textureImportView && gui)
		{
			textureImportView->Close(*gui);
		}
		textureImportView = std::move(opened.value);
		auto preview = textureImportView->Reimport(*workspace->Database(), workspace->Importer(), device, *gui, true);
		if (!preview)
		{
			RequestAssetImport(asset.path);
		}
		return preview;
	}
	if (IsModelSource(asset.path) && workspace->Database())
	{
		auto settings = ModelImporter::Settings(*workspace->Database(), asset.path);
		auto opened = settings ? ModelImportView::Open(asset.path, settings.value)
		                       : Result<std::unique_ptr<ModelImportView>>::Failure(settings.error);
		if (!opened)
		{
			return Result<void>::Failure(opened.error);
		}
		modelImportView = std::move(opened.value);
		auto preview = modelImportView->Reimport(*workspace->Database(), workspace->Importer(), true);
		if (!preview)
		{
			RequestAssetImport(asset.path);
		}
		return preview;
	}
	return Result<void>::Failure("No editor is registered for " + asset.path.ToString());
}

Result<void> EditorApplication::RenameProjectAsset(const VirtualPath& source, const VirtualPath& destination)
{
	if (!workspace || !workspace->Database())
	{
		return Result<void>::Failure("Project AssetDatabase is unavailable");
	}
	Result<void> renamed = workspace->Database()->Move(source, destination);
	if (!renamed)
	{
		return renamed;
	}
	RequestAssetImport();
	auto refreshed = workspace->Refresh();
	if (!refreshed)
	{
		return refreshed;
	}
	if (documents)
	{
		refreshed = documents->FollowMovedSource();
		if (!refreshed)
		{
			return refreshed;
		}
	}
	refreshed = projectBrowser.Refresh(*workspace);
	if (!refreshed)
	{
		return refreshed;
	}
	projectBrowser.SelectAsset(destination);
	selectionContext.SelectAsset(destination);
	return {};
}

Result<void> EditorApplication::ImportExternalProjectFiles(const Vector<String>& paths, const String& destinationFolder)
{
	if (!workspace || !workspace->Database() || play.Active() || paths.empty())
	{
		return Result<void>::Failure("Drop files into Project after opening a project and stopping Play mode");
	}
	return Ursa::Editor::ImportExternalProjectFiles(*workspace, projectBrowser, selectionContext, paths,
	                                                destinationFolder, [this] { RequestAssetImport(); });
}

Result<void> EditorApplication::CreateProjectAsset(ResourceKind kind, MaterialType materialType,
                                                   const String& requestedPath)
{
	if (!documents || !workspace || play.Active())
	{
		return Result<void>::Failure("Create an asset after opening a project and stopping Play mode");
	}
	String relativePath = requestedPath;
	if (relativePath.empty())
	{
		const char* filename = kind == ResourceKind::Scene     ? "NewScene.ursascene"
		                       : kind == ResourceKind::Prefab  ? "NewPrefab.ursaprefab"
		                       : kind == ResourceKind::Texture ? "NewTexture.ursatex"
		                                                       : "NewMaterial.ursamat";
		relativePath =
		    projectBrowser.CurrentFolder().empty() ? String(filename) : projectBrowser.CurrentFolder() + "/" + filename;
	}
	auto path = ProjectAssetPath(relativePath.c_str());
	if (!path)
	{
		return Result<void>::Failure(path.error);
	}
	Result<std::unique_ptr<EditorDocument>> created =
	    Result<std::unique_ptr<EditorDocument>>::Failure("Unsupported Project asset kind");
	if (kind == ResourceKind::Scene || kind == ResourceKind::Prefab)
	{
		created =
		    NewSceneDocument(path.value, kind, project->components, documents->Session(), project->editContextSetup);
	}
	else if (kind == ResourceKind::Texture)
	{
		created = NewTextureDocument(path.value);
	}
	else if (kind == ResourceKind::Material)
	{
		created = NewMaterialDocument(path.value, materialType, *workspace);
	}
	if (!created)
	{
		return Result<void>::Failure(created.error);
	}
	auto opened = documents->RequestOpen(std::move(created.value));
	return opened ? Result<void>{} : opened;
}

Result<void> EditorApplication::ExportScenePrefabs(const EditorDragSession& session, const String& destinationFolder)
{
	if (!documents || !documents->Current() || !workspace || !workspace->Database() || play.Active() ||
	    session.sources.empty())
	{
		return Result<void>::Failure("Export Scene objects to Prefabs after opening a Scene and stopping Play mode");
	}
	auto* document = documents->Current();
	auto draft = document->Payload<SceneDraft>();
	if (!draft || draft->Kind() != ResourceKind::Scene)
	{
		return Result<void>::Failure("Only objects from an editable Scene can be exported as Prefabs");
	}
	Scene& scene = draft->GetScene();
	Vector<GameObject::Ptr> selected;
	Set<String> selectedIds;
	for (const auto& source : session.sources)
	{
		const auto& identity = source.identity;
		if (identity.kind != EditorSelectionKind::GameObject || identity.documentId != document->Id() ||
		    identity.IsMissing())
		{
			return Result<void>::Failure("Prefab export requires GameObjects from the active Scene");
		}
		auto object = scene.GameObjectById(identity.objectId);
		if (!object)
		{
			return Result<void>::Failure(object.error);
		}
		if (selectedIds.insert(identity.objectId.ToString()).second)
		{
			selected.push_back(object.value);
		}
	}
	Vector<GameObject::Ptr> roots;
	for (const auto& object : selected)
	{
		auto parent = scene.ParentOf(object);
		if (!parent)
		{
			return Result<void>::Failure(parent.error);
		}
		bool covered = false;
		while (parent.value)
		{
			if (selectedIds.count(parent.value->Id().ToString()))
			{
				covered = true;
				break;
			}
			parent = scene.ParentOf(parent.value);
			if (!parent)
			{
				return Result<void>::Failure(parent.error);
			}
		}
		if (!covered)
		{
			roots.push_back(object);
		}
	}
	if (roots.empty())
	{
		return Result<void>::Failure("The Scene selection contains no outermost GameObjects to export");
	}

	struct PendingPrefab
	{
		VirtualPath path;
		GameObject::Ptr root;
		ResourceId id;
		PrefabAsset asset;
	};

	Vector<PendingPrefab> pending;
	Set<String> names;
	auto& filesystem = workspace->Database()->Filesystem();
	const auto cleanup = [&]
	{
		for (const auto& item : pending)
		{
			(void)filesystem.Remove(item.path);
			(void)filesystem.Remove(VirtualPath{item.path.scheme, item.path.relative + ".meta"});
		}
		(void)workspace->Refresh();
		(void)projectBrowser.Refresh(*workspace);
	};
	for (const auto& root : roots)
	{
		auto nameResult = root->Name();
		if (!nameResult)
		{
			return Result<void>::Failure(nameResult.error);
		}
		String base = nameResult.value;
		for (auto& ch : base)
		{
			if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' ||
			    ch == '|')
			{
				ch = '_';
			}
		}
		if (base.empty() || base == "." || base == "..")
		{
			base = "GameObject";
		}
		for (UInt32 suffix = 1;; ++suffix)
		{
			const String stem = suffix == 1 ? base : base + " " + ToUrsaString(std::to_string(suffix));
			const String relative =
			    destinationFolder.empty() ? stem + ".ursaprefab" : destinationFolder + "/" + stem + ".ursaprefab";
			if (names.count(relative))
			{
				continue;
			}
			auto path = ProjectAssetPath(relative.c_str());
			if (!path)
			{
				return Result<void>::Failure(path.error);
			}
			auto exists = filesystem.Exists(path.value);
			if (!exists)
			{
				return Result<void>::Failure(exists.error);
			}
			if (exists.value)
			{
				continue;
			}
			auto sidecarExists = filesystem.Exists(VirtualPath{path.value.scheme, path.value.relative + ".meta"});
			if (!sidecarExists)
			{
				return Result<void>::Failure(sidecarExists.error);
			}
			if (sidecarExists.value)
			{
				return Result<void>::Failure("Cannot export over an orphaned Project metadata file: " + relative);
			}
			auto writable = filesystem.CheckWritable(path.value);
			if (!writable)
			{
				return Result<void>::Failure(writable.error);
			}
			names.insert(relative);
			pending.push_back({path.value, root, {}, {}});
			break;
		}
	}
	for (const auto& item : pending)
	{
		auto placeholder = filesystem.WriteAtomic(item.path, {});
		if (!placeholder)
		{
			cleanup();
			return placeholder;
		}
	}
	auto refreshed = workspace->Refresh();
	if (!refreshed)
	{
		cleanup();
		return refreshed;
	}
	for (auto& item : pending)
	{
		auto metadata = workspace->Database()->Metadata(item.path);
		if (!metadata)
		{
			cleanup();
			return Result<void>::Failure(metadata.error);
		}
		item.id = metadata.value.guid;
		ComponentLoadContext context(documents->Session());
		if (draft->ContextSetup())
		{
			auto setup = draft->ContextSetup()(context);
			if (!setup)
			{
				cleanup();
				return setup;
			}
		}
		const MaterialIdResolver materialId = [this](const std::shared_ptr<MaterialInstance>& material)
		{ return documents->Session().IdentifyMaterial(material); };
		auto captured = CapturePrefabAsset(item.id, scene, item.root, project->components, context, materialId);
		if (!captured)
		{
			cleanup();
			return Result<void>::Failure("Cannot export '" + item.path.relative + "': " + captured.error);
		}
		Scene detached;
		auto detachedRoot = captured.value.Instantiate(detached, project->components, context, materialId);
		if (!detachedRoot)
		{
			cleanup();
			return Result<void>::Failure("Cannot remap '" + item.path.relative + "': " + detachedRoot.error);
		}
		auto remapped =
		    CapturePrefabAsset(item.id, detached, detachedRoot.value, project->components, context, materialId);
		if (!remapped)
		{
			cleanup();
			return Result<void>::Failure("Cannot preserve references in '" + item.path.relative +
			                             "': " + remapped.error);
		}
		item.asset = std::move(remapped.value);
	}
	for (const auto& item : pending)
	{
		auto saved = SavePrefabAssetResource(filesystem, item.path, item.asset, project->components,
		                                     [this](const std::shared_ptr<MaterialInstance>& material)
		                                     { return documents->Session().IdentifyMaterial(material); });
		if (!saved)
		{
			cleanup();
			return Result<void>::Failure("Cannot write '" + item.path.relative + "': " + saved.error);
		}
	}
	refreshed = workspace->Refresh();
	if (!refreshed)
	{
		cleanup();
		return refreshed;
	}
	auto browserRefresh = projectBrowser.Refresh(*workspace);
	if (!browserRefresh)
	{
		cleanup();
		return browserRefresh;
	}
	auto first = workspace->Database()->Metadata(pending.front().path);
	if (first)
	{
		projectBrowser.SelectAsset(pending.front().path);
		selectionContext.SelectAsset(pending.front().path, 0, {}, first.value.guid);
		hierarchy.ClearSelection();
	}
	return {};
}

Result<void> EditorApplication::CreateProjectScriptableAsset(const ScriptTypeDescriptor& type,
                                                             const String& requestedName)
{
	if (!workspace || !workspace->Database() || play.Active() || type.group != ScriptAssemblyGroup::Game ||
	    type.kind != ScriptTypeKind::ScriptableObject || type.sourceGuid == ResourceId{} || type.localFileId == 0 ||
	    type.scriptType.empty() || type.version == 0 || type.createAssetMenuName.empty() || requestedName.empty())
	{
		return Result<void>::Failure("The selected CreateAssetMenu type is no longer valid");
	}
	if (std::any_of(type.fields.begin(), type.fields.end(),
	                [](const ScriptFieldTypeDescriptor& field)
	                {
		                return field.kind == "Unsupported" ||
		                       ((field.kind == "Array" || field.kind == "List") && field.elementKind == "Unsupported");
	                }))
	{
		return Result<void>::Failure("CreateAssetMenu type contains fields that cannot be serialized: " +
		                             type.clrTypeName);
	}
	String fileName = requestedName;
	if (PathFromUrsaString(fileName).extension() != ".ursaasset")
	{
		fileName += ".ursaasset";
	}
	const String relativePath =
	    projectBrowser.CurrentFolder().empty() ? fileName : projectBrowser.CurrentFolder() + "/" + fileName;
	auto path = ProjectAssetPath(relativePath.c_str());
	if (!path)
	{
		return Result<void>::Failure(path.error);
	}
	VirtualFileSystem& filesystem = workspace->Database()->Filesystem();
	auto exists = filesystem.Exists(path.value);
	if (!exists)
	{
		return Result<void>::Failure(exists.error);
	}
	if (exists.value)
	{
		return Result<void>::Failure("Project asset already exists: " + path.value.ToString());
	}
	if (!filesystem.CheckWritable(path.value))
	{
		return Result<void>::Failure("Project asset folder is read-only: " + path.value.ToString());
	}
	const auto removeIncompleteAsset = [&]()
	{
		(void)filesystem.Remove(path.value);
		(void)filesystem.Remove(VirtualPath::Parse(path.value.ToString() + ".meta").value);
		(void)workspace->Database()->Refresh();
	};
	auto placeholder = filesystem.WriteAtomic(path.value, {});
	if (!placeholder)
	{
		return placeholder;
	}
	auto refreshed = workspace->Database()->Refresh();
	if (!refreshed)
	{
		removeIncompleteAsset();
		return refreshed;
	}
	auto metadata = workspace->Database()->Metadata(path.value);
	if (!metadata)
	{
		removeIncompleteAsset();
		return Result<void>::Failure(metadata.error);
	}
	auto asset = CreateScriptableAssetWithDefaults(metadata.value.guid, type);
	if (!asset)
	{
		removeIncompleteAsset();
		return Result<void>::Failure(asset.error);
	}
	auto saved = SaveScriptableAssetSource(filesystem, path.value, asset.value);
	if (!saved)
	{
		removeIncompleteAsset();
		return saved;
	}
	refreshed = workspace->Database()->Refresh();
	if (!refreshed)
	{
		removeIncompleteAsset();
		return refreshed;
	}
	RequestAssetImport(path.value, true);
	auto browserRefresh = projectBrowser.Refresh(*workspace);
	if (!browserRefresh)
	{
		return browserRefresh;
	}
	projectBrowser.SelectAsset(path.value);
	selectionContext.SelectAsset(path.value);
	return {};
}

Result<void> EditorApplication::CreateProjectFolder(const String& requestedName)
{
	if (!workspace || !workspace->Database() || play.Active())
	{
		return Result<void>::Failure("Create a folder after opening a project and stopping Play mode");
	}
	String folderName = requestedName.empty() ? String(folderNameInput.data()) : requestedName;
	if (folderName.empty())
	{
		folderName = "New Folder";
	}
	if (folderName.find('/') == String::npos && !projectBrowser.CurrentFolder().empty())
	{
		folderName = projectBrowser.CurrentFolder() + "/" + folderName;
	}
	auto path = ProjectAssetPath(folderName.c_str());
	if (!path)
	{
		return Result<void>::Failure(path.error);
	}
	auto created = workspace->Database()->CreateFolder(path.value);
	if (!created)
	{
		return created;
	}
	RequestAssetImport();
	auto refreshed = workspace->Refresh();
	if (!refreshed)
	{
		return refreshed;
	}
	return projectBrowser.Refresh(*workspace);
}

Result<VirtualPath> EditorApplication::ProjectAssetPath(const char* input)
{
	const String name = ToUrsaString(std::string(input));
	if (name.empty())
	{
		return Result<VirtualPath>::Failure("Enter an asset path such as Snake/Level.ursascene");
	}
	return VirtualPath::Parse(String(projectResourceScheme) + ":" + name);
}

void EditorApplication::DrawProjectBrowser()
{
	if (!workspace || !panels.showProjectPanel)
	{
		pendingProjectBrowserFileDrops.clear();
	}
	if (workspace && panels.showProjectPanel)
	{
		Vector<std::pair<EditorDragSession, String>> pendingScenePrefabExports;
		ProjectBrowserActions actions;
		actions.refresh = [this]()
		{
			RequestAssetImport();
			auto refreshed = workspace->Refresh();
			if (refreshed)
			{
				refreshed = projectBrowser.Refresh(*workspace);
			}
			if (refreshed)
			{
				projectBrowser.ReconcileSelection(selectionContext);
			}
			return refreshed;
		};
		actions.createFolder = [this](const String& name) { return CreateProjectFolder(name); };
		actions.createAsset = [this](ResourceKind kind, MaterialType materialType, const String& name)
		{ return CreateProjectAsset(kind, materialType, name); };
		actions.scriptableAssetTypes = scriptBuildService ? &scriptBuildService->ScriptTypes() : nullptr;
		actions.createScriptableAsset = [this](const ScriptTypeDescriptor& type, const String& name)
		{ return CreateProjectScriptableAsset(type, name); };
		actions.renameAsset = [this](const VirtualPath& source, const VirtualPath& destination)
		{ return RenameProjectAsset(source, destination); };
		actions.takeExternalFileDrops = [this]()
		{
			Vector<ProjectBrowserFileDrop> drops = std::move(pendingProjectBrowserFileDrops);
			pendingProjectBrowserFileDrops.clear();
			return drops;
		};
		actions.importExternalFiles = [this](const Vector<String>& paths, const String& destinationFolder)
		{ return ImportExternalProjectFiles(paths, destinationFolder); };
		actions.reimportAssets = [this](const Vector<VirtualPath>& sources)
		{
			if (!workspace || play.Active() || sources.empty())
			{
				return Result<void>::Failure("Reimport project assets after opening a project and stopping Play mode");
			}
			RequestAssetReimport(sources);
			return Result<void>{};
		};
		actions.duplicateAssets = [this](const Vector<VirtualPath>& sources)
		{
			if (!workspace || !workspace->Database() || play.Active() || sources.empty())
			{
				return Result<Vector<VirtualPath>>::Failure(
				    "Duplicate project assets after opening a project and stopping Play mode");
			}
			auto* database = workspace->Database();
			Vector<VirtualPath> destinations;
			Set<String> reserved;
			for (const VirtualPath& source : sources)
			{
				auto metadata = database->Metadata(source);
				if (!metadata || source.scheme != database->SourceScheme())
				{
					return Result<Vector<VirtualPath>>::Failure(
					    metadata ? "Only project source assets can be duplicated" : metadata.error);
				}
				auto writable = database->Filesystem().CheckWritable(source);
				if (!writable)
				{
					return Result<Vector<VirtualPath>>::Failure(writable.error);
				}
				const Size slash = source.relative.rfind('/');
				const String parent = slash == String::npos ? String{} : source.relative.substr(0, slash + 1);
				const String filename = source.relative.substr(slash == String::npos ? 0 : slash + 1);
				Size dot = filename.rfind('.');
				if (metadata.value.folder || dot == 0 || dot == String::npos)
				{
					dot = filename.size();
				}
				const String stem = filename.substr(0, dot);
				const String extension = filename.substr(dot);
				VirtualPath destination;
				bool found = false;
				for (UInt32 suffix = 1; suffix < 10000; ++suffix)
				{
					const String suffixText = std::to_string(suffix).c_str();
					auto candidate =
					    VirtualPath::Parse(source.scheme + ":" + parent + stem + " " + suffixText + extension);
					if (!candidate)
					{
						return Result<Vector<VirtualPath>>::Failure(candidate.error);
					}
					const String identity = candidate.value.ToString();
					if (reserved.find(identity) != reserved.end())
					{
						continue;
					}
					auto exists = database->Filesystem().Exists(candidate.value);
					auto sidecar = VirtualPath::Parse(candidate.value.ToString() + ".meta");
					auto sidecarExists =
					    sidecar ? database->Filesystem().Exists(sidecar.value) : Result<bool>::Failure(sidecar.error);
					if (!exists || !sidecarExists)
					{
						return Result<Vector<VirtualPath>>::Failure(!exists ? exists.error : sidecarExists.error);
					}
					if (!exists.value && !sidecarExists.value)
					{
						destination = std::move(candidate.value);
						reserved.insert(identity);
						found = true;
						break;
					}
				}
				if (!found)
				{
					return Result<Vector<VirtualPath>>::Failure("Could not find a free duplicate name for " +
					                                            source.ToString());
				}
				auto copied = database->Copy(source, destination);
				if (!copied)
				{
					return Result<Vector<VirtualPath>>::Failure(copied.error);
				}
				destinations.push_back(std::move(destination));
			}
			auto refreshed = workspace->Refresh();
			if (!refreshed)
			{
				return Result<Vector<VirtualPath>>::Failure(refreshed.error);
			}
			RequestAssetImport();
			return Result<Vector<VirtualPath>>::Success(std::move(destinations));
		};
		actions.pasteAssets = [this](const Vector<VirtualPath>& sources, const String& destinationFolder, bool move)
		{
			if (!workspace || !workspace->Database() || play.Active() || sources.empty())
			{
				return Result<Vector<VirtualPath>>::Failure(
				    "Paste project assets after opening a project and stopping Play mode");
			}
			auto* database = workspace->Database();
			if (!destinationFolder.empty())
			{
				auto folder = VirtualPath::Parse(database->SourceScheme() + ":" + destinationFolder);
				auto metadata =
				    folder ? database->Metadata(folder.value) : Result<AssetMetadata>::Failure(folder.error);
				if (!metadata || !metadata.value.folder)
				{
					return Result<Vector<VirtualPath>>::Failure(metadata ? "Paste target is not a project folder"
					                                                     : metadata.error);
				}
			}
			Vector<VirtualPath> destinations;
			Vector<AssetMoveRequest> moves;
			Set<String> reserved;
			for (const VirtualPath& source : sources)
			{
				auto metadata = database->Metadata(source);
				if (!metadata || source.scheme != database->SourceScheme())
				{
					return Result<Vector<VirtualPath>>::Failure(metadata ? "Only project source assets can be pasted"
					                                                     : metadata.error);
				}
				auto writable = database->Filesystem().CheckWritable(source);
				if (!writable)
				{
					return Result<Vector<VirtualPath>>::Failure(writable.error);
				}
				if (move && metadata.value.folder &&
				    (destinationFolder == source.relative ||
				     (destinationFolder.size() > source.relative.size() &&
				      destinationFolder.compare(0, source.relative.size(), source.relative) == 0 &&
				      destinationFolder[source.relative.size()] == '/')))
				{
					return Result<Vector<VirtualPath>>::Failure(
					    "Cannot move a folder into itself or one of its descendants");
				}
				const Size slash = source.relative.rfind('/');
				const String filename = source.relative.substr(slash == String::npos ? 0 : slash + 1);
				const String parent = destinationFolder.empty() ? String{} : destinationFolder + "/";
				String candidateName = filename;
				VirtualPath destination;
				bool found = false;
				for (UInt32 suffix = 0; suffix < 10000; ++suffix)
				{
					if (!move && suffix > 0)
					{
						Size dot = filename.rfind('.');
						if (metadata.value.folder || dot == 0 || dot == String::npos)
						{
							dot = filename.size();
						}
						candidateName =
						    filename.substr(0, dot) + " " + std::to_string(suffix).c_str() + filename.substr(dot);
					}
					const String relative = parent + candidateName;
					if (move && relative == source.relative)
					{
						return Result<Vector<VirtualPath>>::Failure("Paste target is the asset's current location");
					}
					if (reserved.find(relative) != reserved.end())
					{
						if (move)
						{
							return Result<Vector<VirtualPath>>::Failure(
							    "Multiple cut assets have the same name in the target folder");
						}
						continue;
					}
					auto parsed = VirtualPath::Parse(source.scheme + ":" + relative);
					if (!parsed)
					{
						return Result<Vector<VirtualPath>>::Failure(parsed.error);
					}
					auto exists = database->Filesystem().Exists(parsed.value);
					auto sidecar = VirtualPath::Parse(parsed.value.ToString() + ".meta");
					auto sidecarExists =
					    sidecar ? database->Filesystem().Exists(sidecar.value) : Result<bool>::Failure(sidecar.error);
					if (!exists || !sidecarExists)
					{
						return Result<Vector<VirtualPath>>::Failure(!exists ? exists.error : sidecarExists.error);
					}
					if (move ? (!exists.value && !sidecarExists.value) : (!exists.value && !sidecarExists.value))
					{
						destination = std::move(parsed.value);
						reserved.insert(relative);
						found = true;
						break;
					}
					if (move)
					{
						return Result<Vector<VirtualPath>>::Failure("Move target already exists: " + relative);
					}
				}
				if (!found)
				{
					return Result<Vector<VirtualPath>>::Failure("Could not find an available paste name for " +
					                                            source.ToString());
				}
				destinations.push_back(destination);
				if (move)
				{
					moves.push_back({source, destination});
				}
			}
			if (move)
			{
				auto moved = database->MoveBatch(moves);
				if (!moved)
				{
					return Result<Vector<VirtualPath>>::Failure(moved.error);
				}
			}
			else
			{
				Vector<VirtualPath> copied;
				for (Size index = 0; index < sources.size(); ++index)
				{
					auto result = database->Copy(sources[index], destinations[index]);
					if (!result)
					{
						if (!copied.empty())
						{
							auto rollback = database->RemoveBatch(copied);
							return Result<Vector<VirtualPath>>::Failure(
							    result.error + (rollback ? String{} : " (rollback failed: " + rollback.error + ")"));
						}
						return Result<Vector<VirtualPath>>::Failure(result.error);
					}
					copied.push_back(destinations[index]);
				}
			}
			auto refreshed = workspace->Refresh();
			if (!refreshed)
			{
				return Result<Vector<VirtualPath>>::Failure(refreshed.error);
			}
			if (move && documents)
			{
				refreshed = documents->FollowMovedSource();
				if (!refreshed)
				{
					return Result<Vector<VirtualPath>>::Failure(refreshed.error);
				}
			}
			RequestAssetImport();
			return Result<Vector<VirtualPath>>::Success(std::move(destinations));
		};
		actions.moveAssets = [this](const Vector<AssetMoveRequest>& moves)
		{
			if (!workspace || !workspace->Database() || play.Active())
			{
				return Result<void>::Failure("Move project assets after opening a project and stopping Play mode");
			}
			auto moved = workspace->Database()->MoveBatch(moves);
			if (!moved)
			{
				return moved;
			}
			auto refreshed = workspace->Refresh();
			if (!refreshed)
			{
				return refreshed;
			}
			if (documents)
			{
				refreshed = documents->FollowMovedSource();
				if (!refreshed)
				{
					return refreshed;
				}
			}
			RequestAssetImport();
			return Result<void>{};
		};
		actions.deleteAssets = [this](const Vector<VirtualPath>& paths)
		{
			if (!workspace || !workspace->Database() || play.Active())
			{
				return Result<void>::Failure("Delete project assets after opening a project and stopping Play mode");
			}
			if (documents && documents->PromptPending())
			{
				return Result<void>::Failure("Resolve the current document prompt before deleting Project assets");
			}
			const auto* current = documents ? documents->Current() : nullptr;
			bool containsCurrentDocument = false;
			if (current)
			{
				for (const VirtualPath& path : paths)
				{
					auto metadata = workspace->Database()->Metadata(path);
					if (current->Path() == path ||
					    (metadata && metadata.value.folder && current->Path().scheme == path.scheme &&
					     current->Path().relative.size() > path.relative.size() &&
					     current->Path().relative.compare(0, path.relative.size(), path.relative) == 0 &&
					     current->Path().relative[path.relative.size()] == '/'))
					{
						containsCurrentDocument = true;
						break;
					}
				}
			}
			if (containsCurrentDocument && documents->Current()->Dirty())
			{
				auto requested = documents->RequestClose();
				return Result<void>::Failure(
				    requested ? "Choose Save, Discard, or Cancel for the open document, then confirm Delete"
				              : requested.error);
			}
			auto removed = workspace->Database()->RemoveBatch(paths);
			if (!removed)
			{
				return removed;
			}
			if (containsCurrentDocument && documents->Current())
			{
				auto closed = documents->RequestClose();
				if (!closed)
				{
					return closed;
				}
			}
			auto refreshed = workspace->Refresh();
			if (!refreshed)
			{
				return refreshed;
			}
			RequestAssetImport();
			refreshed = projectBrowser.Refresh(*workspace);
			if (!refreshed)
			{
				return refreshed;
			}
			selectionContext.Clear();
			hierarchy.ClearSelection();
			return Result<void>{};
		};
		actions.openAsset = [this](const ProjectBrowserEntry& asset) { return OpenProjectBrowserAsset(asset); };
		actions.exportScenePrefabs =
		    [&pendingScenePrefabExports](const EditorDragSession& session, const String& folder)
		{
			pendingScenePrefabExports.emplace_back(session, folder);
			return Result<void>{};
		};
		const EditorHierarchy::InputAction projectInputAction = [this](UInt32 state) -> Result<UInt32>
		{
			if (!managedHost || !editingScriptSession || managedHost->IsSessionFaulted())
			{
				return Result<UInt32>::Failure("Managed Editor environment is unavailable");
			}
			ManagedEditorContext context;
			context.document = documents ? documents->Current() : nullptr;
			context.documents = documents.get();
			context.workspace = workspace.get();
			context.editorInputState = state;
			auto invoked = InvokeManagedEditorExtension(*managedHost, editingScriptSession, "editor-input", context);
			if (!invoked)
			{
				return Result<UInt32>::Failure(invoked.error);
			}
			if (!invoked.value)
			{
				return Result<UInt32>::Failure("Managed Editor input handler is unavailable");
			}
			return Result<UInt32>::Success(context.editorInputCommand);
		};
		auto drawn =
		    projectBrowserPanel.Draw(*workspace, projectBrowser, selectionContext, hierarchy, panels.showProjectPanel,
		                             play.Active(), workspaceError, actions, projectInputAction);
		if (!drawn)
		{
			workspaceError = drawn.error;
		}
		else
		{
			for (const auto& [session, folder] : pendingScenePrefabExports)
			{
				auto exported = ExportScenePrefabs(session, folder);
				if (!exported)
				{
					workspaceError = exported.error;
				}
			}
		}
	}
	else if (panels.showProjectPanel)
	{
		ImGui::Begin("Project", &panels.showProjectPanel);
		ImGui::TextDisabled("Open a project to browse its Assets folder.");
		ImGui::End();
	}
}
} // namespace Ursa::Editor
