#include <Application/EditorApplication.hpp>
#include "CaptureCliAcceptance.hpp"
#include <Assets/SceneDraft.hpp>
#include <Rendering/Pipeline/GraphicsSettings.hpp>
#include <ScriptableAssets/ScriptableAssetFile.hpp>
#include <Core/StringInterop.hpp>
#include <imgui_internal.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#if defined(_WIN32)
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#endif

namespace
{
using namespace Ursa;
using namespace Ursa::Editor;

template <class T> T Take(Result<T> result)
{
	if (!result)
	{
		throw std::runtime_error(ToStdString(result.error));
	}
	return std::move(result.value);
}

void Done(Result<void> result)
{
	if (!result)
	{
		throw std::runtime_error(ToStdString(result.error));
	}
}

void Expect(bool value, const char* message)
{
	if (!value)
	{
		throw std::runtime_error(message);
	}
}

constexpr const char* pipelineSource = R"(
using System.Collections.Generic;
using Ursa;
using Ursa.Rendering;
[CreateAssetMenu(MenuName = "Rendering/SRP Acceptance Pipeline", FileName = "AcceptancePipeline")]
public sealed class AcceptancePipelineAsset : RenderPipelineAsset
{
    public bool enabled;
    protected override RenderPipeline CreatePipeline() => new AcceptancePipeline(enabled);
}
public sealed class AcceptancePipeline : RenderPipeline
{
    private readonly bool enabled;
    private readonly CommandBuffer commands = new("Editor acceptance camera colors");
    public AcceptancePipeline(bool value) => enabled = value;
    public override void Render(ScriptableRenderContext context, List<Ursa.Rendering.Camera> cameras)
    {
        foreach (var camera in cameras)
        {
            context.SetupCameraProperties(camera);
            commands.Clear();
            var color = !enabled ? new Vector4(0, 0, 0, 1) : camera.Type switch
            {
                CameraType.SceneView => new Vector4(0.1f, 0.8f, 0.3f, 1),
                CameraType.Preview => new Vector4(0.85f, 0.25f, 0.6f, 1),
                _ => new Vector4(0.15f, 0.3f, 0.9f, 1)
            };
            commands.ClearTarget(true, true, false, color);
            context.ExecuteCommandBuffer(commands);
            context.Submit();
        }
    }
    protected override void Dispose(bool disposing) => commands.Dispose();
}
)";

constexpr const char* previewSource = R"(
using Ursa;
using Ursa.Editor;
[CustomEditor(typeof(Material))]
public sealed class AcceptanceMaterialEditor : Inspector
{
    private PreviewRenderUtility? preview;
    private Mesh? mesh;
    public override void OnEnable()
    {
        preview = new PreviewRenderUtility();
        mesh = Mesh.Create();
        mesh.SetData(new MeshData { Positions = new[] { new Vector3(-.5f, -.5f, 0), new Vector3(.5f, -.5f, 0), new Vector3(0, .5f, 0) },
            Indices = new uint[] { 0, 1, 2 }, SubMeshes = new[] { new SubMesh(0, 3) } });
    }
    public override void OnDisable() { mesh?.Destroy(); mesh = null; preview?.Cleanup(); preview = null; }
    public override bool HasPreviewGUI() => true;
    public override bool RequiresConstantRepaint() => true;
    public override string GetInfoString() => "Managed Preview through active SRP";
    public override void OnPreviewGUI(Rect rect)
    {
        preview!.BeginPreview(rect);
        preview.DrawMesh(mesh!, (Material)Target);
        preview.EndPreview();
    }
}
)";

class AcceptanceEditor final : public EditorApplication
{
public:
	explicit AcceptanceEditor(std::filesystem::path output) : evidence(std::move(output))
	{
		SetStartupAsset(Take(VirtualPath::Parse("prj:MaterialShowcase.ursascene")));
	}

	bool Verified() const
	{
		return verified;
	}

protected:
	Result<void> OnStart() override
	{
		// Includes external capture processes and diagnostic builds in Debug.
		deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1200);
		return EditorApplication::OnStart();
	}

	Result<void> OnGui() override
	{
		auto result = EditorApplication::OnGui();
		if (!result)
		{
			return result;
		}
		try
		{
			const auto now = std::chrono::steady_clock::now();
			if (now >= nextProgress)
			{
				std::ofstream(evidence / "Progress.json") << nlohmann::json{
				    {"phase", phase},
				    {"assetPending", AssetWorkPending()},
				    {"compilationPending", ScriptCompilationPending()},
				    {"renderReady", EditingRenderReady()},
				    {"assetStatus", ToStdString(AssetStatus())},
				    {"scriptStatus", ToStdString(ScriptStatus())},
				    {"inspectorStatus",
				     ToStdString(InspectorStatus())}}.dump(2);
				nextProgress = now + std::chrono::seconds(2);
			}
			if (std::chrono::steady_clock::now() > deadline)
			{
				throw std::runtime_error("SRP acceptance timed out at phase " + std::to_string(phase) + ": " +
				                         ToStdString(AssetStatus()) + "; " + ToStdString(ScriptStatus()) + "; " +
				                         ToStdString(InspectorStatus()));
			}
			// Periodic source/IDE discovery can always have another job queued. Wait
			// for actual compilation and render readiness, not a gap in read-only polling.
			if (AssetWorkPending() || ScriptCompilationPending() || !EditingRenderReady() || ++settledFrames < 4)
			{
				return {};
			}
			auto& files = Workspace()->Index().Filesystem();
			switch (phase)
			{
				case 0:
				{
					draft = Documents()->Current()->Payload<SceneDraft>();
					Expect(bool(draft), "Demo Scene document was not opened");
					marker = Take(draft->GetScene().CreateGameObject("Unsaved SRP acceptance marker"));
					Documents()->Current()->MarkDirty();
					Activate("##MainMenuBar", "Assets");
					Next();
					break;
				}
				case 1:
					Activate("##Menu_00", "Create");
					Next();
					break;
				case 2:
					Activate("##Menu_01", "Rendering/SRP Acceptance Pipeline");
					Next();
					break;
				case 3:
				{
					if (!Take(files.Exists(assetPath)))
					{
						if (settledFrames > 8)
						{
							Capture("CreatePending.png");
							Expect(++createAttempts <= 2,
							       "Create menu activation did not create its asset; see CreatePending.png");
							ImGui::ClosePopupsOverWindow(ImGui::FindWindowByName("##MainMenuBar"), false);
							Activate("##MainMenuBar", "Assets");
							phase = 1;
							settledFrames = 0;
						}
						return {};
					}
					const auto* selected = SelectionState().PrimaryEntry();
					if (!selected || selected->IsMissing() || selected->assetPath != assetPath)
					{
						SelectProjectItem("AcceptancePipeline.ursaasset", "AcceptancePipeline.ursaasset");
						return {};
					}
					guid = Take(Workspace()->Database()->Metadata(assetPath)).guid;
					Expect(!Asset().Payload()["Fields"]["enabled"].get<bool>(), "Created asset lost its default");
					SetStartupWindow("Inspector");
					Capture("01Created.png");
					auto* inspector = ImGui::FindWindowByName("Inspector");
					Expect(inspector != nullptr, "Created asset Inspector was not visible");
					ImGui::FocusWindow(inspector);
					ImGui::ActivateItemByID(ImHashStr("enabled", 0, ImHashStr("/Fields/enabled", 0, inspector->ID)));
					Next();
					break;
				}
				case 4:
					Expect(!Asset().Payload()["Fields"]["enabled"].get<bool>(), "Unsaved UI edit changed the source");
					Activate("Inspector", "Save ScriptableObject");
					Next();
					break;
				case 5:
					Expect(Asset().Payload()["Fields"]["enabled"].get<bool>(),
					       "Inspector widget did not save its field");
					Capture("02Saved.png");
					Activate("##MainMenuBar", "Window");
					Next();
					break;
				case 6:
					Activate("##Menu_00", "Project Graphics Settings");
					Next();
					break;
				case 7:
					Activate("Project Graphics Settings", "##DefaultRenderPipeline");
					Next();
					break;
				case 8:
					Activate("##Combo_00", assetPath.ToString() + "##" + guid.ToString());
					Next();
					break;
				case 9:
					Activate("Project Graphics Settings", "Apply Graphics Settings");
					Next();
					break;
				case 10:
					Expect(InspectorStatus().empty(),
					       ("Graphics/viewport diagnostic: " + ToStdString(InspectorStatus())).c_str());
					Expect(Take(Rendering::ReadGraphicsSettings(files)).renderPipeline.guid == guid,
					       "Graphics widgets did not apply the created pipeline");
					FocusPanel("Scene");
					Capture("03Scene.png");
					if (!SelectProjectItem("AcceptanceMaterial.ursamat", "AcceptanceMaterial.ursamat"))
					{
						return {};
					}
					Next();
					break;
				case 11:
					if (!SelectProjectItem("AcceptanceMaterial.ursamat", "AcceptanceMaterial.ursamat"))
					{
						return {};
					}
					Capture("ProjectSelection.png");
					Next();
					break;
				case 12:
					if (!InspectorPreview() || !InspectorPreview()->State().HasImage())
					{
						Expect(settledFrames < 30, "Material selection opened no preview; see ProjectSelection.png");
						return {};
					}
					SetStartupWindow("Material Preview");
					previewPipelineVersion = InspectorPreview()->State().DisplayedTarget().pipelineVersion;
					Expect(InspectorPreview()->State().Target().custom,
					       "Active SRP did not use the registered managed Preview provider");
					Expect(InspectorPreview()->ImageRect().width > 0 && InspectorPreview()->ImageRect().height > 0,
					       "Inspector Preview has no image region");
					Capture("04Preview.png");
					QueuePlayToggle();
					Next();
					break;
				case 13:
					if (!RunningScene())
					{
						if (settledFrames == 4)
						{
							std::cout << "Waiting for Play: document="
							          << Documents()->Current()->Path().ToString().c_str()
							          << " prompt=" << Documents()->PromptPending()
							          << " scriptWork=" << ScriptWorkPending() << '\n'
							          << std::flush;
						}
						return {};
					}
					FocusPanel("Game");
					Capture("05Game" + ToUrsaString(std::to_string(runs)) + ".png");
					if (runs == 0)
					{
						Take(Take(RunningScene()->CreateGameObject("Capture simulation probe"))
						         ->AddComponent<PauseProbe>(simulationUpdates));
						Activate("##EditorToolbar", "Pause");
						phase = 23;
						settledFrames = 0;
					}
					else
					{
						Next();
					}
					break;
				case 14:
					if (runs == 0)
					{
						Expect(!PlayPaused() && simulationUpdates > pausedUpdates,
						       "Resume did not restart simulation after capture");
					}
					QueuePlayToggle();
					Next();
					break;
				case 15:
					if (RunningScene())
					{
						return {};
					}
					Expect(Documents()->Current()->Dirty() && Take(marker->Name()) == "Unsaved SRP acceptance marker",
					       "Run/Stop lost an unsaved editing object");
					if (++runs < 3)
					{
						QueuePlayToggle();
						phase = 13;
						settledFrames = 0;
						break;
					}
					FinishScriptJobs();
					std::ofstream(Workspace()->ProjectRoot() / "Assets/AcceptancePipeline.cs", std::ios::app)
					    << "\n// Stop reload acceptance\n";
					Done(CompileScripts());
					Next();
					break;
				case 16:
				{
					// Compilation can finish before the managed provider publishes its first new frame.
					const auto& preview = InspectorPreview()->State();
					if (!preview.HasImage() || preview.IsStale() ||
					    preview.Target().pipelineVersion <= previewPipelineVersion ||
					    preview.DisplayedTarget().pipelineVersion != preview.Target().pipelineVersion)
					{
						if (settledFrames < 60)
						{
							return {};
						}
						throw std::runtime_error(
						    "Preview did not publish the reloaded pipeline: previous=" +
						    std::to_string(previewPipelineVersion) +
						    ", target=" + std::to_string(preview.Target().pipelineVersion) +
						    ", displayed=" + std::to_string(preview.DisplayedTarget().pipelineVersion) + ", stale=" +
						    std::to_string(preview.IsStale()) + ", diagnostic=" + ToStdString(preview.Diagnostic()));
					}
				}
					Expect(Asset().Payload()["Fields"]["enabled"].get<bool>() &&
					           Take(Rendering::ReadGraphicsSettings(files)).renderPipeline.guid == guid,
					       "Reload lost the saved field or pipeline selection");
					window->Resize(1100, 760);
#if defined(_WIN32)
					minimizedOwner = this;
					minimizedRenderCount = InspectorPreview()->RenderCount();
					minimizedTime = InspectorPreview()->ViewingTime();
					restoreWindow = glfwGetWin32Window(static_cast<GLFWwindow*>(Detail::WindowAccess::Native(*window)));
					restoreTimer = SetTimer(restoreWindow, 0, 300, RestorePreviewWindow);
					Expect(restoreTimer != 0, "Cannot schedule preview minimize/restore test");
					window->Minimize();
#else
					minimizedVerified = true;
#endif
					FocusPanel("Scene");
					Capture("06ReloadedScene.png");
					Next();
					break;
				case 17:
#if defined(_WIN32)
					glfwHideWindow(static_cast<GLFWwindow*>(Detail::WindowAccess::Native(*window)));
#endif
					Expect(minimizedVerified, "Minimized Editor rendered or advanced Inspector Preview");
					Expect(!ImGui::FindWindowByName("Material Preview"),
					       "Legacy entry created a duplicate preview window");
					Expect(InspectorStatus().empty(), "Viewport pipeline reported an Inspector diagnostic");
					Activate("Project Graphics Settings", "##DefaultRenderPipeline");
					Next();
					break;
				case 18:
					Activate("##Combo_00", "Default Universal");
					Next();
					break;
				case 19:
					Activate("Project Graphics Settings", "Apply Graphics Settings");
					Next();
					break;
				case 20:
					Expect(!Take(Rendering::ReadGraphicsSettings(files)).renderPipeline.guid,
					       "Clearing the Graphics selection did not restore default Universal");
					Capture("07DefaultUniversal.png");
					Done(Documents()->SaveCurrent());
					Next();
					break;
				case 21:
					verified = true;
					window->RequestClose();
					break;
				case 23:
					if (!PlayPaused())
					{
						return {};
					}
					pausedUpdates = simulationUpdates;
					selectionBeforeCapture = SelectionState();
					captureFuture = std::async(std::launch::async, [this]
					                           { return Test::RunCaptureCli(evidence / "08OnDemandPause.png"); });
					Next();
					break;
				case 24:
					if (captureFuture.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
					{
						return {};
					}
					firstCapture = Take(captureFuture.get());
					CheckCapture(firstCapture);
					std::ofstream(evidence / "08OnDemandPause.result.json")
					    << Diagnostics::SerializeCaptureResult(firstCapture).c_str();
					captureFuture = std::async(std::launch::async, [this]
					                           { return Test::RunCaptureCli(evidence / "09OnDemandRepeat.png"); });
					Next();
					break;
				case 25:
				{
					if (captureFuture.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
					{
						return {};
					}
					const auto repeated = Take(captureFuture.get());
					CheckCapture(repeated);
					Expect(repeated.frameSerial > firstCapture.frameSerial &&
					           repeated.request.requestId != firstCapture.request.requestId,
					       "Repeated external CLI request did not capture another completed Editor frame");
					std::ofstream(evidence / "09OnDemandRepeat.result.json")
					    << Diagnostics::SerializeCaptureResult(repeated).c_str();
					Activate("##EditorToolbar", "Pause");
					phase = 14;
					settledFrames = 0;
					break;
				}
			}
		}
		catch (const std::exception& error)
		{
			return Result<void>::Failure(ToUrsaString(error.what()));
		}
		return {};
	}

	void OnStop() override
	{
#if defined(_WIN32)
		if (restoreTimer)
		{
			KillTimer(restoreWindow, restoreTimer);
			restoreTimer = 0;
		}
		if (minimizedOwner == this)
		{
			minimizedOwner = nullptr;
		}
#endif
	}

private:
	void QueuePlayToggle()
	{
		// The toolbar rejects Run/Stop while background discovery is active.
		// Drain it before queuing; requestRun then prevents another check next frame.
		FinishScriptJobs();
		RequestPlayToggle();
	}

#if defined(_WIN32)
	static inline AcceptanceEditor* minimizedOwner = nullptr;
	HWND restoreWindow = nullptr;
	UINT_PTR restoreTimer = 0;

	static void CALLBACK RestorePreviewWindow(HWND target, UINT, UINT_PTR timerId, DWORD)
	{
		KillTimer(target, timerId);
		if (minimizedOwner)
		{
			auto& owner = *minimizedOwner;
			owner.restoreTimer = 0;
			owner.minimizedVerified = owner.InspectorPreview()->RenderCount() == owner.minimizedRenderCount &&
			                          owner.InspectorPreview()->ViewingTime() == owner.minimizedTime;
			owner.window->Restore();
			// Let the restored size reach GLFW before hiding this acceptance window.
			// Hiding from the timer can leave a zero framebuffer and strand WaitEvents.
			owner.window->Resize(1100, 760);
			glfwPostEmptyEvent();
			minimizedOwner = nullptr;
		}
	}
#endif
	bool minimizedVerified = false;
	UInt64 minimizedRenderCount = 0;
	Float64 minimizedTime = 0;

	class PauseProbe final : public Component
	{
	public:
		explicit PauseProbe(UInt64& counter) : updates(counter)
		{
		}

		Result<void> Update(const FrameContext&) override
		{
			++updates;
			return {};
		}

	private:
		UInt64& updates;
	};

	void CheckCapture(const Diagnostics::CaptureResult& result)
	{
		Expect(result.Succeeded() && result.request.pid == Diagnostics::CaptureProcessId() &&
		           result.width == window->FramebufferWidth() && result.height == window->FramebufferHeight(),
		       "External CLI did not return the current Editor framebuffer");
		Expect(PlayPaused() && simulationUpdates == pausedUpdates && Documents()->Current()->Dirty(),
		       "Capturing resumed simulation or changed Dirty state");
		const auto& selected = SelectionState();
		Expect(selected.kind == selectionBeforeCapture.kind && selected.objectId == selectionBeforeCapture.objectId &&
		           selected.documentId == selectionBeforeCapture.documentId &&
		           selected.assetPath == selectionBeforeCapture.assetPath,
		       "Capturing changed the Editor selection");
	}

	std::future<Result<Diagnostics::CaptureResult>> captureFuture;
	Diagnostics::CaptureResult firstCapture;
	EditorSelectionContext selectionBeforeCapture;
	UInt64 simulationUpdates = 0;
	UInt64 pausedUpdates = 0;

	void Next()
	{
		std::cout << "Completed UI phase " << phase++ << '\n';
		settledFrames = 0;
	}

	void Capture(const String& name)
	{
		Done(SetFrameCapture(evidence / PathFromUrsaString(name), 2));
	}

	void FocusPanel(const char* name)
	{
		auto* panel = ImGui::FindWindowByName(name);
		if (panel && panel->DockNode && panel->DockNode->TabBar)
		{
			if (auto* tab = ImGui::TabBarFindTabByID(panel->DockNode->TabBar, panel->TabId))
			{
				ImGui::TabBarQueueFocus(panel->DockNode->TabBar, tab);
			}
		}
		SetStartupWindow(name);
	}

	ScriptableAsset Asset()
	{
		return Take(LoadScriptableAssetSource(Workspace()->Index().Filesystem(), assetPath, guid));
	}

	void Activate(const char* windowName, const String& label)
	{
		auto* target = ImGui::FindWindowByName(windowName);
		if (!target && std::string(windowName).find("##") == 0)
		{
			for (auto* candidate : GImGui->Windows)
			{
				if (candidate->Active &&
				    std::string(candidate->Name).find(std::string(windowName).substr(2)) != std::string::npos)
				{
					target = candidate;
					break;
				}
			}
		}
		if (!target || !target->Active)
		{
			std::cerr << "Navigation activation=" << GImGui->NavActivateId << ", submitted menus:";
			for (const auto menu : GImGui->MenusIdSubmittedThisFrame)
			{
				std::cerr << ' ' << menu;
			}
			for (auto* candidate : GImGui->Windows)
			{
				if (candidate->Active && std::string(candidate->Name).find("Menu") != std::string::npos)
				{
					std::cerr << " active=" << candidate->Name;
				}
			}
			std::cerr << '\n';
			throw std::runtime_error(std::string("Expected interactive window is not active: ") + windowName);
		}
		ImGui::FocusWindow(target);
		const ImGuiID seed =
		    std::string(windowName) == "##MainMenuBar" ? ImHashStr("##MenuBar", 0, target->ID) : target->ID;
		ImGui::ActivateItemByID(ImHashStr(label.c_str(), 0, seed));
		std::cout << "Activate " << windowName << '/' << label.c_str() << " id=" << GImGui->NavNextActivateId << '\n';
	}

	bool SelectProjectItem(const char* path, const char* label)
	{
		auto* projectWindow = ImGui::FindWindowByName("Project");
		if (projectWindow && projectWindow->DockId)
		{
			ImGui::SetWindowDock(projectWindow, 0, ImGuiCond_Always);
			ImGui::SetWindowPos(projectWindow, {20, 80});
			ImGui::SetWindowSize(projectWindow, {600, 600});
			FocusPanel("Project");
			return false;
		}
		for (auto* target : GImGui->Windows)
		{
			if (target->Active && std::string(target->Name).find("ProjectFolderContents") != std::string::npos &&
			    std::string(target->Name).find("ProjectBreadcrumbs") == std::string::npos)
			{
				ImGui::FocusWindow(target);
				const ImGuiID item = ImHashStr(label, 0, ImHashStr(path, 0, target->ID));
				ImGui::SetFocusID(item, target);
				ImGui::ActivateItemByID(item);
				return true;
			}
		}
		FocusPanel("Project");
		return false;
	}

	const VirtualPath assetPath = Take(VirtualPath::Parse("prj:AcceptancePipeline.ursaasset"));
	std::filesystem::path evidence;
	std::chrono::steady_clock::time_point deadline;
	std::chrono::steady_clock::time_point nextProgress;
	std::shared_ptr<SceneDraft> draft;
	GameObject::Ptr marker;
	ResourceId guid;
	UInt32 phase = 0;
	UInt32 settledFrames = 0;
	UInt32 createAttempts = 0;
	UInt32 runs = 0;
	UInt64 previewPipelineVersion = 0;
	bool verified = false;
};
} // namespace

int main(int count, char** arguments)
{
	std::cout << std::unitbuf;
	try
	{
		Expect(count == 3, "Expected Demo project and evidence output root");
		const auto root =
		    std::filesystem::u8path(arguments[2]) / ToStdString(ResourceId::Generate().ToString().substr(0, 8));
		std::filesystem::create_directories(root);
		std::filesystem::copy(std::filesystem::u8path(arguments[1]) / "Assets", root / "Assets",
		                      std::filesystem::copy_options::recursive);
		// Keep the material row visible without relying on folder navigation or a saved dock layout.
		std::filesystem::rename(root / "Assets/Materials/Gold.ursamat", root / "Assets/AcceptanceMaterial.ursamat");
		std::filesystem::rename(root / "Assets/Materials/Gold.ursamat.meta",
		                        root / "Assets/AcceptanceMaterial.ursamat.meta");
		std::ofstream(root / "Assets/AcceptancePipeline.cs") << pipelineSource;
		std::filesystem::create_directories(root / "Assets/Editor");
		std::ofstream(root / "Assets/Editor/AcceptanceMaterialEditor.cs") << previewSource;
		std::cout << "SRP evidence: " << root << '\n';
		AcceptanceEditor editor(root);
		Done(editor.OpenProject(root));
		Done(editor.Run(1280, 720, "Ursa Editor SRP acceptance", false));
		Expect(editor.Verified(), "SRP Editor workflow did not complete");
		std::cout << "SRP actual widgets: create, edit/save, Graphics, Scene/Game/Preview, reload, 3 Run/Stop passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
