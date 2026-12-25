#pragma once
#include <Core/Log.hpp>
#include <Vfs/VirtualFileSystem.hpp>

namespace Ursa
{
class LogSession final
{
public:
	static Result<void> Initialize(const std::filesystem::path& executable, const LogConfig& config = {});

	static Result<void> Initialize(std::shared_ptr<VirtualFileSystem> filesystem, const VirtualPath& path,
	                               const LogConfig& config = {});

	static Result<void> InitializeForCurrentProcess(const LogConfig& config = {});

	explicit LogSession(const LogConfig& config = {});

	~LogSession();

	LogSession(const LogSession&) = delete;
	LogSession& operator=(const LogSession&) = delete;

	const Result<void>& GetStatus() const
	{
		return status;
	}

private:
	Result<void> status;
};
} // namespace Ursa
