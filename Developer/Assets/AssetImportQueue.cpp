#include <Assets/AssetImportQueue.hpp>

namespace Ursa::Editor
{
void AssetImportQueue::Request(const VirtualPath& requestedScope, bool forced, Clock::time_point now)
{
	scope = pending && scope != requestedScope ? VirtualPath{} : requestedScope;
	sources.clear();
	force = force || forced;
	pending = true;
	deadline = now + std::chrono::milliseconds(250);
}

void AssetImportQueue::Reimport(const Vector<VirtualPath>& requestedSources, bool busy, Clock::time_point now)
{
	const bool targeted = !pending && !busy;
	Request({}, true, now);
	if (targeted)
	{
		sources = requestedSources;
	}
}

std::optional<AssetImportOptions> AssetImportQueue::TakeReady(Clock::time_point now)
{
	if (!pending || now < deadline)
	{
		return {};
	}
	AssetImportOptions options;
	options.scope = scope;
	options.sources = std::move(sources);
	options.force = force;
	pending = false;
	force = false;
	return options;
}

std::future<Result<AssetImportReport>> AssetImportQueue::Start(const std::filesystem::path& root,
                                                               AssetImportOptions options)
{
	auto shared = state;
	return std::async(std::launch::async,
	                  [root, options = std::move(options), shared]()
	                  {
		                  auto project = AssetImportPipeline::OpenProject(root);
		                  if (!project)
		                  {
			                  return Result<AssetImportReport>::Failure(project.error);
		                  }
		                  return AssetImportPipeline::Prepare(
		                      *project.value, options,
		                      [shared](UInt64 done, UInt64 total, const VirtualPath& path)
		                      {
			                      std::lock_guard<std::mutex> lock(shared->mutex);
			                      shared->progress = {done, total, path.ToString()};
		                      });
	                  });
}

ImportProgress AssetImportQueue::Progress() const
{
	std::lock_guard<std::mutex> lock(state->mutex);
	return state->progress;
}
} // namespace Ursa::Editor
