#pragma once
#include <Assets/AssetImportPipeline.hpp>
#include <chrono>
#include <future>
#include <mutex>

namespace Ursa::Editor
{
struct ImportProgress
{
	UInt64 done = 0;
	UInt64 total = 0;
	String path;
};

// Coalesce repeated watcher events before opening the project's import lease.
class AssetImportQueue final
{
public:
	using Clock = std::chrono::steady_clock;
	void Request(const VirtualPath& scope, bool force, Clock::time_point now = Clock::now());
	void Reimport(const Vector<VirtualPath>& sources, bool busy, Clock::time_point now = Clock::now());

	bool Pending() const
	{
		return pending;
	}

	std::optional<AssetImportOptions> TakeReady(Clock::time_point now = Clock::now());
	std::future<Result<AssetImportReport>> Start(const std::filesystem::path& root, AssetImportOptions options = {});
	ImportProgress Progress() const;

private:
	struct Shared
	{
		std::mutex mutex;
		ImportProgress progress;
	};

	std::shared_ptr<Shared> state = std::make_shared<Shared>();
	Clock::time_point deadline{};
	VirtualPath scope;
	Vector<VirtualPath> sources;
	bool pending = false;
	bool force = false;
};
} // namespace Ursa::Editor
