#pragma once

#include <Core/Result.hpp>
#include <Core/Types.hpp>
#include <cstddef>
#include <filesystem>
#include <chrono>
#include <functional>
#include <memory>

namespace Ursa
{
enum class LogLevel : UInt8
{
	Trace,
	Debug,
	Info,
	Warn,
	Error,
	Critical,
	Off
};

struct LogConfig
{
	std::filesystem::path filePath;
	std::filesystem::path userDataDirectoryOverride;
	LogLevel level;
	Ursa::Size maxFileBytes = 5 * 1024 * 1024;
	Ursa::Size maxFiles = 3;

	LogConfig();
};

struct LogContext
{
	String resourcePath;
	String objectId;
};

struct LogRecord
{
	std::chrono::system_clock::time_point timestamp;
	LogLevel level = LogLevel::Info;
	String category;
	String message;
	LogContext context;
	bool compilerMessage = false;
};

class Log final
{
public:
	using Listener = std::function<void(const LogRecord&)>;

	static LogLevel DefaultLevel() noexcept;

	static void ConfigureConsoleEncoding() noexcept;

	using WriteBytes = std::function<void(const UInt8*, Size)>;
	static Result<void> Initialize(LogLevel level, const String& name, const std::function<WriteBytes()>& openWriter);

	static void Shutdown() noexcept;

	static bool Initialized() noexcept;

	static LogLevel Level() noexcept;

	static void SetLevel(LogLevel level) noexcept;

	static bool Enabled(LogLevel level) noexcept;

	static Ursa::UInt64 Subscribe(Listener listener);

	static void Unsubscribe(Ursa::UInt64 id) noexcept;

	static void Write(LogLevel level, const char* module, const String& message,
	                  const LogContext& context = {}) noexcept;
};

} // namespace Ursa

#define URSA_LOG_AT(level, module, message)                                                                            \
	do                                                                                                                 \
	{                                                                                                                  \
		if (::Ursa::Log::Enabled(level))                                                                               \
			::Ursa::Log::Write(level, module, message);                                                                \
	} while (false)

#define URSA_LOG_TRACE(module, message) URSA_LOG_AT(::Ursa::LogLevel::Trace, module, message)
#define URSA_LOG_DEBUG(module, message) URSA_LOG_AT(::Ursa::LogLevel::Debug, module, message)
#define URSA_LOG_INFO(module, message) URSA_LOG_AT(::Ursa::LogLevel::Info, module, message)
#define URSA_LOG_WARN(module, message) URSA_LOG_AT(::Ursa::LogLevel::Warn, module, message)
#define URSA_LOG_ERROR(module, message) URSA_LOG_AT(::Ursa::LogLevel::Error, module, message)
#define URSA_LOG_CRITICAL(module, message) URSA_LOG_AT(::Ursa::LogLevel::Critical, module, message)
