#include <Vfs/LogSession.hpp>
#include <Vfs/VfsLogSink.hpp>
#include <Vfs/RuntimeMountProfile.hpp>
#include <Vfs/DirectoryFileProvider.hpp>
#include <cstdio>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#endif

namespace Ursa
{
namespace
{
// Bootstrap failures must not dispatch events to application log listeners.
Result<void> BootstrapFailure(const String& diagnostic)
{
	std::fprintf(stderr, "[error] [Log] %s\n", diagnostic.c_str());
	std::fflush(stderr);
	return Result<void>::Failure(diagnostic);
}
} // namespace

Result<void> LogSession::Initialize(const std::filesystem::path& executable, const LogConfig& config)
{
	if (executable.empty())
	{
		return Result<void>::Failure("Invalid logging executable path");
	}
	auto root = ResolveUserDataDirectory(PathToUrsaString(executable.stem()), config.userDataDirectoryOverride);
	std::filesystem::path name = std::filesystem::path("Logs") / executable.filename();
	name.replace_extension(".log");
	if (!config.filePath.empty())
	{
		std::error_code error;
		const auto overridePath = std::filesystem::absolute(config.filePath, error);
		if (error)
		{
			return Result<void>::Failure("Invalid log bootstrap path");
		}
		root = Result<std::filesystem::path>::Success(overridePath.parent_path());
		name = overridePath.filename();
	}
	if (!root)
	{
		return BootstrapFailure(root.error);
	}
	auto provider = DirectoryFileProvider::Open(root.value, true);
	if (!provider)
	{
		const String error = "Cannot mount log user directory " + PathToUrsaString(root.value) + ": " + provider.error;
		return BootstrapFailure(error);
	}
	auto filesystem = std::make_shared<VirtualFileSystem>();
	auto mounted = filesystem->MountProvider(userDataScheme, provider.value, MountAccess::ReadWrite);
	auto path = VirtualPath::Parse("user:" + ToUrsaString(name.generic_u8string()));
	if (!mounted || !path)
	{
		return Result<void>::Failure(!mounted ? mounted.error : path.error);
	}
	return Initialize(std::move(filesystem), path.value, config);
}

Result<void> LogSession::Initialize(std::shared_ptr<VirtualFileSystem> filesystem, const VirtualPath& path,
                                    const LogConfig& config)
{
	if (!filesystem || path.scheme != userDataScheme || config.level < LogLevel::Trace ||
	    config.level > LogLevel::Off || config.maxFileBytes == 0 || config.maxFiles == 0)
	{
		return Result<void>::Failure("Invalid user: logging path, level or rotation settings");
	}
	const String name = path.ToString();
	return Log::Initialize(config.level, name,
	                       [&]() -> Log::WriteBytes
	                       {
		                       auto sink = std::make_shared<VfsLogSink>(std::move(filesystem), path,
		                                                                config.maxFileBytes, config.maxFiles);
		                       return [sink](const UInt8* bytes, Size size) { sink->Write(bytes, size); };
	                       });
}

Result<void> LogSession::InitializeForCurrentProcess(const LogConfig& config)
{
#ifdef _WIN32
	Log::ConfigureConsoleEncoding();
	std::wstring buffer(32768, L'\0');
	const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
	if (length == 0 || length >= buffer.size())
	{
		const String diagnostic = "Cannot locate executable for default log path";
		return BootstrapFailure(diagnostic);
	}
	buffer.resize(length);
	return Initialize(std::filesystem::path(buffer), config);
#else
	return Result<void>::Failure("Current executable path is not supported on this platform");
#endif
}

LogSession::LogSession(const LogConfig& config) : status(LogSession::InitializeForCurrentProcess(config))
{
}

LogSession::~LogSession()
{
	Log::Shutdown();
}
} // namespace Ursa
