#include <Mesh/Primitive.hpp>
#include <Scene/Scene.hpp>
#include <Scene/MeshFilterComponent.hpp>
#include <Scene/MeshRendererComponent.hpp>
#include <Serialization/ResourceSession.hpp>

namespace Ursa
{
namespace
{
struct PrimitiveInfo
{
	const char* name;
	ResourceId mesh;
};

const PrimitiveInfo primitives[] = {
    {"Cube", ResourceId::Parse("20000000-0000-4000-8000-000000000001").value},
    {"Sphere", ResourceId::Parse("00a0adcc-a182-4984-903c-92c73f5b6b40").value},
    {"Capsule", ResourceId::Parse("dc5f9be6-9ca9-4c49-8873-b5a3f163e722").value},
    {"Cylinder", ResourceId::Parse("e3516d39-c162-4407-b7ec-0d66fda138ff").value},
    {"Plane", ResourceId::Parse("e3627b08-ca61-4095-98a8-fbfb8bc945e6").value},
    {"Quad", ResourceId::Parse("654ee803-d1f6-432a-ae27-79d6bbb7dca1").value},
};
} // namespace

ResourceId BuiltinCubeMeshId()
{
	return primitives[static_cast<UInt32>(PrimitiveType::Cube)].mesh;
}

ResourceId BuiltinDefaultMaterialId()
{
	return ResourceId::Parse("20000000-0000-4000-8000-000000000002").value;
}

Result<GameObject::Ptr> CreatePrimitive(Scene& scene, ResourceSession& resources, PrimitiveType type, String name)
{
	const auto index = static_cast<UInt32>(type);
	if (index >= std::size(primitives))
	{
		return Result<GameObject::Ptr>::Failure("Unsupported primitive type");
	}
	const auto& info = primitives[index];
	auto mesh = resources.LoadMesh(info.mesh, 0);
	auto material = resources.LoadMaterial(BuiltinDefaultMaterialId());
	if (!mesh || !material)
	{
		return Result<GameObject::Ptr>::Failure(mesh ? material.error : mesh.error);
	}
	if (name.empty())
	{
		name = info.name;
	}
	auto object = GameObject::Create(std::move(name));
	auto filter = object->AddComponent<MeshFilterComponent>();
	auto renderer = object->AddComponent<MeshRendererComponent>();
	if (!filter || !renderer)
	{
		return Result<GameObject::Ptr>::Failure(filter ? renderer.error : filter.error);
	}
	auto result = filter.value->SetSharedMesh(std::move(mesh.value));
	if (result)
	{
		result = renderer.value->SetSharedMaterial(std::move(material.value));
	}
	if (result)
	{
		result = scene.AttachGameObject(object);
	}
	return result ? Result<GameObject::Ptr>::Success(std::move(object))
	              : Result<GameObject::Ptr>::Failure(result.error);
}
} // namespace Ursa
