#include <Application/EditorApplication.hpp>
#include <Core/StringInterop.hpp>
#include <Core/Log.hpp>
#include <Ui/EditorIcons.hpp>
#include <Assets/SceneDraft.hpp>
#include <Application/EditorManagedSessions.hpp>
#include <Vfs/AssetRoots.hpp>

namespace Ursa::Editor
{
void EditorApplication::RequestAssetImport(const VirtualPath& scope, bool force)
{
	importQueue.Request(scope, force);
}

void EditorApplication::RequestAssetReimport(const Vector<VirtualPath>& sources)
{
	importQueue.Reimport(sources, assetImportJob.valid());
}

void EditorApplication::FinishAssetJobs()
{
	if (!workspace || !workspace->BuiltinDatabase())
	{
		return;
	}
	if (!play.Active() && assetImportJob.valid() &&
	    assetImportJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
	{
		auto result = assetImportJob.get();
		if (!result)
		{
			assetImportStatus = result.error;
			workspaceError = result.error;
			URSA_LOG_ERROR("Assets", result.error);
			if (result.error.find("during import") != String::npos ||
			    result.error.find("refresh and retry") != String::npos)
			{
				RequestAssetImport();
			}
		}
		else
		{
			auto ready = device->WaitIdle();
			if (ready)
			{
				ready = workspace->Refresh();
			}
			if (ready)
			{
				ready = workspace->Database()->ReloadImports();
			}
			if (ready)
			{
				ready = workspace->BuiltinDatabase()->ReloadImports();
			}
			if (ready)
			{
				if (assetImporterInspector)
				{
					const auto retained = assetImporterInspector->SaveRecovery();
					if (!retained)
					{
						inspectorError = retained.error;
					}
					assetImporterInspector.reset();
				}
				workspace->SetImportRuleDescriptions(result.value.rules);
				ready = workspace->SetRuntimeContentView(result.value.runtimeFiles);
			}
			if (ready)
			{
				ConfigureEngineFileSystem(std::make_shared<VirtualFileSystem>(workspace->ContentFiles()));
				if (managedHost)
				{
					managedHost->SetFilesystem(workspace->ContentFiles());
				}
				ready = documents->RefreshResources();
				if (ready && editingScriptServices)
				{
					auto services = editingScriptServices;
					ready = services->resources->ReloadImportedResources(workspace->ContentFiles());
				}
				if (ready)
				{
					ready = gui->ReloadShaders();
				}
			}
			if (ready && sceneViewPanel)
			{
				ready = sceneViewPanel->ReloadResources();
			}
			if (ready && assetPreview)
			{
				assetPreview->Reload();
			}
			if (managedHost)
			{
				managedHost->SetFilesystem(workspace->ContentFiles());
			}
			assetImportStatus = ready ? String("Assets are up to date") : ready.error;
			workspaceError = ready ? String{} : ready.error;
			if (!ready)
			{
				URSA_LOG_ERROR("Assets", ready.error);
			}
			workspace->Refresh();
			if (textureImportView)
			{
				textureImportView->Reimport(*workspace->Database(), workspace->Importer(), device, *gui, true);
			}
			if (modelImportView)
			{
				modelImportView->Reimport(*workspace->Database(), workspace->Importer(), true);
			}
			if (shaderImportView)
			{
				shaderImportView->Reimport(*workspace, false);
			}
			auto signature = AssetImportPipeline::SourceFingerprint(*workspace);
			if (signature)
			{
				observedAssetSources = signature.value;
			}
			auto refreshed = projectBrowser.Refresh(*workspace);
			if (!refreshed)
			{
				workspaceError = refreshed.error;
			}
		}
	}
	if (assetImportJob.valid())
	{
		const auto progress = importQueue.Progress();
		assetImportStatus = "Importing " + ToUrsaString(std::to_string(progress.done)) + "/" +
		                    ToUrsaString(std::to_string(progress.total)) + " " + progress.path;
	}
	if (assetScanJob.valid() && assetScanJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
	{
		auto signature = assetScanJob.get();
		// A slow scan must leave an idle interval for script discovery and IDE generation.
		nextAssetScan = std::chrono::steady_clock::now() + std::chrono::seconds(2);
		if (signature && signature.value != observedAssetSources)
		{
			observedAssetSources = signature.value;
			RequestAssetImport();
		}
		else if (!signature)
		{
			assetImportStatus = signature.error;
		}
	}
	if (!assetImportJob.valid() && !ScriptWorkPending() && !play.Active())
	{
		if (auto options = importQueue.TakeReady())
		{
			assetImportStatus = "Importing assets...";
			assetImportJob = importQueue.Start(workspace->ProjectRoot(), std::move(*options));
		}
	}
	// Startup has just imported the project. Let Play and pending script jobs run before polling again.
	if (autoRefreshAssets && !startupPlay && !ScriptWorkPending() && !assetImportJob.valid() && !assetScanJob.valid() &&
	    std::chrono::steady_clock::now() >= nextAssetScan)
	{
		VirtualFileSystem sources = workspace->Index().Filesystem();
		assetScanJob =
		    std::async(std::launch::async, [sources]() { return AssetImportPipeline::SourceFingerprint(sources); });
	}
}
} // namespace Ursa::Editor
