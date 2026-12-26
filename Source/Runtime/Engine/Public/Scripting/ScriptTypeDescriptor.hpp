#pragma once

#include <Core/Containers.hpp>
#include <Serialization/ResourceId.hpp>
#include <Vfs/VirtualFileSystem.hpp>

namespace Ursa
{
struct ScriptFieldTypeDescriptor
{
	String name;
	String kind;
	String elementKind;
	String typeName;
	String defaultValueJson;
	String elementTypeName;
	Vector<String> enumValues;
	Vector<String> enumNumericValuesJson;
	String enumUnderlyingType;
	Vector<String> formerNames;
	// Editor presentation only, never part of the stored field types.
	String inspectorMetadataJson;
};

enum class ScriptAssemblyGroup
{
	Game,
	Editor
};

enum class ScriptTypeKind
{
	Behaviour,
	ScriptableObject,
	ScriptedImporter,
	AssetPostprocessor
};

struct ScriptTypeDescriptor
{
	ResourceId sourceGuid;
	String scriptType;
	UInt32 version = 1;
	UInt64 localFileId = 0;
	String clrTypeName;
	VirtualPath sourcePath;
	ScriptAssemblyGroup group = ScriptAssemblyGroup::Game;
	// Ordered base-to-derived, then by declaration within each type.
	Vector<ScriptFieldTypeDescriptor> fields;
	ScriptTypeKind kind = ScriptTypeKind::Behaviour;
	bool isRenderPipeline = false;
	String createAssetMenuName;
	String createAssetFileName;
	Int32 createAssetMenuOrder = 0;
	Vector<String> baseTypeNames;
};
} // namespace Ursa
