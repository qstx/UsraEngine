#include <Core/StringInterop.hpp>
#include <Inspector/SceneInspectorComponentOperations.hpp>
#include <Inspector/SceneInspectorGameObjectProperties.hpp>
#include <Scene/ComponentEditors.hpp>
#include <Scene/RenderingComponents.hpp>
#include <Scripting/ScriptBehaviourComponent.hpp>
#include <Serialization/ComponentRegistry.hpp>
#include <Serialization/ResourceSession.hpp>
#include <Serialization/SerializedObject.hpp>
#include <Vfs/MemoryFileProvider.hpp>
#include <Tools/EditorTools.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
template <class T> T Take(Ursa::Result<T> result)
{
	if (!result)
	{
		throw std::runtime_error(result.error.c_str());
	}
	return std::move(result.value);
}

void Done(Ursa::Result<void> result)
{
	if (!result)
	{
		throw std::runtime_error(result.error.c_str());
	}
}

void Expect(bool value, const char* message)
{
	if (!value)
	{
		throw std::runtime_error(message);
	}
}

class TestComponent final : public Ursa::Component
{
public:
	Ursa::String SerializationType() const override
	{
		return "test.Component";
	}
};

class TestInspectorUI final : public Ursa::Editor::InspectorUI
{
public:
	Ursa::Result<bool> Checkbox(const Ursa::String&, bool& value) override
	{
		value = true;
		return Ursa::Result<bool>::Success(true);
	}

	Ursa::Result<bool> Float(const Ursa::String&, Ursa::Float32& value, Ursa::Float32, Ursa::Float32,
	                         Ursa::Float32) override
	{
		value = 4.0f;
		return Ursa::Result<bool>::Success(true);
	}

	Ursa::Result<bool> Color(const Ursa::String&, Ursa::Color&) override
	{
		return Ursa::Result<bool>::Success(false);
	}

	Ursa::Result<bool> Select(const Ursa::String&, const Ursa::Vector<Ursa::Editor::InspectorOption>&,
	                          Ursa::ResourceId&) override
	{
		return Ursa::Result<bool>::Success(false);
	}

	void Text(const Ursa::String&) override
	{
	}
};

void TestGameObjectPropertyOperations()
{
	using namespace Ursa;
	using namespace Ursa::Editor;
	auto target = GameObject::Create("Original");
	Done(target->SetName("Cooked"));
	Done(target->SetTag("Player"));
	Done(target->SetLayer(7));
	Done(target->SetStatic(true));
	LocalTransform authored;
	authored.position = {1.5f, -2.0f, 3.25f};
	authored.scale = {2.0f, 3.0f, 4.0f};
	Done(target->SetLocalTransform(authored));

	const auto captured = Take(CaptureGameObjectProperties(target));
	Expect(captured.at("Fields").at("name").get<std::string>() == "Cooked" &&
	           captured.at("Fields").at("tag").get<std::string>() == "Player" &&
	           captured.at("Fields").at("layer").get<UInt32>() == 7 && captured.at("Fields").at("static").get<bool>(),
	       "Captured GameObject properties did not preserve scalar identity fields");

	auto edited = captured;
	edited["Fields"]["name"] = "Applied";
	edited["Fields"]["tag"] = "Enemy";
	edited["Fields"]["layer"] = 12u;
	edited["Fields"]["active"] = false;
	edited["Fields"]["static"] = false;
	edited["Fields"]["position"] = {8.0f, 9.0f, 10.0f};
	const auto canonical = Take(ApplyGameObjectProperties(target, edited));
	Expect(canonical.at("Fields").at("name").get<std::string>() == "Applied" &&
	           ToStdString(Take(target->Name())) == "Applied" && ToStdString(Take(target->Tag())) == "Enemy" &&
	           Take(target->Layer()) == 12 && !Take(target->ActiveSelf()) && !Take(target->IsStatic()) &&
	           Take(target->GetLocalTransform()).position.x == 8.0f,
	       "Applying GameObject properties did not return the committed canonical state");

	auto invalid = edited;
	invalid["Fields"]["layer"] = 32u;
	const auto rejected = ApplyGameObjectProperties(target, invalid);
	Expect(!rejected && ToStdString(Take(target->Name())) == "Applied" && Take(target->Layer()) == 12,
	       "Invalid GameObject layer modified the target before validation failed");
}

void TestInspectorComponentOperations()
{
	using namespace Ursa;
	using namespace Ursa::Editor;
	ComponentEditors editors;
	Done(RegisterBuiltinComponentEditors(editors));
	ComponentRegistry components;
	Done(RegisterBuiltinComponents(components));
	auto files = std::make_shared<VirtualFileSystem>();
	Done(files->MountProvider(projectScheme, std::make_shared<MemoryFileProvider>(), MountAccess::ReadWrite));
	auto resources = Take(ResourceSession::Open(*files));
	ComponentLoadContext loadContext(*resources);

	auto pasteTarget = GameObject::Create("Paste target");
	ComponentInspectorContext pasteContext;
	pasteContext.object = pasteTarget;
	pasteContext.roots = {pasteTarget};
	pasteContext.loadContext = &loadContext;
	const nlohmann::json copied = {{"fields", {{"nearPlane", 2.5f}, {"farPlane", 321.0f}}}};
	auto created = Take(
	    PasteComponentAsNew(editors, "native:ursa.Camera", copied, pasteContext, components, loadContext, nullptr));
	auto* camera = dynamic_cast<CameraComponent*>(created);
	Expect(camera && camera->GetGameObject() == pasteTarget && std::fabs(camera->nearPlane - 2.5f) < 1e-6f &&
	           std::fabs(camera->farPlane - 321.0f) < 1e-6f,
	       "Pasted component did not attach with only copied serialized fields");

	camera->verticalFovRadians = 1.25f;
	camera->nearPlane = 42.0f;
	camera->farPlane = 900.0f;
	auto reset = Take(ResetComponentToDefaults(*camera, "ursa.Camera", editors, pasteContext, components, loadContext,
	                                           nullptr, nullptr));
	Expect(reset && std::fabs(camera->verticalFovRadians - 0.78539816f) < 1e-6f &&
	           std::fabs(camera->nearPlane - 0.1f) < 1e-6f && std::fabs(camera->farPlane - 100.0f) < 1e-6f,
	       "Resetting a component did not restore factory defaults through serialized fields");
}

} // namespace

int main()
{
	try
	{
		using namespace Ursa;
		using namespace Ursa::Editor;
		ComponentEditors registry;
		Done(RegisterBuiltinComponentEditors(registry));
		const auto types = registry.Types();
		Expect(types.size() == 11, "Unexpected number of built-in component editors");
		for (const auto* type :
		     {"ursa.CharacterController", "ursa.Rigidbody", "ursa.BoxCollider", "ursa.SphereCollider"})
		{
			const auto* descriptor = registry.FindType(type);
			Expect(descriptor && descriptor->category == "Physics", "Missing built-in physics component editor");
		}
		Expect(registry.FindType("ursa.MeshRenderer") &&
		           registry.FindType("ursa.MeshRenderer")->displayName == "Mesh Renderer" &&
		           registry.FindType("ursa.MeshRenderer")->category == "Rendering",
		       "Built-in component metadata is incomplete");
		auto files = std::make_shared<VirtualFileSystem>();
		Done(files->MountProvider(projectScheme, std::make_shared<MemoryFileProvider>(), MountAccess::ReadWrite));
		auto resources = Take(ResourceSession::Open(*files));
		ComponentLoadContext loadContext(*resources);
		ComponentInspectorContext context;
		context.object = GameObject::Create("Catalog target");
		context.roots = {context.object};
		context.loadContext = &loadContext;
		const auto* animatorType = registry.FindType("ursa.Animator");
		Expect(animatorType && animatorType->category == "Animation" && animatorType->version == 1,
		       "Animator is unavailable to the built-in managed fallback Inspector");
		auto animator = Take(registry.Create("ursa.Animator", context));
		Expect(animator->GetGameObject() == context.object && animator->SerializationType() == "ursa.Animator",
		       "Animator factory does not match its persistence identity");
		auto box = Take(registry.Create("ursa.MeshRenderer", context));
		Expect(box->GetGameObject() == context.object && box->SerializationType() == "ursa.MeshRenderer",
		       "Component factory attached the wrong type or owner");
		Expect(!registry.Create("ursa.MeshRenderer", context), "Renderer multiplicity rule was not enforced");
		bool enabled = false;
		Float32 scalar = 0.0f;
		TestInspectorUI ui;
		Done(registry.RegisterType({"test.Component",
		                            "Test Component",
		                            "Test",
		                            [](ComponentInspectorContext& target) -> Result<Component*>
		                            {
			                            auto added = target.object->AddComponent<TestComponent>();
			                            return added ? Result<Component*>::Success(added.value)
			                                         : Result<Component*>::Failure(added.error);
		                            },
		                            {}},
		                           [&](Component&, ComponentInspectorContext&, InspectorUI& controls)
		                           {
			                           auto toggled = controls.Checkbox("Enabled", enabled);
			                           auto changed = controls.Float("Value", scalar, 0.0f, 5.0f, 0.1f);
			                           return toggled && changed
			                                      ? Result<bool>::Success(toggled.value || changed.value)
			                                      : Result<bool>::Failure(!toggled ? toggled.error : changed.error);
		                           }));
		Expect(!registry.CanCreate("missing.Component", context), "Unknown component type was available");
		auto component = Take(registry.Create("test.Component", context));
		const auto* inspector = registry.Find("test.Component");
		Expect(inspector && Take((*inspector)(*component, context, ui)) && enabled && scalar == 4.0f,
		       "Provider-neutral Inspector controls did not edit the component");
		ScriptTypeDescriptor scriptType;
		scriptType.scriptType = "test.editor-script";
		scriptType.version = 1;
		scriptType.clrTypeName = "Tests.EditorBehaviour, Ursa.Game";
		scriptType.fields.push_back({"step", "FloatingPoint", "Unsupported", "System.Single", "1.25", {}, {}});
		Done(RegisterScriptComponentType(registry, scriptType));
		auto assetType = scriptType;
		assetType.kind = ScriptTypeKind::ScriptableObject;
		assetType.scriptType = "test.editor-asset";
		assetType.clrTypeName = "Tests.EditorAsset, Ursa.Game";
		const auto componentTypesBeforeAsset = registry.Types().size();
		Expect(!RegisterScriptComponentType(registry, assetType) &&
		           registry.Types().size() == componentTypesBeforeAsset && !registry.FindType(assetType.clrTypeName),
		       "ScriptableObject appeared in Add Component or changed the component catalog");
		auto scriptComponent = Take(registry.Create(scriptType.clrTypeName, context));
		auto* managedScript = dynamic_cast<Scripting::ScriptBehaviourComponent*>(scriptComponent);
		Expect(managedScript && managedScript->TypeName() == scriptType.clrTypeName,
		       "Add Component did not create a managed script with its generated CLR type");
		auto serialized = Take(SerializedObject::Create(*managedScript));
		const auto step = Take(serialized->FindProperty("/Fields/step"));
		Expect(Take(step.Value()).get<double>() == 1.25,
		       "Managed script Add Component did not create its declared default field values");
		Scene scriptScene;
		const auto scriptSceneObject = Take(scriptScene.CreateGameObject("Script scene target"));
		ComponentInspectorContext scriptSceneContext;
		scriptSceneContext.object = scriptSceneObject;
		scriptSceneContext.scene = &scriptScene;
		const auto sceneScript = Take(registry.Create(scriptType.clrTypeName, scriptSceneContext));
		Expect(sceneScript->GetGameObject() == scriptSceneObject &&
		           dynamic_cast<Scripting::ScriptBehaviourComponent*>(sceneScript) != nullptr,
		       "Managed script factory could not attach a script to a Scene GameObject");
		Done(registry.RegisterType({"test.Incomplete",
		                            "Incomplete",
		                            "Test",
		                            [](ComponentInspectorContext& target) -> Result<Component*>
		                            {
			                            auto added = target.object->AddComponent<TestComponent>();
			                            return added ? Result<Component*>::Failure("simulated factory failure")
			                                         : Result<Component*>::Failure(added.error);
		                            },
		                            {}}));
		const Size before = context.object->Components().size();
		Expect(!registry.Create("test.Incomplete", context) && context.object->Components().size() == before,
		       "Failed component factory left a partial attachment");
		auto document = Take(EditorDocument::Create(
		    ResourceKind::Scene, ResourceId::Generate(), Take(VirtualPath::Parse("prj:tool.ursascene")),
		    [](VirtualFileSystem&, const VirtualPath&, ResourceId) { return Result<void>{}; }));
		auto target = GameObject::Create("Before");
		EditorToolContext toolContext;
		toolContext.document = document.get();
		EditorTools tools;
		Done(tools.Register(
		    {"test.Rename", "Rename Selected", "Tests",
		     [](EditorToolContext& selected, InspectorUI&) -> Result<bool>
		     {
			     auto renamed = selected.selection.front()->SetName("After");
			     if (!renamed)
			     {
				     return Result<bool>::Failure(renamed.error);
			     }
			     auto dirty = selected.MarkDirty();
			     return dirty ? Result<bool>::Success(true) : Result<bool>::Failure(dirty.error);
		     },
		     [](const EditorToolContext& selected)
		     { return selected.selection.empty() ? Result<void>::Failure("Select a GameObject") : Result<void>{}; }}));
		Expect(!tools.CanExecute("test.Rename", toolContext), "Editor tool ran without a selection");
		toolContext.selection.clear();
		Expect(!tools.CanExecute("test.Rename", toolContext), "Editor tool accepted an empty selection");
		toolContext.selection.push_back(target);
		const bool edited = Take(tools.Draw("test.Rename", toolContext, ui));
		Expect(edited && document->Dirty() && Take(target->Name()) == "After",
		       "Editor tool did not edit the selected object through its context");
		ComponentInspectorContext sceneContext;
		sceneContext.object = GameObject::Create("Scene target");
		const auto sceneCamera = Take(registry.Create("ursa.Camera", sceneContext));
		const auto prefabCamera = Take(registry.Create("ursa.Camera", context));
		Expect(sceneCamera->GetGameObject() == sceneContext.object && prefabCamera->GetGameObject() == context.object,
		       "Built-in component creation differed for Scene and detached Prefab objects");
		TestGameObjectPropertyOperations();
		TestInspectorComponentOperations();
		std::cout << "Component catalog and Inspector API tests passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
