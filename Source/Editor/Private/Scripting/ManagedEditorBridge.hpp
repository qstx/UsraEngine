#pragma once

#include <Scene/ComponentEditors.hpp>
#include <Workspace/EditorDocuments.hpp>
#include <Scripting/DotNet/DotNetHost.hpp>
#include <Scripting/ScriptTypeDescriptor.hpp>
#include <Serialization/SerializedObject.hpp>
#include <Scene/ViewportLayout.hpp>
#include <Workspace/ProjectTagLayerSettings.hpp>
#include <optional>

namespace Ursa::Editor
{
class AssetImporterInspector;
class AssetPreviewExtension;
struct AssetPreviewTarget;
using ManagedExtensionDescriptor = Scripting::ManagedEditorExtension;
using ManagedExtensionKind = Scripting::ManagedEditorExtensionKind;

struct ManagedEditorContext
{
	EditorDocument* document = nullptr;
	EditorDocuments* documents = nullptr;
	ProjectWorkspace* workspace = nullptr;
	const Vector<ScriptTypeDescriptor>* scriptTypes = nullptr;
	const ComponentEditors* componentEditors = nullptr;
	ComponentRegistry* registry = nullptr;
	Component* target = nullptr;
	Vector<Component*> componentTargets;
	Size componentPrimaryIndex = 0;
	std::optional<bool> componentHeaderExpanded;
	UInt32 componentMenuState = 0;
	UInt32 componentMenuCommand = 0;
	UInt32 hierarchyMenuState = 0;
	UInt32 hierarchyMenuCommand = 0;
	UInt32 editorInputState = 0;
	UInt32 editorInputCommand = 0;
	Vector<GameObject::Ptr> gameObjectTargets;
	Size gameObjectPrimaryIndex = 0;
	Vector<String> projectTags;
	Array<String, 32> projectLayers;
	std::function<void(bool)> openTagLayerSettings;
	SerializedObject* serializedProperties = nullptr;
	SerializedObjectGroup* serializedPropertyGroup = nullptr;
	std::function<Result<void>(SerializedObjectGroup&, const String&, const Vector<bool>&)> commitPropertyGroup;
	bool supportsMultipleObjects = false;
	std::shared_ptr<MaterialInstance> targetMaterial;
	MeshPtr targetMesh;
	MaterialTexturePtr targetTexture;
	AssetPreviewExtension* preview = nullptr;
	std::function<Result<std::shared_ptr<AssetPreviewExtension>>(const AssetPreviewTarget&)> createReferencePreview;
	bool previewProperties = false;
	bool canEditTarget = true;
	ComponentInspectorContext selection;
	ComponentSaveContext saveContext;
	std::function<Result<void>(const VirtualPath&)> openAsset;
	std::optional<AssetReference> assetSelection;
	String assetSelectionName;
	String targetIdentity;
	std::optional<SerializedTargetAdapter> serializedTarget;
	std::function<Result<void>()> validateTarget;
	std::function<void()> markTargetDirty;
	std::function<Result<void>()> saveTarget;
	bool targetUsesDocument = true;
	std::shared_ptr<AssetImporterInspector> importerInspector;
	std::function<void(const VirtualPath&)> requestImport;
	bool canApplyImporter = true;
	bool importerControlsDrawn = false;
};

const ScriptTypeDescriptor* ManagedComponentScriptType(const ManagedEditorContext& context, const Component& component);
const ScriptTypeDescriptor* ManagedAssetScriptType(const ManagedEditorContext& context);
String ManagedInspectorSelectionKey(const ManagedEditorContext& context);
Result<bool> InvokeManagedEditorExtension(Scripting::DotNetHost& host, UInt64 sessionId, const String& extensionId,
                                          ManagedEditorContext& context);
Result<Scripting::ManagedPreviewResult> InvokeManagedEditorPreview(Scripting::DotNetHost& host, UInt64 sessionId,
                                                                   const String& extensionId, UInt64 instance,
                                                                   Scripting::ManagedPreviewPhase phase,
                                                                   const ViewportRect& rect,
                                                                   ManagedEditorContext& context);
} // namespace Ursa::Editor
