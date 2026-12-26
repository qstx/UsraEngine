#include <Ui/InspectorLayout.hpp>
#include <Scripting/Bindings/EditorServices.hpp>
#include <Scripting/Bindings/BindingAssets.hpp>
#include <Scripting/Bindings/BindingCollections.hpp>
#include <Scripting/Bindings/MixedScalarInput.hpp>
#include <Scene/EditorRotation.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <limits>

namespace Ursa::Editor::Bindings
{
namespace
{
using Json = nlohmann::json;
using P = B::Wire::Enum_Ursa_Editor_SerializedPropertyType;
using K = B::Wire::Enum_Ursa_Editor_EditorReferenceKind;

struct PropertyIdScope
{
	~PropertyIdScope()
	{
		ImGui::PopID();
	}
};

struct ExpectedAssetTypeScope
{
	EditorInvocation& scope;
	String previous;

	ExpectedAssetTypeScope(EditorInvocation& scope, String expected)
	    : scope(scope), previous(std::move(scope.expectedAssetType))
	{
		scope.expectedAssetType = std::move(expected);
	}

	~ExpectedAssetTypeScope()
	{
		scope.expectedAssetType = std::move(previous);
	}
};

struct ExpectedObjectTypeScope
{
	EditorInvocation& scope;
	String previous;

	ExpectedObjectTypeScope(EditorInvocation& scope, String expected)
	    : scope(scope), previous(std::move(scope.expectedObjectType))
	{
		scope.expectedObjectType = std::move(expected);
	}

	~ExpectedObjectTypeScope()
	{
		scope.expectedObjectType = std::move(previous);
	}
};

bool UnsignedEnum(const Json& descriptor)
{
	const auto type = descriptor.value("EnumUnderlyingType", std::string{});
	return type == "System.Byte" || type == "System.UInt16" || type == "System.UInt32" || type == "System.UInt64" ||
	       type == "byte" || type == "ushort" || type == "uint" || type == "ulong";
}

const char* ReferenceName(UInt32 kind)
{
	switch (kind)
	{
		case K::V_GameObject:
			return "GameObject";
		case K::V_Component:
			return "Component";
		case K::V_Mesh:
			return "Mesh";
		case K::V_Material:
			return "Material";
		case K::V_Texture:
			return "Texture";
		case K::V_ScriptableObject:
			return "ScriptableObject";
		case K::V_Shader:
			return "Shader";
		case K::V_ComputeShader:
			return "ComputeShader";
		default:
			throw std::runtime_error("Unsupported serialized reference kind");
	}
}

Json DefaultValue(const Json& descriptor)
{
	if (descriptor.value("Kind", std::string{}) == "NativeMaterialBinding")
	{
		return Json{{"value", nullptr}, {"instantiated", false}};
	}
	switch (EditorServices::PropertyType(descriptor))
	{
		case P::V_Boolean:
			return false;
		case P::V_Integer:
			return Int64{0};
		case P::V_UnsignedInteger:
			return UInt64{0};
		case P::V_Float:
			return 0.0;
		case P::V_String:
			return nullptr;
		case P::V_Enum:
			return UnsignedEnum(descriptor) ? Json(UInt64{0}) : Json(Int64{0});
		case P::V_Vector2:
			return {0.0, 0.0};
		case P::V_Vector3:
			return {0.0, 0.0, 0.0};
		case P::V_Vector4:
		case P::V_Quaternion:
		case P::V_Color:
			return {0.0, 0.0, 0.0, 0.0};
		case P::V_ObjectReference:
		case P::V_AssetReference:
			return nullptr;
		default:
			throw std::runtime_error("Unsupported collection element type");
	}
}
} // namespace

nlohmann::json EditorServices::Descriptor(EditorInvocation& scope, UInt64 revision, const String& path)
{
	scope.RequireProperties(revision);
	return B::TakeBindingResult(scope.propertyGroup ? scope.propertyGroup->DescribeProperty(path)
	                                                : scope.properties->DescribeProperty(path));
}

namespace
{
Result<Json> ReadPropertyJson(EditorInvocation& scope, const String& path)
{
	if (scope.propertyGroup)
	{
		return scope.propertyGroup->TargetValue(scope.propertyGroup->PrimaryIndex(), path);
	}
	auto property = scope.properties->FindProperty(path);
	return property ? property.value.Value() : Result<Json>::Failure(property.error);
}

Result<void> SetPropertyValue(EditorInvocation& scope, const String& path, Json value)
{
	Result<void> changed;
	if (scope.propertyGroup)
	{
		changed = scope.propertyGroup->SetValue(path, std::move(value));
	}
	else
	{
		auto property = scope.properties->FindProperty(path);
		changed = property ? property.value.SetValue(std::move(value)) : Result<void>::Failure(property.error);
	}
	if (changed && std::find(scope.pendingPropertyPaths.begin(), scope.pendingPropertyPaths.end(), path) ==
	                   scope.pendingPropertyPaths.end())
	{
		scope.pendingPropertyPaths.push_back(path);
	}
	return changed;
}

Vector<String> PropertyPaths(EditorInvocation& scope)
{
	auto paths = scope.propertyGroup ? scope.propertyGroup->CommonPropertyPaths() : scope.properties->PropertyPaths();
	const Size fieldPrefixLength = String("/Fields/").size();
	paths.erase(std::remove_if(paths.begin(), paths.end(), [fieldPrefixLength](const String& path)
	                           { return path.find('/', fieldPrefixLength) != String::npos; }),
	            paths.end());
	return paths;
}

bool HasPendingPropertyChanges(EditorInvocation& scope)
{
	if (!scope.propertyGroup)
	{
		return scope.properties->HasModifiedProperties();
	}
	const auto changes = scope.propertyGroup->PendingTargetChanges();
	return std::any_of(changes.begin(), changes.end(), [](bool changed) { return changed; });
}
} // namespace

UInt32 EditorServices::PropertyType(const Json& descriptor)
{
	const auto kind = descriptor.value("Kind", std::string{});
	if (kind == "Boolean")
	{
		return P::V_Boolean;
	}
	if (kind == "SignedInteger")
	{
		return P::V_Integer;
	}
	if (kind == "UnsignedInteger")
	{
		return P::V_UnsignedInteger;
	}
	if (kind == "FloatingPoint")
	{
		return P::V_Float;
	}
	if (kind == "String")
	{
		return P::V_String;
	}
	if (kind == "Enumeration")
	{
		return P::V_Enum;
	}
	if (kind == "Vector2")
	{
		return P::V_Vector2;
	}
	if (kind == "Vector3")
	{
		return P::V_Vector3;
	}
	if (kind == "Vector4")
	{
		return P::V_Vector4;
	}
	if (kind == "Quaternion")
	{
		return P::V_Quaternion;
	}
	if (kind == "Color")
	{
		return P::V_Color;
	}
	if (kind == "Array")
	{
		return P::V_Array;
	}
	if (kind == "List")
	{
		return P::V_List;
	}
	if (kind == "GameObjectReference" || kind == "ComponentReference")
	{
		return P::V_ObjectReference;
	}
	if (kind == "NativeMeshBinding" || kind == "NativeMaterialBinding")
	{
		return P::V_AssetReference;
	}
	if (ReferenceKind(descriptor) != K::V_None)
	{
		return P::V_AssetReference;
	}
	return P::V_Unsupported;
}

UInt32 EditorServices::ReferenceKind(const Json& descriptor)
{
	const auto kind = descriptor.value("Kind", std::string{});
	if (kind == "GameObjectReference")
	{
		return K::V_GameObject;
	}
	if (kind == "ComponentReference")
	{
		return K::V_Component;
	}
	if (kind == "AssetReference")
	{
		return K::V_Asset;
	}
	if (kind == "NativeMeshBinding")
	{
		return K::V_Mesh;
	}
	if (kind == "NativeMaterialBinding")
	{
		return K::V_Material;
	}
	if (kind == "MeshReference")
	{
		return K::V_Mesh;
	}
	if (kind == "MaterialReference")
	{
		return K::V_Material;
	}
	if (kind == "TextureReference")
	{
		return K::V_Texture;
	}
	if (kind == "ScriptableObjectReference")
	{
		return K::V_ScriptableObject;
	}
	if (kind == "ShaderReference")
	{
		return K::V_Shader;
	}
	if (kind == "ComputeShaderReference")
	{
		return K::V_ComputeShader;
	}
	return K::V_None;
}

EditorServices::PropertyValue EditorServices::ReadValue(B::BindingCall& call, const Json& value, const Json& descriptor)
{
	PropertyValue result;
	result.F_Type = PropertyType(descriptor);
	result.F_IsNull = value.is_null() ? 1u : 0u;
	result.F_EnumUnsigned = UnsignedEnum(descriptor) ? 1u : 0u;
	if (value.is_null() || result.F_Type == P::V_Unsupported)
	{
		return result;
	}
	switch (result.F_Type)
	{
		case P::V_Boolean:
			result.F_Boolean = value.get<bool>() ? 1u : 0u;
			break;
		case P::V_Integer:
			result.F_Integer = value.get<Int64>();
			break;
		case P::V_UnsignedInteger:
			result.F_UnsignedInteger = value.get<UInt64>();
			break;
		case P::V_Float:
			result.F_Float = value.get<Float64>();
			break;
		case P::V_String:
			result.F_String = call.arena.StringValue(ToUrsaString(value.get<std::string>()));
			break;
		case P::V_Enum:
			if (result.F_EnumUnsigned)
			{
				result.F_UnsignedInteger = value.get<UInt64>();
			}
			else
			{
				result.F_Integer = value.get<Int64>();
			}
			break;
		case P::V_Vector2:
		case P::V_Vector3:
		case P::V_Vector4:
		case P::V_Quaternion:
		case P::V_Color:
			result.F_Vector.F_X = value.at(0).get<Float32>();
			result.F_Vector.F_Y = value.at(1).get<Float32>();
			if (result.F_Type != P::V_Vector2)
			{
				result.F_Vector.F_Z = value.at(2).get<Float32>();
			}
			if (result.F_Type != P::V_Vector2 && result.F_Type != P::V_Vector3)
			{
				result.F_Vector.F_W = value.at(3).get<Float32>();
			}
			break;
		case P::V_Array:
		case P::V_List:
			if (value.size() > static_cast<Size>(std::numeric_limits<Int32>::max()))
			{
				throw std::runtime_error("Serialized collection exceeds the supported length");
			}
			result.F_ArraySize = static_cast<Int32>(value.size());
			break;
		case P::V_ObjectReference:
		case P::V_AssetReference:
		{
			EditorReferenceData reference;
			reference.kind = ReferenceKind(descriptor);
			reference.typeId = ToUrsaString(descriptor.value("TypeName", std::string{}));
			const auto descriptorKind = descriptor.value("Kind", std::string{});
			if (descriptorKind == "NativeMeshBinding" || descriptorKind == "NativeMaterialBinding")
			{
				const Json* binding = &value;
				if (descriptorKind == "NativeMaterialBinding")
				{
					if (!value.is_object() || !value.contains("value"))
					{
						throw std::runtime_error("Native Material binding slot is malformed");
					}
					binding = &value.at("value");
				}
				if (binding->is_null())
				{
					break;
				}
				if (!binding->is_object())
				{
					throw std::runtime_error("Native resource binding is not an object");
				}
				const auto bindingKind = binding->value("kind", std::string{});
				if (bindingKind == "asset")
				{
					reference.hasAsset = true;
					reference.asset =
					    B::TakeBindingResult(AssetReferenceFromJson(binding->at("asset"), "Serialized Resource"));
				}
				else if (bindingKind == "local")
				{
					reference.id = ToUrsaString(binding->at("id").get<std::string>());
				}
				else
				{
					throw std::runtime_error("Native Mesh binding kind is invalid");
				}
			}
			else if (reference.kind == K::V_Asset)
			{
				reference.hasAsset = true;
				reference.asset = B::TakeBindingResult(AssetReferenceFromJson(value, "SerializedProperty"));
			}
			else
			{
				const auto& data = value.at("$ursaReference");
				if (data.at("Kind").get<std::string>() != ReferenceName(reference.kind))
				{
					throw std::runtime_error("Saved reference kind differs from its property descriptor");
				}
				if (reference.kind <= K::V_Component)
				{
					reference.id = ToUrsaString(data.at("Id").get<std::string>());
				}
				else
				{
					const auto& resource = data.at("Resource");
					if ((reference.kind == K::V_Mesh || reference.kind == K::V_Material) &&
					    resource.value("kind", std::string{}) == "local")
					{
						reference.id = ToUrsaString(resource.at("id").get<std::string>());
					}
					else
					{
						reference.hasAsset = true;
						reference.asset = B::TakeBindingResult(AssetReferenceFromJson(
						    reference.kind == K::V_Mesh || reference.kind == K::V_Material ? resource.at("asset")
						                                                                   : resource,
						    "SerializedProperty"));
					}
				}
			}
			result.F_Reference = {1, WriteReference(call, reference)};
			break;
		}
		default:
			break;
	}
	return result;
}

nlohmann::json EditorServices::WriteValue(EditorInvocation& scope, const PropertyValue& value, const Json& descriptor,
                                          bool validateReference)
{
	const UInt32 type = PropertyType(descriptor);
	if (value.F_Type != type || type == P::V_Unsupported)
	{
		throw std::runtime_error("SerializedProperty accessor does not match its declared type");
	}
	if (value.F_IsNull)
	{
		if (descriptor.value("Kind", std::string{}) == "NativeMaterialBinding")
		{
			return Json{{"value", nullptr}, {"instantiated", false}};
		}
		if (type != P::V_String && type != P::V_ObjectReference && type != P::V_AssetReference && type != P::V_Array &&
		    type != P::V_List)
		{
			throw std::runtime_error("This serialized value cannot be null");
		}
		return nullptr;
	}
	switch (type)
	{
		case P::V_Boolean:
			return value.F_Boolean != 0;
		case P::V_Integer:
			return value.F_Integer;
		case P::V_UnsignedInteger:
			return value.F_UnsignedInteger;
		case P::V_Float:
			return value.F_Float;
		case P::V_String:
			if (!value.F_String.present)
			{
				throw std::runtime_error("StringValue is null without the null tag");
			}
			return ToStdString(B::ReadString(value.F_String));
		case P::V_Enum:
			if ((value.F_EnumUnsigned != 0) != UnsignedEnum(descriptor))
			{
				throw std::runtime_error("Enum signedness does not match its underlying type");
			}
			return value.F_EnumUnsigned ? Json(value.F_UnsignedInteger) : Json(value.F_Integer);
		case P::V_Vector2:
			return {value.F_Vector.F_X, value.F_Vector.F_Y};
		case P::V_Vector3:
			return {value.F_Vector.F_X, value.F_Vector.F_Y, value.F_Vector.F_Z};
		case P::V_Vector4:
		case P::V_Quaternion:
		case P::V_Color:
			return {value.F_Vector.F_X, value.F_Vector.F_Y, value.F_Vector.F_Z, value.F_Vector.F_W};
		case P::V_ObjectReference:
		case P::V_AssetReference:
		{
			if (!value.F_Reference.present)
			{
				throw std::runtime_error("ReferenceValue is null without the null tag");
			}
			auto reference = ReadReference(scope, value.F_Reference.F_value);
			const UInt32 expected = ReferenceKind(descriptor);
			if (reference.kind != expected &&
			    !(expected == K::V_Asset && reference.kind >= K::V_Asset && reference.hasAsset))
			{
				throw std::runtime_error("Reference does not match the serialized property kind");
			}
			if (validateReference)
			{
				reference = Resolve(scope, expected, reference.id, reference.asset);
			}
			if (expected == K::V_Asset)
			{
				return AssetReferenceToJson(reference.asset);
			}
			const auto descriptorKind = descriptor.value("Kind", std::string{});
			if (descriptorKind == "NativeMeshBinding" || descriptorKind == "NativeMaterialBinding")
			{
				Json binding = reference.hasAsset
				                   ? Json{{"kind", "asset"}, {"asset", AssetReferenceToJson(reference.asset)}}
				                   : Json{{"kind", "local"}, {"id", ToStdString(reference.id)}};
				return descriptorKind == "NativeMaterialBinding"
				           ? Json{{"value", std::move(binding)}, {"instantiated", false}}
				           : std::move(binding);
			}
			Json data{{"Kind", ReferenceName(expected)}, {"Id", ""}};
			if (expected <= K::V_Component)
			{
				data["Id"] = ToStdString(reference.id);
			}
			else if (expected == K::V_Mesh || expected == K::V_Material)
			{
				data["Resource"] = reference.hasAsset
				                       ? Json{{"kind", "asset"}, {"asset", AssetReferenceToJson(reference.asset)}}
				                       : Json{{"kind", "local"}, {"id", ToStdString(reference.id)}};
			}
			else
			{
				data["Resource"] = AssetReferenceToJson(reference.asset);
			}
			return Json{{"$ursaReference", std::move(data)}};
		}
		default:
			throw std::runtime_error("Use ArraySize and GetArrayElementAtIndex to edit collections");
	}
}

Result<EditorServices::PropertyState> EditorServices::GetProperty(B::BindingCall& call, UInt64 revision,
                                                                  const B::Utf8View& path)
{
	auto& scope = Scope(call);
	const String fieldPath = B::ReadString(path);
	const Json descriptor = Descriptor(scope, revision, fieldPath);
	const auto propertyValue = B::TakeBindingResult(ReadPropertyJson(scope, fieldPath));
	PropertyState result;
	result.F_Type = PropertyType(descriptor);
	Json element = descriptor;
	element["Kind"] = descriptor.value("ElementKind", std::string{});
	result.F_ElementType = PropertyType(element);
	result.F_ReferenceKind = ReferenceKind(descriptor);
	result.F_TypeName = call.arena.StringValue(ToUrsaString(descriptor.value("TypeName", std::string{})));
	const String fallbackFieldName = fieldPath.substr(fieldPath.find_last_of('/') + 1);
	const std::string fallbackDisplayName = ToStdString(fallbackFieldName);
	result.F_DisplayName = call.arena.StringValue(ToUrsaString(descriptor.value("DisplayName", fallbackDisplayName)));
	result.F_Hidden = descriptor.value("Hidden", false);
	result.F_HasRange = descriptor.contains("Minimum") && descriptor.contains("Maximum");
	if (result.F_HasRange)
	{
		result.F_Minimum = descriptor.at("Minimum").get<Float64>();
		result.F_Maximum = descriptor.at("Maximum").get<Float64>();
	}
	result.F_Hdr = descriptor.value("HDR", false);
	Vector<B::Utf8View> names;
	Vector<Int64> signedValues;
	Vector<UInt64> unsignedValues;
	if (result.F_Type == P::V_Enum && descriptor.contains("EnumValues") && descriptor.contains("EnumNumericValues"))
	{
		const auto& labels = descriptor.at("EnumValues");
		const auto& values = descriptor.at("EnumNumericValues");
		if (labels.size() != values.size())
		{
			throw std::runtime_error("Enum descriptor names and values have different lengths");
		}
		for (Size index = 0; index < labels.size(); ++index)
		{
			names.push_back(call.arena.StringValue(ToUrsaString(labels[index].get<std::string>())));
			if (UnsignedEnum(descriptor))
			{
				unsignedValues.push_back(values[index].get<UInt64>());
			}
			else
			{
				signedValues.push_back(values[index].get<Int64>());
			}
		}
	}
	result.F_EnumNames = call.arena.Array(names.data(), names.size());
	result.F_EnumSignedValues = call.arena.Array(signedValues.data(), signedValues.size());
	result.F_EnumUnsignedValues = call.arena.Array(unsignedValues.data(), unsignedValues.size());
	result.F_Value = ReadValue(call, propertyValue, descriptor);
	result.F_HasMultipleDifferentValues = descriptor.value("HasMultipleDifferentValues", false);
	result.F_HasMultipleDifferentArraySizes = descriptor.value("HasMultipleDifferentArraySizes", false);
	if ((result.F_Type == P::V_Array || result.F_Type == P::V_List) && descriptor.contains("ArraySize"))
	{
		const Size commonSize = descriptor.at("ArraySize").get<Size>();
		if (commonSize > static_cast<Size>(std::numeric_limits<Int32>::max()))
		{
			throw std::runtime_error("Serialized collection exceeds the supported common length");
		}
		result.F_Value.F_ArraySize = static_cast<Int32>(commonSize);
	}
	return Result<PropertyState>::Success(result);
}

Result<void> EditorServices::SetProperty(B::BindingCall& call, UInt64 revision, const B::Utf8View& path,
                                         const PropertyValue& value)
{
	auto& scope = Scope(call);
	const String fieldPath = B::ReadString(path);
	const auto descriptor = Descriptor(scope, revision, fieldPath);
	return SetPropertyValue(scope, fieldPath, WriteValue(scope, value, descriptor));
}

Result<void> EditorServices::ResizeArray(B::BindingCall& call, UInt64 revision, const B::Utf8View& path, Int32 size)
{
	auto& scope = Scope(call);
	const String fieldPath = B::ReadString(path);
	const auto descriptor = Descriptor(scope, revision, fieldPath);
	const auto type = PropertyType(descriptor);
	if ((type != P::V_Array && type != P::V_List) || size < 0 ||
	    static_cast<UInt64>(size) > scope.TransferBudget() / sizeof(PropertyValue))
	{
		throw std::runtime_error("Invalid serialized collection type or size");
	}
	if (scope.propertyGroup)
	{
		auto resized = scope.propertyGroup->ResizeCollection(fieldPath, static_cast<Size>(size));
		if (resized && std::find(scope.pendingPropertyPaths.begin(), scope.pendingPropertyPaths.end(), fieldPath) ==
		                   scope.pendingPropertyPaths.end())
		{
			scope.pendingPropertyPaths.push_back(fieldPath);
		}
		return resized;
	}
	auto property = B::TakeBindingResult(scope.properties->FindProperty(fieldPath));
	Json value = B::TakeBindingResult(property.Value());
	if (value.is_null())
	{
		value = Json::array();
	}
	Json element = descriptor;
	element["Kind"] = descriptor.value("ElementKind", std::string{});
	while (value.size() < static_cast<Size>(size))
	{
		value.push_back(DefaultValue(element));
	}
	while (value.size() > static_cast<Size>(size))
	{
		value.erase(value.end() - 1);
	}
	auto resized = property.SetValue(std::move(value));
	if (resized && std::find(scope.pendingPropertyPaths.begin(), scope.pendingPropertyPaths.end(), fieldPath) ==
	                   scope.pendingPropertyPaths.end())
	{
		scope.pendingPropertyPaths.push_back(fieldPath);
	}
	return resized;
}

Result<void> EditorServices::MoveArrayElement(B::BindingCall& call, UInt64 revision, const B::Utf8View& path,
                                              Int32 fromIndex, Int32 toIndex)
{
	RequireGui(call);
	auto& scope = Scope(call);
	scope.RequireProperties(revision);
	const String fieldPath = B::ReadString(path);
	const auto descriptor = Descriptor(scope, revision, fieldPath);
	const auto type = PropertyType(descriptor);
	if ((type != P::V_Array && type != P::V_List) || fromIndex < 0 || toIndex < 0)
	{
		throw std::runtime_error("Invalid serialized collection type or index");
	}
	if (scope.propertyGroup)
	{
		auto moved = scope.propertyGroup->MoveCollectionElement(fieldPath, static_cast<Size>(fromIndex),
		                                                        static_cast<Size>(toIndex));
		if (moved && std::find(scope.pendingPropertyPaths.begin(), scope.pendingPropertyPaths.end(), fieldPath) ==
		                 scope.pendingPropertyPaths.end())
		{
			scope.pendingPropertyPaths.push_back(fieldPath);
		}
		return moved;
	}
	auto current = ReadPropertyJson(scope, fieldPath);
	if (!current || !current.value.is_array() || static_cast<Size>(fromIndex) >= current.value.size() ||
	    static_cast<Size>(toIndex) >= current.value.size())
	{
		return Result<void>::Failure(current ? "Collection reorder index is outside the array" : current.error);
	}
	Json values = std::move(current.value);
	Json moved = std::move(values.at(static_cast<Size>(fromIndex)));
	if (fromIndex < toIndex)
	{
		for (Int32 index = fromIndex; index < toIndex; ++index)
		{
			values[static_cast<Size>(index)] = std::move(values[static_cast<Size>(index + 1)]);
		}
	}
	else
	{
		for (Int32 index = fromIndex; index > toIndex; --index)
		{
			values[static_cast<Size>(index)] = std::move(values[static_cast<Size>(index - 1)]);
		}
	}
	values[static_cast<Size>(toIndex)] = std::move(moved);
	return SetPropertyValue(scope, fieldPath, std::move(values));
}

Result<UInt64> EditorServices::UpdateProperties(B::BindingCall& call)
{
	auto& scope = Scope(call);
	scope.RequireProperties(scope.revision);
	if (scope.revision == std::numeric_limits<UInt64>::max())
	{
		throw std::runtime_error("SerializedObject revision capacity exhausted");
	}
	B::CompleteBindingResult(scope.propertyGroup ? scope.propertyGroup->Update() : scope.properties->Update());
	scope.pendingPropertyPaths.clear();
	return Result<UInt64>::Success(++scope.revision);
}

Result<bool> EditorServices::ApplyProperties(B::BindingCall& call, UInt64 revision)
{
	auto& scope = Scope(call);
	scope.RequireProperties(revision);
	const bool modified = HasPendingPropertyChanges(scope);
	const Vector<bool> changedTargets =
	    scope.propertyGroup ? scope.propertyGroup->PendingTargetChanges() : Vector<bool>{};
	if (modified && !scope.source.canEditTarget)
	{
		return Result<bool>::Failure("This Editor target is read-only");
	}
	B::CompleteBindingResult(scope.propertyGroup ? scope.propertyGroup->Apply() : scope.properties->Apply());
	if (modified && scope.propertyGroup && scope.source.commitPropertyGroup)
	{
		for (const String& path : scope.pendingPropertyPaths)
		{
			B::CompleteBindingResult(scope.source.commitPropertyGroup(*scope.propertyGroup, path, changedTargets));
		}
	}
	if (modified)
	{
		for (const auto& path : scope.pendingPropertyPaths)
		{
			if (std::find(scope.appliedPropertyPaths.begin(), scope.appliedPropertyPaths.end(), path) ==
			    scope.appliedPropertyPaths.end())
			{
				scope.appliedPropertyPaths.push_back(path);
			}
		}
	}
	scope.pendingPropertyPaths.clear();
	if (modified)
	{
		scope.changed = true;
		if (scope.source.markTargetDirty)
		{
			scope.source.markTargetDirty();
		}
		else if (scope.source.targetUsesDocument && scope.source.document)
		{
			scope.source.document->MarkDirty();
		}
	}
	return Result<bool>::Success(modified);
}

Result<bool> EditorServices::HasModifiedProperties(B::BindingCall& call, UInt64 revision)
{
	auto& scope = Scope(call);
	scope.RequireProperties(revision);
	return Result<bool>::Success(HasPendingPropertyChanges(scope));
}

Result<B::DataView> EditorServices::GetPropertyPaths(B::BindingCall& call, UInt64 revision)
{
	auto& scope = Scope(call);
	scope.RequireProperties(revision);
	return Result<B::DataView>::Success(B::WriteArray<B::Utf8View>(
	    call.arena, PropertyPaths(scope), [&](const String& value) { return call.arena.StringValue(value); }));
}

void EditorServices::DrawProperty(B::BindingCall& call, const String& path, const String& label)
{
	auto& scope = Scope(call);
	const auto fieldPath = call.arena.StringValue(path);
	auto state = B::TakeBindingResult(GetProperty(call, scope.revision, fieldPath));
	auto value = state.F_Value;
	ImGui::PushID(path.c_str());
	PropertyIdScope idScope;
	const auto descriptor = Descriptor(scope, scope.revision, path);
	const auto header = descriptor.value("Header", std::string{});
	if (!header.empty())
	{
		ImGui::SeparatorText(header.c_str());
	}
	const float spacing = descriptor.value("Space", 0.f);
	if (spacing > 0.f)
	{
		ImGui::Dummy({0.f, spacing * ImGui::GetFontSize() / 17.f});
	}
	const auto tooltip = descriptor.value("Tooltip", std::string{});
	const bool reference = state.F_Type == P::V_ObjectReference || state.F_Type == P::V_AssetReference;
	const bool collection = state.F_Type == P::V_Array || state.F_Type == P::V_List;
	if (!reference && !collection)
	{
		const int axes = state.F_Type == P::V_Vector2                                      ? 2
		                 : state.F_Type == P::V_Vector3                                    ? 3
		                 : state.F_Type == P::V_Vector4 || state.F_Type == P::V_Quaternion ? 4
		                                                                                   : 0;
		InspectorLayout::Prefix(label.c_str(), axes, tooltip.c_str());
	}
	const auto caption = call.arena.StringValue(reference ? label : String("##Value"));
	const bool mixedValue = state.F_HasMultipleDifferentValues != 0;
	scope.lastControlEdited = false;
	if (scope.propertyGroup &&
	    (state.F_Type == P::V_Vector2 || state.F_Type == P::V_Vector3 || state.F_Type == P::V_Vector4))
	{
		const int count = state.F_Type == P::V_Vector2 ? 2 : state.F_Type == P::V_Vector3 ? 3 : 4;
		Vector<PropertyState> components;
		for (int index = 0; index < count; ++index)
		{
			const String componentPath = path + "/" + ToUrsaString(std::to_string(index));
			components.push_back(
			    B::TakeBindingResult(GetProperty(call, scope.revision, call.arena.StringValue(componentPath))));
		}
		Vector<std::pair<String, Float32>> edits;
		ImGui::BeginGroup();
		ImGui::PushID(label.c_str());

		for (int index = 0; index < count; ++index)
		{
			ImGui::PushID(index);
			InspectorLayout::Axis(index, count);
			Float32 component = static_cast<Float32>(components[index].F_Value.F_Float);
			const bool mixed = components[index].F_HasMultipleDifferentValues != 0;
			const bool explicitSameValue = mixed && ExplicitMixedFloatInput(ImGui::GetID(""), component);
			ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed);
			const bool edited = ImGui::DragFloat("", &component, 0.05f, 0.f, 0.f, "%.5g");
			const bool committedSameValue = MixedFloatInputCommitted(explicitSameValue);
			if (edited || committedSameValue)
			{
				edits.emplace_back(path + "/" + ToUrsaString(std::to_string(index)), component);
			}
			ImGui::PopItemFlag();
			ImGui::PopID();
		}
		ImGui::PopID();
		ImGui::EndGroup();
		for (const auto& [componentPath, component] : edits)
		{
			PropertyValue edited;
			edited.F_Type = P::V_Float;
			edited.F_Float = component;
			B::CompleteBindingResult(SetProperty(call, scope.revision, call.arena.StringValue(componentPath), edited));
		}
		return;
	}
	switch (state.F_Type)
	{
		case P::V_Boolean:
			value.F_Boolean = B::TakeBindingResult(
			                      Toggle(call, caption, value.F_Boolean != 0, state.F_HasMultipleDifferentValues != 0))
			                      ? 1u
			                      : 0u;
			break;
		case P::V_Integer:
			value.F_Integer = B::TakeBindingResult(IntField(call, caption, value.F_Integer, mixedValue));
			break;
		case P::V_UnsignedInteger:
			value.F_UnsignedInteger =
			    B::TakeBindingResult(ULongField(call, caption, value.F_UnsignedInteger, mixedValue));
			break;
		case P::V_Float:
		{
			if (state.F_HasRange)
			{
				value.F_Float = B::TakeBindingResult(
				    SliderFloat(call, caption, value.F_Float, state.F_Minimum, state.F_Maximum, mixedValue));
			}
			else
			{
				value.F_Float = B::TakeBindingResult(FloatField(call, caption, value.F_Float, mixedValue));
			}
			if (scope.lastControlEdited && descriptor.contains("Minimum"))
			{
				value.F_Float = std::max(value.F_Float, descriptor.at("Minimum").get<Float64>());
			}
			break;
		}
		case P::V_String:
		{
			const auto text = value.F_IsNull ? call.arena.StringValue("") : value.F_String;
			if (descriptor.contains("TextAreaMinLines"))
			{
				const auto input = B::ReadString(text);
				Vector<char> buffer(input.size() + 4096, 0);
				std::copy(input.begin(), input.end(), buffer.begin());
				const int lines = 1 + static_cast<int>(std::count(input.begin(), input.end(), '\n'));
				const int minimum = std::clamp(descriptor.value("TextAreaMinLines", 1), 1, 100);
				const int maximum = std::clamp(descriptor.value("TextAreaMaxLines", minimum), minimum, 100);
				ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixedValue);
				scope.lastControlEdited = ImGui::InputTextMultiline(
				    "##Value", buffer.data(), buffer.size(),
				    {ImGui::CalcItemWidth(), ImGui::GetTextLineHeight() * std::clamp(lines, minimum, maximum) +
				                                 ImGui::GetStyle().FramePadding.y * 2.f});
				ImGui::PopItemFlag();
				if (scope.lastControlEdited)
				{
					value.F_String = call.arena.StringValue(String(buffer.data()));
				}
			}
			else
			{
				value.F_String = B::TakeBindingResult(TextField(call, caption, text, mixedValue));
			}
			if (scope.lastControlEdited)
			{
				value.F_IsNull = 0;
			}
			break;
		}
		case P::V_Enum:
		{
			const auto names = B::ReadArray<B::Utf8View, String>(state.F_EnumNames,
			                                                     [](const auto& name) { return B::ReadString(name); });
			const auto* signedValues = static_cast<const Int64*>(state.F_EnumSignedValues.data);
			const auto* unsignedValues = static_cast<const UInt64*>(state.F_EnumUnsignedValues.data);
			Int32 selected = -1;
			for (Size index = 0; index < names.size(); ++index)
			{
				if (value.F_EnumUnsigned ? unsignedValues[index] == value.F_UnsignedInteger
				                         : signedValues[index] == value.F_Integer)
				{
					selected = static_cast<Int32>(index);
				}
			}
			selected = B::TakeBindingResult(
			    Popup(call, caption, selected, state.F_EnumNames, state.F_HasMultipleDifferentValues != 0));
			if (selected >= 0)
			{
				if (value.F_EnumUnsigned)
				{
					value.F_UnsignedInteger = unsignedValues[selected];
				}
				else
				{
					value.F_Integer = signedValues[selected];
				}
			}
			break;
		}
		case P::V_Vector2:
		{
			const auto edited =
			    B::TakeBindingResult(Vector2Field(call, caption, {value.F_Vector.F_X, value.F_Vector.F_Y}));
			value.F_Vector = {edited.F_X, edited.F_Y, 0, 0};
			break;
		}
		case P::V_Vector3:
		{
			const auto edited = B::TakeBindingResult(
			    Vector3Field(call, caption, {value.F_Vector.F_X, value.F_Vector.F_Y, value.F_Vector.F_Z}));
			value.F_Vector = {edited.F_X, edited.F_Y, edited.F_Z, 0};
			break;
		}
		case P::V_Vector4:
			value.F_Vector = B::TakeBindingResult(Vector4Field(call, caption, value.F_Vector));
			break;
		case P::V_Quaternion:
		{
			const auto edited = B::TakeBindingResult(QuaternionField(
			    call, caption, {value.F_Vector.F_X, value.F_Vector.F_Y, value.F_Vector.F_Z, value.F_Vector.F_W}));
			value.F_Vector = {edited.F_X, edited.F_Y, edited.F_Z, edited.F_W};
			break;
		}
		case P::V_Color:
		{
			Float32 channels[]{value.F_Vector.F_X, value.F_Vector.F_Y, value.F_Vector.F_Z, value.F_Vector.F_W};
			ImGuiColorEditFlags flags = ImGuiColorEditFlags_NoInputs;
			if (state.F_Hdr)
			{
				flags |= ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float;
			}
			if (!descriptor.value("ColorAlpha", true))
			{
				flags |= ImGuiColorEditFlags_NoAlpha;
			}
			ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixedValue);
			scope.lastControlEdited = ImGui::ColorEdit4("##Value", channels, flags);
			ImGui::PopItemFlag();
			if (scope.lastControlEdited)
			{
				value.F_Vector = {channels[0], channels[1], channels[2], channels[3]};
			}
			break;
		}
		case P::V_ObjectReference:
		{

			ExpectedObjectTypeScope expectedObjectType(scope,
			                                           ToUrsaString(descriptor.value("TypeName", std::string{})));
			value.F_Reference =
			    B::TakeBindingResult(ObjectField(call, caption, value.F_Reference, state.F_ReferenceKind,
			                                     call.arena.StringValue(scope.expectedObjectType), mixedValue));
			value.F_IsNull = !value.F_Reference.present;
			break;
		}
		case P::V_AssetReference:
		{

			ExpectedAssetTypeScope expectedAssetType(scope, ToUrsaString(descriptor.value("TypeName", std::string{})));
			value.F_Reference =
			    B::TakeBindingResult(AssetField(call, caption, value.F_Reference, state.F_ReferenceKind,
			                                    call.arena.StringValue(scope.expectedAssetType), mixedValue));
			value.F_IsNull = !value.F_Reference.present;
			break;
		}
		case P::V_Array:
		case P::V_List:
		{
			Int32 size = value.F_ArraySize;
			const float available = ImGui::GetContentRegionAvail().x;
			const float sizeWidth = std::min(available * 0.4f, ImGui::GetFontSize() * 5.f);
			ImGui::SetNextItemOpen(false, ImGuiCond_Once);
			const bool expanded =
			    ImGui::TreeNodeEx("##Collection", ImGuiTreeNodeFlags_NoTreePushOnOpen, "%s", label.c_str());
			ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - sizeWidth);
			ImGui::SetNextItemWidth(sizeWidth);
			ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, state.F_HasMultipleDifferentArraySizes != 0);
			const bool resized = ImGui::InputInt("##Size", &size, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue);
			ImGui::PopItemFlag();
			if (resized && size >= 0)
			{
				B::CompleteBindingResult(ResizeArray(call, scope.revision, fieldPath, size));
			}
			if (!expanded)
			{
				return;
			}
			const auto refreshed = B::TakeBindingResult(GetProperty(call, scope.revision, fieldPath));
			for (Int32 index = 0; index < refreshed.F_Value.F_ArraySize; ++index)
			{
				const String elementPath = path + "/" + ToUrsaString(std::to_string(index));
				ImGui::PushID(elementPath.c_str());
				if (index > 0 && ImGui::SmallButton("^"))
				{
					if (scope.propertyGroup)
					{
						auto moved = scope.propertyGroup->MoveCollectionElement(path, index, index - 1);
						B::CompleteBindingResult(moved);
						if (std::find(scope.pendingPropertyPaths.begin(), scope.pendingPropertyPaths.end(), path) ==
						    scope.pendingPropertyPaths.end())
						{
							scope.pendingPropertyPaths.push_back(path);
						}
					}
					else
					{
						Json elements = B::TakeBindingResult(ReadPropertyJson(scope, path));
						std::swap(elements[index], elements[index - 1]);
						B::CompleteBindingResult(SetPropertyValue(scope, path, std::move(elements)));
					}
					ImGui::PopID();
					return;
				}
				if (index + 1 < refreshed.F_Value.F_ArraySize)
				{
					ImGui::SameLine();
					if (ImGui::SmallButton("v"))
					{
						if (scope.propertyGroup)
						{
							auto moved = scope.propertyGroup->MoveCollectionElement(path, index, index + 1);
							B::CompleteBindingResult(moved);
							if (std::find(scope.pendingPropertyPaths.begin(), scope.pendingPropertyPaths.end(), path) ==
							    scope.pendingPropertyPaths.end())
							{
								scope.pendingPropertyPaths.push_back(path);
							}
						}
						else
						{
							Json elements = B::TakeBindingResult(ReadPropertyJson(scope, path));
							std::swap(elements[index], elements[index + 1]);
							B::CompleteBindingResult(SetPropertyValue(scope, path, std::move(elements)));
						}
						ImGui::PopID();
						return;
					}
				}
				ImGui::SameLine();
				DrawProperty(call, elementPath, "Element " + ToUrsaString(std::to_string(index)));
				ImGui::PopID();
			}
			return;
		}
		default:
			ImGui::TextDisabled("%s: preserved unsupported field", label.c_str());
			return;
	}

	if (!scope.lastControlEdited)
	{
		return;
	}
	if (descriptor.contains("Minimum") && state.F_Type == P::V_Integer)
	{
		const auto limit = std::ceil(descriptor.at("Minimum").get<Float64>());
		if (limit >= -0x1p63 && limit < 0x1p63)
		{
			value.F_Integer = std::max(value.F_Integer, static_cast<Int64>(limit));
		}
	}
	const auto before = B::TakeBindingResult(ReadPropertyJson(scope, path));
	const auto after = WriteValue(scope, value, descriptor, false);
	if (before != after || (mixedValue && scope.lastControlEdited))
	{
		B::CompleteBindingResult(SetProperty(call, scope.revision, fieldPath, value));
	}
}

Result<void> EditorServices::PropertyField(B::BindingCall& call, UInt64 revision, const B::Utf8View& path,
                                           const B::Utf8View& label)
{
	RequireGui(call);
	auto& scope = Scope(call);
	scope.RequireProperties(revision);
	DrawProperty(call, B::ReadString(path), B::ReadString(label));
	return {};
}

Result<void> EditorServices::EulerAnglesPropertyField(B::BindingCall& call, UInt64 revision, const B::Utf8View& path,
                                                      const B::Utf8View& label)
{
	RequireGui(call);
	auto& scope = Scope(call);
	scope.RequireProperties(revision);
	if (!scope.propertyGroup)
	{
		return Result<void>::Failure("Euler multi-object editing requires a property group");
	}
	const String fieldPath = B::ReadString(path);
	if (PropertyType(Descriptor(scope, revision, fieldPath)) != P::V_Quaternion)
	{
		return Result<void>::Failure("Euler editing requires a Quaternion property");
	}
	const Json values = B::TakeBindingResult(scope.propertyGroup->TargetValues(fieldPath));
	Vector<Vec3> targetAngles;
	for (const auto& value : values)
	{
		if (!value.is_array() || value.size() != 4)
		{
			return Result<void>::Failure("Quaternion property has an invalid value");
		}
		targetAngles.push_back(UnityEulerAngles(
		    {value[0].get<Float32>(), value[1].get<Float32>(), value[2].get<Float32>(), value[3].get<Float32>()}));
	}
	const Vec3 primary = targetAngles[scope.propertyGroup->PrimaryIndex()];
	Float32 edited[3] = {primary.x, primary.y, primary.z};
	bool changed[3]{};
	const String caption = B::ReadString(label);
	ImGui::BeginGroup();
	ImGui::PushID(caption.c_str());
	InspectorLayout::Prefix(caption.c_str(), 3);
	for (int axis = 0; axis < 3; ++axis)
	{
		ImGui::PushID(axis);
		InspectorLayout::Axis(axis, 3);
		const bool mixed = std::any_of(targetAngles.begin(), targetAngles.end(),
		                               [&](Vec3 angle)
		                               {
			                               const Float32 values[] = {angle.x, angle.y, angle.z};
			                               return std::abs(std::remainder(values[axis] - edited[axis], 360.f)) > 0.001f;
		                               });
		const bool explicitSameValue = mixed && ExplicitMixedFloatInput(ImGui::GetID(""), edited[axis]);
		ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed);
		const bool modified = ImGui::DragFloat("", &edited[axis], 0.05f, 0.f, 0.f, mixed ? "%.3f" : "%.5g");
		changed[axis] = (modified || MixedFloatInputCommitted(explicitSameValue)) && std::isfinite(edited[axis]);
		ImGui::PopItemFlag();
		ImGui::PopID();
	}
	ImGui::PopID();
	ImGui::EndGroup();
	if (!changed[0] && !changed[1] && !changed[2])
	{
		return {};
	}
	Json candidates = Json::array();
	for (Vec3 angle : targetAngles)
	{
		if (changed[0])
		{
			angle.x = edited[0];
		}
		if (changed[1])
		{
			angle.y = edited[1];
		}
		if (changed[2])
		{
			angle.z = edited[2];
		}
		const Quat rotation = UnityEulerQuaternion(angle);
		candidates.push_back({rotation.x, rotation.y, rotation.z, rotation.w});
	}
	auto staged = scope.propertyGroup->SetTargetValues(fieldPath, candidates);
	if (staged && std::find(scope.pendingPropertyPaths.begin(), scope.pendingPropertyPaths.end(), fieldPath) ==
	                  scope.pendingPropertyPaths.end())
	{
		scope.pendingPropertyPaths.push_back(fieldPath);
	}
	return staged;
}

Result<bool> EditorServices::DrawDefaultInspector(B::BindingCall& call, UInt64 revision)
{
	RequireGui(call);
	auto& scope = Scope(call);
	scope.RequireProperties(revision);
	for (const auto& path : PropertyPaths(scope))
	{
		const auto descriptor = Descriptor(scope, scope.revision, path);
		if (!descriptor.value("Hidden", false))
		{
			DrawProperty(
			    call, path,
			    ToUrsaString(descriptor.value("DisplayName", ToStdString(path.substr(String("/Fields/").size())))));
		}
	}
	return ApplyProperties(call, revision);
}

} // namespace Ursa::Editor::Bindings
