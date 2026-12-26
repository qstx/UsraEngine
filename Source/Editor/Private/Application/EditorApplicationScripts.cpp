#include <Application/EditorApplication.hpp>
#include <Inspector/ReferencePicker.hpp>
#include <Rendering/Pipeline/GraphicsSettings.hpp>
#include <Core/StringInterop.hpp>
#include <Core/Log.hpp>
#include <Ui/EditorIcons.hpp>
#include <Assets/SceneDraft.hpp>
#include <Application/EditorManagedSessions.hpp>
#include <Scripting/ScriptBehaviourComponent.hpp>
#include <Ui/ImGuiInspectorUI.hpp>
#include <Ui/InspectorLayout.hpp>
#include <Inspector/SceneInspectorPanel.hpp>
#include <Scene/RenderingComponents.hpp>
#include <Vfs/AssetRoots.hpp>
#include <nlohmann/json.hpp>

namespace Ursa::Editor
{
void EditorApplication::FinishScriptJobs()
{
	if (scriptIdeJob.valid())
	{
		scriptIdeJob.wait();
		scriptIdeJob = {};
	}
	if (scriptEditorJob.valid())
	{
		scriptEditorJob.wait();
		scriptEditorJob = {};
	}
	if (scriptEditorDiscoveryJob.valid())
	{
		scriptEditorDiscoveryJob.wait();
		scriptEditorDiscoveryJob = {};
	}
	if (scriptCheckJob.valid())
	{
		scriptCheckJob.wait();
		scriptCheckJob = {};
	}
	if (scriptBuildJob.valid())
	{
		scriptBuildJob.wait();
		scriptBuildJob = {};
	}
}

Result<void> EditorApplication::EnsureManagedHost()
{
	if (managedHost)
	{
		return managedHost->IsSessionFaulted() ? Result<void>::Failure("脚本环境卸载失败，请重启编辑器")
		                                       : Result<void>{};
	}
	if (!workspace)
	{
		return Result<void>::Failure("Open a project before initializing scripts");
	}
	auto host = Scripting::DotNetHost::Create();
	if (!host)
	{
		return Result<void>::Failure(host.error);
	}
	const auto path = [](const char* value) { return VirtualPath::Parse(value).value; };
	Scripting::ManagedHostFiles files;
	files.runtimeConfig = path("ursa:Ursa.ManagedHost.runtimeconfig.json");
	files.entryAssembly = path("ursa:Ursa.ManagedHost.dll");
	files.dependencies = {path("ursa:Ursa.ManagedHost.deps.json"), path("ursa:Ursa.Runtime.dll"),
	                      path("ursa:Ursa.Editor.dll"), path("ursa:Ursa.Rendering.dll"),
	                      path("ursa:Ursa.Bindings.dll")};
	auto started = host.value->Connect(workspace->ContentFiles(), files,
	                                   [](UInt32 level, const String& message)
	                                   {
		                                   if (level >= static_cast<UInt32>(LogLevel::Error))
		                                   {
			                                   URSA_LOG_ERROR("Script", message);
		                                   }
		                                   else
		                                   {
			                                   URSA_LOG_INFO("Script", message);
		                                   }
	                                   });
	if (!started)
	{
		return started;
	}
	managedHost = std::shared_ptr<Scripting::DotNetHost>(std::move(host.value));
	return managedHost->LoadEditorApi(path("ursa:Ursa.Editor.dll"));
}

Result<void> EditorApplication::ReloadEditorScripts()
{
	if (HasActiveReferencePickerSession(gui ? gui->Context() : nullptr))
	{
		RequestCancelReferencePickerSessions(gui ? gui->Context() : nullptr,
		                                     [this]
		                                     {
			                                     auto reloaded = ReloadEditorScripts();
			                                     if (!reloaded)
			                                     {
				                                     scriptBuildStatus = reloaded.error;
			                                     }
		                                     });
		return {};
	}
	if (play.Active())
	{
		return Result<void>::Failure("Stop before reloading editing scripts");
	}
	auto ready = EnsureManagedHost();
	if (!ready)
	{
		return ready;
	}
	auto candidateServices = std::make_shared<ManagedEditingSessionState>();
	auto candidateResources = ResourceSession::Open(workspace->ContentFiles(), workspace->AssetResolver());
	if (!candidateResources)
	{
		return Result<void>::Failure(candidateResources.error);
	}
	candidateServices->resources = std::move(candidateResources.value);
	candidateServices->sceneApi =
	    std::make_unique<Scripting::ManagedSceneApi>(candidateServices->assetScene, candidateServices->resources.get());
	candidateServices->sceneApi->SetRenderDevice(device);
	auto candidate = managedHost->CreateScriptSession(true, candidateServices->sceneApi.get());
	if (!candidate)
	{
		return Result<void>::Failure(candidate.error);
	}
	const auto abandon = [&]()
	{
		auto closed = managedHost->CloseScriptSession(candidate.value);
		if (!closed)
		{
			URSA_LOG_ERROR("Script", closed.error);
		}
		if (editingScriptSession)
		{
			managedHost->SelectScriptSession(editingScriptSession);
		}
		return closed;
	};
	auto content = managedHost->LoadScriptContent(candidate.value,
	                                              VirtualPath::Parse("lib:ScriptBuild/Manifests/Editor.json").value);
	if (!content)
	{
		abandon();
		return content;
	}
	Vector<GameObject::Ptr> objects;
	if (documents && documents->Current())
	{
		auto draft = documents->Current()->Payload<SceneDraft>();
		if (draft)
		{
			if (draft->Kind() == ResourceKind::Prefab && draft->GetPrefabAsset())
			{
				objects = {draft->GetPrefabAsset()->Root()};
			}
			else
			{
				objects = draft->GetScene().RootGameObjects();
			}
		}
	}
	nlohmann::json snapshots = nlohmann::json::array();
	Map<String, Scripting::ScriptBehaviourComponent*> components;
	while (!objects.empty())
	{
		auto object = std::move(objects.back());
		objects.pop_back();
		for (const auto& child : object->Children())
		{
			objects.push_back(child);
		}
		for (Component* component : object->Components())
		{
			auto* script = dynamic_cast<Scripting::ScriptBehaviourComponent*>(component);
			if (!script)
			{
				continue;
			}
			if (!script->HasSerializedPayload())
			{
				abandon();
				return Result<void>::Failure("Script component has no persistent payload");
			}
			try
			{
				const String id = component->PersistentId().ToString();
				snapshots.push_back({{"Id", ToStdString(id)},
				                     {"Payload", nlohmann::json::parse(ToStdString(script->SerializedPayload()))}});
				components[id] = script;
			}
			catch (const std::exception& error)
			{
				abandon();
				return Result<void>::Failure(ToUrsaString(error.what()));
			}
		}
	}
	auto restored = managedHost->PrepareScriptReload(candidate.value, ToUrsaString(snapshots.dump()));
	if (!restored)
	{
		abandon();
		return Result<void>::Failure(restored.error);
	}
	if (editingScriptSession)
	{
		auto migrated = managedHost->TransferScriptableAssets(editingScriptSession, candidate.value);
		if (!migrated)
		{
			abandon();
			return migrated;
		}
	}
	auto graphicsSettings = Rendering::ReadGraphicsSettings(workspace->Index().Filesystem());
	if (!graphicsSettings)
	{
		abandon();
		return Result<void>::Failure(graphicsSettings.error);
	}
	if (graphicsSettings.value.renderPipeline.guid)
	{
		if (!scriptBuildService)
		{
			abandon();
			return Result<void>::Failure("Project Graphics selects a pipeline but the C# type catalog is unavailable");
		}
		auto validPipeline =
		    Rendering::ValidatePipelineAsset(workspace->Index().Filesystem(), workspace->AssetResolver(),
		                                     scriptBuildService->ScriptTypes(), graphicsSettings.value.renderPipeline);
		if (!validPipeline)
		{
			abandon();
			return validPipeline;
		}
	}
	auto configuredPipeline =
	    managedHost->ConfigureRenderPipeline(candidate.value, graphicsSettings.value.renderPipeline);
	if (!configuredPipeline)
	{
		abandon();
		return Result<void>::Failure("Project Graphics pipeline could not be restored: " + configuredPipeline.error);
	}

	struct CandidateFields
	{
		Scripting::ScriptBehaviourComponent* component;
		String type;
		String payload;
	};

	Vector<CandidateFields> replacements;
	try
	{
		for (const auto& item : nlohmann::json::parse(ToStdString(restored.value)))
		{
			const String id = ToUrsaString(item.at("Id").get<std::string>());
			auto found = components.find(id);
			if (found == components.end())
			{
				throw std::runtime_error("Candidate snapshot has an unknown component ID");
			}
			replacements.push_back({found->second, ToUrsaString(item.at("TypeName").get<std::string>()),
			                        ToUrsaString(item.at("Payload").dump())});
		}
	}
	catch (const std::exception& error)
	{
		abandon();
		return Result<void>::Failure(ToUrsaString(error.what()));
	}
	auto extensionDirectory = managedHost->PrepareEditorExtensions(candidate.value);
	if (!extensionDirectory)
	{
		abandon();
		return Result<void>::Failure(extensionDirectory.error);
	}
	Vector<ManagedExtensionDescriptor> candidateExtensions = std::move(extensionDirectory.value);
	auto registered = RegisterScriptComponentTypes(&candidateExtensions, candidate.value);
	if (!registered)
	{
		abandon();
		return registered;
	}
	const UInt64 previous = editingScriptSession;
	if (assetPreview)
	{
		const auto closed = assetPreview->CloseExtension();
		if (!closed)
		{
			abandon();
			return closed;
		}
	}
	CancelReferencePickerSessions(gui ? gui->Context() : nullptr);
	auto previousServices = std::move(editingScriptServices);
	editingScriptSession = candidate.value;
	if (assetPreview)
	{
		assetPreview->Reload(true);
	}
	editingScriptServices = std::move(candidateServices);
	managedExtensions = std::move(candidateExtensions);
	for (auto& fields : replacements)
	{
		fields.component->SetTypeName(std::move(fields.type));
		fields.component->SetSerializedPayload(std::move(fields.payload));
	}
	if (previous)
	{
		auto closed = managedHost->CloseScriptSession(previous);
		if (!closed)
		{
			return closed;
		}
	}
	previousServices.reset();
	return managedHost->SelectScriptSession(editingScriptSession);
}

Result<void> EditorApplication::CompileScripts()
{
	if (!scriptBuildService || play.Active() || ScriptWorkPending())
	{
		return Result<void>::Failure("Script compilation requires an idle editing project");
	}
	ScriptBuildService* service = scriptBuildService.get();
	consolePanel.NotifyBuildStarted();
	scriptBuildJob = std::async(std::launch::async, [service] { return service->Build(ScriptAssemblyGroup::Editor); });
	scriptBuildStatus = "正在编译脚本……";
	return {};
}

Result<void> EditorApplication::RegisterScriptComponentTypes(const Vector<ManagedExtensionDescriptor>* extensions,
                                                             UInt64 sessionId)
{
	if (!scriptBuildService || !project)
	{
		return {};
	}
	ComponentEditors candidateEditors = project->componentEditors;
	for (const auto& fallback : managedEditorFallbacks)
	{
		candidateEditors.ReplaceEditor(fallback.first, fallback.second);
	}
	ComponentRegistry candidateRegistry = project->components;
	for (const String& oldType : registeredScriptComponentTypes)
	{
		candidateEditors.UnregisterType(oldType);
	}
	Map<String, nlohmann::json> constructorDefaults;
	if (sessionId)
	{
		nlohmann::json defaultSnapshots = nlohmann::json::array();
		for (const auto& type : scriptBuildService->ScriptTypes())
		{
			if (type.group != ScriptAssemblyGroup::Game || type.kind != ScriptTypeKind::Behaviour)
			{
				continue;
			}
			defaultSnapshots.push_back({{"Id", ToStdString(type.scriptType)},
			                            {"Payload",
			                             {{"FormatVersion", 1u},
			                              {"ScriptType", ToStdString(type.scriptType)},
			                              {"Version", type.version},
			                              {"Fields", nlohmann::json::object()}}}});
		}
		auto defaults = managedHost->PrepareScriptReload(sessionId, ToUrsaString(defaultSnapshots.dump()));
		if (!defaults)
		{
			return Result<void>::Failure(defaults.error);
		}
		try
		{
			for (const auto& item : nlohmann::json::parse(ToStdString(defaults.value)))
			{
				constructorDefaults[ToUrsaString(item.at("Id").get<std::string>())] = item.at("Payload").at("Fields");
			}
		}
		catch (const std::exception& error)
		{
			return Result<void>::Failure("Cannot read script constructor defaults: " + ToUrsaString(error.what()));
		}
	}
	Set<String> currentTypes;
	for (ScriptTypeDescriptor scriptType : scriptBuildService->ScriptTypes())
	{
		if (scriptType.group != ScriptAssemblyGroup::Game || scriptType.kind != ScriptTypeKind::Behaviour)
		{
			continue;
		}
		auto defaults = constructorDefaults.find(scriptType.scriptType);
		if (defaults != constructorDefaults.end())
		{
			for (auto& field : scriptType.fields)
			{
				const auto value = defaults->second.find(ToStdString(field.name));
				if (value != defaults->second.end())
				{
					field.defaultValueJson = ToUrsaString(value->dump());
				}
			}
		}
		Map<String, String> aliases;
		for (const ScriptFieldTypeDescriptor& field : scriptType.fields)
		{
			for (const String& formerName : field.formerNames)
			{
				auto found = aliases.find(formerName);
				if (found != aliases.end() && found->second != field.name)
				{
					return Result<void>::Failure("Former script field name maps to multiple current fields: " +
					                             formerName);
				}
				aliases[formerName] = field.name;
			}
		}
		auto replaced = candidateRegistry.ReplaceScriptFieldAliases(scriptType.scriptType, std::move(aliases));
		if (!replaced)
		{
			return replaced;
		}
		auto registered = RegisterScriptComponentType(candidateEditors, scriptType);
		if (!registered)
		{
			return registered;
		}
		currentTypes.insert(scriptType.clrTypeName);
	}
	Map<String, ComponentEditor> candidateFallbacks;
	String candidateGameObjectInspectorId;
	if (extensions)
	{
		for (const auto& extension : *extensions)
		{
			if (extension.kind != ManagedExtensionKind::Inspector)
			{
				continue;
			}
			String target = extension.target;
			if (target == "scene:ursa.GameObject")
			{
				if (!candidateGameObjectInspectorId.empty())
				{
					return Result<void>::Failure("Only one managed GameObject Inspector can be registered");
				}
				candidateGameObjectInspectorId = extension.id;
				continue;
			}
			if (target.find("asset:") == 0 || target.find("importer:") == 0)
			{
				bool exposed = target == "asset:ursa.Prefab" || target == "asset:ursa.Material" ||
				               target == "asset:ursa.Mesh" || target == "asset:ursa.Texture" ||
				               target == "importer:ursa.Texture" || target == "importer:ursa.Model";
				for (const auto& scriptType : scriptBuildService->ScriptTypes())
				{
					if (scriptType.kind == ScriptTypeKind::ScriptableObject &&
					    scriptType.group == ScriptAssemblyGroup::Game)
					{
						exposed |= target == "asset:" + scriptType.scriptType;
					}
					if (scriptType.kind == ScriptTypeKind::ScriptedImporter)
					{
						exposed |= target == "importer:script:" + scriptType.sourceGuid.ToString() + ":" +
						                         ToUrsaString(std::to_string(scriptType.localFileId));
					}
				}
				if (!exposed)
				{
					return Result<void>::Failure("Custom Inspector target is not an exposed asset or importer: " +
					                             target);
				}
				continue;
			}
			bool matchedScript = false;
			for (const auto& scriptType : scriptBuildService->ScriptTypes())
			{
				if (scriptType.scriptType == target && scriptType.group == ScriptAssemblyGroup::Game &&
				    scriptType.kind == ScriptTypeKind::Behaviour)
				{
					target = scriptType.clrTypeName;
					matchedScript = true;
					break;
				}
			}
			if (!matchedScript && (!candidateRegistry.Find(target) || !candidateEditors.FindType(target)))
			{
				return Result<void>::Failure("Custom Inspector target is not an exposed component: " +
				                             extension.target);
			}
			if (const auto* previous = candidateEditors.Find(target))
			{
				candidateFallbacks[target] = *previous;
			}
			else
			{
				candidateFallbacks[target] = {};
			}
			const String extensionId = extension.id;
			const bool supportsMultipleObjects = extension.canEditMultipleObjects;
			candidateEditors.ReplaceEditor(
			    target,
			    [this, extensionId, sessionId, supportsMultipleObjects](
			        Component& component, ComponentInspectorContext& selection, InspectorUI&) -> Result<bool>
			    {
				    if (selection.targets.size() > 1 && !supportsMultipleObjects)
				    {
					    return Result<bool>::Failure("This Inspector has not declared multi-object editing support");
				    }
				    if (!managedHost || managedHost->IsSessionFaulted())
				    {
					    return Result<bool>::Failure("Managed Editor environment is unavailable");
				    }
				    ManagedEditorContext context;
				    context.document = documents ? documents->Current() : nullptr;
				    context.documents = documents.get();
				    context.workspace = workspace.get();
				    context.registry = &project->components;
				    context.componentEditors = &project->componentEditors;
				    context.scriptTypes = &scriptBuildService->ScriptTypes();
				    context.target = &component;
				    context.componentTargets = selection.targets;
				    context.componentPrimaryIndex = selection.primaryIndex;
				    context.supportsMultipleObjects = supportsMultipleObjects;
				    context.selection = selection;
				    context.saveContext.scene = selection.scene;
				    context.saveContext.materialId = [this](const std::shared_ptr<MaterialInstance>& material)
				    { return documents->Session().IdentifyMaterial(material); };
				    ConfigureReferencePreviewFactory(context);
				    context.openAsset = [this](const VirtualPath& path)
				    {
					    pendingManagedAsset = path;
					    return Result<void>{};
				    };
				    if (const auto* script = context.componentEditors->FindScriptType(component))
				    {
					    InspectorLayout::Prefix("Script");
					    const String sourceName = script->sourcePath.FileName();
					    if (ImGui::Button(sourceName.c_str(), {ImGui::GetContentRegionAvail().x, 0.f}))
					    {
						    pendingManagedAsset = script->sourcePath;
					    }
					    if (ImGui::IsItemHovered())
					    {
						    ImGui::SetTooltip("Open %s", script->sourcePath.ToString().c_str());
					    }
				    }
				    return InvokeManagedEditorExtension(*managedHost, sessionId, extensionId, context);
			    },
			    supportsMultipleObjects);
			candidateEditors.ReplaceHeaderEditor(
			    target,
			    [this, extensionId, sessionId](Component& component, ComponentInspectorContext& selection,
			                                   InspectorUI&) -> Result<ComponentHeaderResult>
			    {
				    if (!managedHost || managedHost->IsSessionFaulted())
				    {
					    return Result<ComponentHeaderResult>::Failure("Managed Editor environment is unavailable");
				    }
				    ManagedEditorContext context;
				    context.document = documents ? documents->Current() : nullptr;
				    context.documents = documents.get();
				    context.workspace = workspace.get();
				    context.registry = &project->components;
				    context.componentEditors = &project->componentEditors;
				    context.scriptTypes = &scriptBuildService->ScriptTypes();
				    context.target = &component;
				    context.componentTargets = selection.targets;
				    context.componentPrimaryIndex = selection.primaryIndex;
				    context.selection = selection;
				    context.saveContext.scene = selection.scene;
				    const bool wasEnabled = component.IsEnabled();
				    auto invoked = InvokeManagedEditorExtension(
				        *managedHost, sessionId, "inspector-component-header:" + extensionId.substr(10), context);
				    if (!invoked)
				    {
					    return Result<ComponentHeaderResult>::Failure(invoked.error);
				    }
				    const bool changed = wasEnabled != component.IsEnabled();
				    if (!context.componentHeaderExpanded)
				    {
					    return Result<ComponentHeaderResult>::Success({false, false, changed});
				    }
				    return Result<ComponentHeaderResult>::Success({true, *context.componentHeaderExpanded, changed});
			    });
			candidateEditors.ReplaceMenuEditor(
			    target,
			    [this, extensionId, sessionId](Component& component, ComponentInspectorContext& selection,
			                                   UInt32 capabilities) -> Result<ComponentMenuCommand>
			    {
				    if (!managedHost || managedHost->IsSessionFaulted())
				    {
					    return Result<ComponentMenuCommand>::Failure("Managed Editor environment is unavailable");
				    }
				    ManagedEditorContext context;
				    context.document = documents ? documents->Current() : nullptr;
				    context.documents = documents.get();
				    context.workspace = workspace.get();
				    context.registry = &project->components;
				    context.componentEditors = &project->componentEditors;
				    context.scriptTypes = &scriptBuildService->ScriptTypes();
				    context.target = &component;
				    context.componentTargets = selection.targets;
				    context.componentPrimaryIndex = selection.primaryIndex;
				    context.selection = selection;
				    context.componentMenuState = capabilities;
				    auto invoked = InvokeManagedEditorExtension(
				        *managedHost, sessionId, "inspector-component-context-menu:" + extensionId.substr(10), context);
				    if (!invoked)
				    {
					    return Result<ComponentMenuCommand>::Failure(invoked.error);
				    }
				    return Result<ComponentMenuCommand>::Success(
				        static_cast<ComponentMenuCommand>(context.componentMenuCommand));
			    });
		}
	}
	managedEditorFallbacks = std::move(candidateFallbacks);
	managedGameObjectInspectorId = std::move(candidateGameObjectInspectorId);
	project->componentEditors = std::move(candidateEditors);
	project->components = std::move(candidateRegistry);
	registeredScriptComponentTypes = std::move(currentTypes);
	return {};
}

void EditorApplication::PumpScriptBuild()
{
	if (scriptBuildJob.valid() && scriptBuildJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
	{
		auto result = scriptBuildJob.get();
		scriptDiagnostics = scriptBuildService ? scriptBuildService->LastDiagnostics() : Vector<ScriptDiagnostic>{};
		consolePanel.AddCompilerDiagnostics(scriptDiagnostics);
		if (!result)
		{
			scriptBuildStatus = result.error;
			runAfterScriptBuild = false;
			requestRun = false;
			pendingRunDocument = {};
		}
		else
		{
			scriptBuildStatus = result.value.succeeded ? "脚本编译成功。\n" + result.value.diagnostics
			                                           : "脚本编译失败。\n" + result.value.diagnostics;
			if (result.value.succeeded)
			{
				auto registered = ReloadEditorScripts();
				if (!registered)
				{
					scriptBuildStatus += "\n" + registered.error;
					runAfterScriptBuild = false;
					requestRun = false;
					pendingRunDocument = {};
				}
				else if (runAfterScriptBuild)
				{
					requestRun = documents && documents->Current() && documents->Current()->Id() == pendingRunDocument;
					runAfterScriptBuild = false;
					if (!requestRun)
					{
						pendingRunDocument = {};
					}
				}
			}
			if (!result.value.succeeded)
			{
				runAfterScriptBuild = false;
				requestRun = false;
				pendingRunDocument = {};
			}
		}
	}
	if (scriptCheckJob.valid() && scriptCheckJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
	{
		auto checked = scriptCheckJob.get();
		if (!checked)
		{
			scriptBuildStatus = checked.error;
		}
		else if (checked.value != observedScriptSources && !play.Active() && !scriptBuildJob.valid())
		{
			observedScriptSources = std::move(checked.value);
			ScriptBuildService* service = scriptBuildService.get();
			consolePanel.NotifyRecompileStarted();
			scriptBuildJob =
			    std::async(std::launch::async, [service] { return service->Build(ScriptAssemblyGroup::Editor); });
			if (requestRun && documents && documents->Current() &&
			    (!pendingRunDocument || documents->Current()->Id() == pendingRunDocument))
			{
				runAfterScriptBuild = true;
				pendingRunDocument = documents->Current()->Id();
				requestRun = false;
			}
			scriptBuildStatus = "检测到脚本变化，正在后台编译……";
		}
	}
	if (selectionContext.kind == EditorSelectionKind::Asset && documents && documents->Current() &&
	    documents->Current()->Kind() == ResourceKind::Scene &&
	    documents->Current()->Path() == selectionContext.assetPath)
	{
		selectionContext.Clear();
	}
	const auto checkTime = std::chrono::steady_clock::now();
	if (startupPlay && !scriptBuildJob.valid() && !scriptCheckJob.valid() && !scriptIdeJob.valid())
	{
		requestRun = true;
	}
	if (scriptBuildService && !startupPlay && !requestRun && !scriptBuildJob.valid() && !scriptCheckJob.valid() &&
	    !scriptIdeJob.valid() && !assetScanJob.valid() &&
	    (!assetImportJob.valid() || assetImportJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) &&
	    checkTime >= nextScriptCheck)
	{
		ScriptBuildService* service = scriptBuildService.get();
		scriptCheckJob = std::async(std::launch::async,
		                            [service]() -> Result<String>
		                            {
			                            auto ide = service->GenerateIdeProjects();
			                            return ide ? service->SourceFingerprint() : Result<String>::Failure(ide.error);
		                            });
		nextScriptCheck = checkTime + std::chrono::seconds(2);
	}
}
} // namespace Ursa::Editor
