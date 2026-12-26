#pragma once

#include <Workspace/ProjectWorkspace.hpp>
#include <Serialization/ResourceSession.hpp>
#include <Vfs/VirtualPath.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <typeindex>

namespace Ursa
{
class ComponentRegistry;
}

namespace Ursa::Editor
{
struct InspectorEditGesture
{
	UInt32 widget = 0;
	UInt64 selectionRevision = 0;

	bool operator!=(const InspectorEditGesture& other) const
	{
		return widget != other.widget || selectionRevision != other.selectionRevision;
	}
};

struct InspectorEditCapture
{
	nlohmann::json image;
	UInt64 revision = 0;
	InspectorEditGesture gesture;
};

using DocumentWriter = std::function<Result<void>(VirtualFileSystem&, const VirtualPath&, ResourceId)>;

class EditorDocument final
{
public:
	static Result<std::unique_ptr<EditorDocument>> Create(ResourceKind documentKind, ResourceId documentId,
	                                                      VirtualPath documentPath, DocumentWriter documentWriter);

	ResourceKind Kind() const
	{
		return kind;
	}

	ResourceId Id() const
	{
		return id;
	}

	const VirtualPath& Path() const
	{
		return path;
	}

	void SetPath(VirtualPath newPath)
	{
		this->path = std::move(newPath);
		MarkDirty();
	}

	bool Dirty() const
	{
		return dirty;
	}

	void MarkDirty();

	UInt64 Revision() const
	{
		return revision;
	}

	UInt64 SaveVersion() const
	{
		return saveVersion;
	}

	template <class T> void SetPayload(std::shared_ptr<T> value)
	{
		payload = std::move(value);
		payloadType = std::type_index(typeid(T));
	}

	template <class T> std::shared_ptr<T> Payload() const
	{
		return payloadType == std::type_index(typeid(T)) ? std::static_pointer_cast<T>(payload) : nullptr;
	}

private:
	EditorDocument(ResourceKind documentKind, ResourceId documentId, VirtualPath documentPath,
	               DocumentWriter documentWriter)
	    : kind(documentKind), id(documentId), path(std::move(documentPath)), writer(std::move(documentWriter))
	{
	}

	friend class EditorDocuments;

	ResourceKind kind;
	ResourceId id;
	VirtualPath path;
	DocumentWriter writer;
	bool dirty = false;
	UInt64 revision = 0;
	UInt64 saveVersion = 0;

	struct InspectorStep
	{
		nlohmann::json undo;
		nlohmann::json redo;
	};

	void InvalidateInspectorHistory();
	void FinishInspectorGesture();
	void UpdateInspectorDirty();

	Vector<InspectorStep> inspectorHistory;
	Size inspectorCursor = 0;
	std::optional<Size> inspectorSavePoint{0};
	nlohmann::json inspectorState;
	std::optional<InspectorEditCapture> inspectorGesture;
	std::optional<InspectorEditCapture> inspectorPicker;
	bool inspectorCaptureActive = false;
	bool inspectorDirtyRequested = false;

	std::shared_ptr<void> payload;
	std::type_index payloadType{typeid(void)};
};

enum class UnsavedChoice
{
	Save,
	Discard,
	Cancel
};

class EditorDocuments final
{
public:
	static Result<std::unique_ptr<EditorDocuments>> Create(ProjectWorkspace& projectWorkspace);

	Result<void> RequestOpen(std::unique_ptr<EditorDocument> document);

	Result<void> RequestClose();

	Result<void> ResolvePrompt(UnsavedChoice choice);

	Result<void> SaveCurrent();

	Result<void> RefreshResources();

	Result<void> RenameCurrent(const VirtualPath& path);

	Result<void> FollowMovedSource();

	void SetSaveBlocked(bool blocked);

	// Called around the Inspector only, after Hierarchy commands have completed.
	InspectorEditCapture BeginInspectorEdit(EditorDocument& document, const ComponentRegistry& registry,
	                                        InspectorEditGesture gesture, bool inspecting);
	void EndInspectorEdit(EditorDocument& document, const ComponentRegistry& registry, InspectorEditCapture before,
	                      InspectorEditGesture gesture, bool published, bool pickerActive = false);

	bool CanReplayInspectorEdit(bool redo) const;
	Result<void> ReplayInspectorEdit(ComponentRegistry& registry, bool redo);

	void DrawUnsavedPrompt();

	bool PromptPending() const
	{
		return promptPending;
	}

	EditorDocument* Current() const
	{
		return current.get();
	}

	ResourceSession& Session() const
	{
		return *sessions.back();
	}

	const String& LastError() const
	{
		return lastError;
	}

private:
	explicit EditorDocuments(ProjectWorkspace& projectWorkspace) : workspace(projectWorkspace)
	{
	}

	void FinishPending();

	ProjectWorkspace& workspace;
	std::unique_ptr<EditorDocument> current;
	std::unique_ptr<EditorDocument> pending;
	bool pendingClose = false;
	bool promptPending = false;
	bool saveBlocked = false;
	String lastError;
	Vector<std::unique_ptr<ResourceSession>> sessions;
};
} // namespace Ursa::Editor
