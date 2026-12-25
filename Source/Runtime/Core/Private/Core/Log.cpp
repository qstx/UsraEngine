#include <Core/Containers.hpp>
#include <Core/Log.hpp>
#include <Core/Profiler.hpp>
#include <spdlog/logger.h>
#include <Core/StringInterop.hpp>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <atomic>
#include <cstdio>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#endif

namespace Ursa
{
namespace
{
class OutputSink final : public spdlog::sinks::base_sink<std::mutex>
{
public:
	explicit OutputSink(Log::WriteBytes write) : write(std::move(write))
	{
	}

private:
	void sink_it_(const spdlog::details::log_msg& message) override
	{
		spdlog::memory_buf_t formatted;
		formatter_->format(message, formatted);
		write(reinterpret_cast<const UInt8*>(formatted.data()), formatted.size());
	}

	void flush_() override
	{
	}

	Log::WriteBytes write;
};

std::mutex logMutex;
std::shared_ptr<spdlog::logger> logger;
std::atomic<LogLevel> minimumLevel{Log::DefaultLevel()};
URSA_PROFILE_LOCK(std::mutex, listenerMutex, "Ursa.Log.Listeners");
Map<Ursa::UInt64, Log::Listener> listeners;
std::atomic<Ursa::UInt64> nextListener{1};
thread_local bool notifyingListeners = false;

bool valid(LogLevel level)
{
	return level >= LogLevel::Trace && level <= LogLevel::Off;
}

spdlog::level::level_enum NativeLevel(LogLevel level)
{
	switch (level)
	{
		case LogLevel::Trace:
			return spdlog::level::trace;
		case LogLevel::Debug:
			return spdlog::level::debug;
		case LogLevel::Info:
			return spdlog::level::info;
		case LogLevel::Warn:
			return spdlog::level::warn;
		case LogLevel::Error:
			return spdlog::level::err;
		case LogLevel::Critical:
			return spdlog::level::critical;
		case LogLevel::Off:
			return spdlog::level::off;
	}
	return spdlog::level::off;
}

const char* LevelName(LogLevel level)
{
	switch (level)
	{
		case LogLevel::Trace:
			return "trace";
		case LogLevel::Debug:
			return "debug";
		case LogLevel::Info:
			return "info";
		case LogLevel::Warn:
			return "warn";
		case LogLevel::Error:
			return "error";
		case LogLevel::Critical:
			return "critical";
		case LogLevel::Off:
			return "off";
	}
	return "unknown";
}

void fallback(LogLevel level, const char* module, const String& message) noexcept
{
	std::fprintf(stderr, "[%s] [%s] %s\n", LevelName(level), module ? module : "Unknown", message.c_str());
	std::fflush(stderr);
}

void SetConsoleOutputUtf8() noexcept
{
#ifdef _WIN32
	const auto isConsole = [](DWORD standardHandle)
	{
		const HANDLE handle = GetStdHandle(standardHandle);
		DWORD mode = 0;
		return handle != nullptr && handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode) != FALSE;
	};
	if (isConsole(STD_OUTPUT_HANDLE) || isConsole(STD_ERROR_HANDLE))
	{
		SetConsoleOutputCP(CP_UTF8);
	}
#endif
}
} // namespace

LogConfig::LogConfig() : level(Log::DefaultLevel())
{
}

LogLevel Log::DefaultLevel() noexcept
{
#ifndef NDEBUG
	return LogLevel::Debug;
#else
	return LogLevel::Info;
#endif
}

void Log::ConfigureConsoleEncoding() noexcept
{
	SetConsoleOutputUtf8();
}

Result<void> Log::Initialize(LogLevel level, const String& name, const std::function<WriteBytes()>& openWriter)
{
	if (!valid(level) || !openWriter)
	{
		return Result<void>::Failure("Invalid log configuration");
	}
	std::lock_guard<std::mutex> lock(logMutex);
	if (logger)
	{
		return Result<void>::Failure("Logging is already initialized");
	}
	try
	{
		auto console = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
		auto file = std::make_shared<OutputSink>(openWriter());
		Vector<spdlog::sink_ptr> sinks{console, file};
		auto created = std::make_shared<spdlog::logger>("Ursa", sinks.begin(), sinks.end());
		created->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
		created->set_level(NativeLevel(level));
		created->flush_on(spdlog::level::warn);
		created->set_error_handler(
		    [](const std::string& errorText)
		    {
			    std::fprintf(stderr, "[Ursa log] %s\n", errorText.c_str());
			    std::fflush(stderr);
		    });
		logger = std::move(created);
		minimumLevel.store(level, std::memory_order_release);
		return {};
	}
	catch (const std::exception& error)
	{
		const String diagnostic = "Cannot initialize log " + name + ": " + error.what();
		fallback(LogLevel::Error, "Log", diagnostic);
		return Result<void>::Failure(diagnostic);
	}
}

void Log::Shutdown() noexcept
{
	std::lock_guard<std::mutex> lock(logMutex);
	if (logger)
	{
		try
		{
			logger->flush();
		}
		catch (const std::exception& error)
		{
			std::fprintf(stderr, "[Ursa log] flush failed: %s\n", error.what());
		}
		logger.reset();
	}
	minimumLevel.store(DefaultLevel(), std::memory_order_release);
}

bool Log::Initialized() noexcept
{
	std::lock_guard<std::mutex> lock(logMutex);
	return static_cast<bool>(logger);
}

LogLevel Log::Level() noexcept
{
	return minimumLevel.load(std::memory_order_acquire);
}

void Log::SetLevel(LogLevel level) noexcept
{
	if (!valid(level))
	{
		return;
	}
	std::lock_guard<std::mutex> lock(logMutex);
	try
	{
		if (logger)
		{
			logger->set_level(NativeLevel(level));
		}
		minimumLevel.store(level, std::memory_order_release);
	}
	catch (const std::exception& error)
	{
		std::fprintf(stderr, "[Ursa log] cannot change level: %s\n", error.what());
	}
}

bool Log::Enabled(LogLevel level) noexcept
{
	return valid(level) && level != LogLevel::Off && level >= minimumLevel.load(std::memory_order_acquire);
}

Ursa::UInt64 Log::Subscribe(Listener listener)
{
	if (!listener)
	{
		return 0;
	}
	const Ursa::UInt64 id = nextListener.fetch_add(1, std::memory_order_relaxed);
	std::lock_guard lock(listenerMutex);
	listeners.emplace(id, std::move(listener));
	return id;
}

void Log::Unsubscribe(Ursa::UInt64 id) noexcept
{
	std::lock_guard lock(listenerMutex);
	listeners.erase(id);
}

void Log::Write(LogLevel level, const char* module, const String& message, const LogContext& context) noexcept
{
	if (!Enabled(level))
	{
		return;
	}
	try
	{
		if (!notifyingListeners)
		{
			Vector<Listener> snapshot;
			{
				std::lock_guard lock(listenerMutex);
				snapshot.reserve(listeners.size());
				for (const auto& item : listeners)
				{
					snapshot.push_back(item.second);
				}
			}
			if (!snapshot.empty())
			{
				const LogRecord record{std::chrono::system_clock::now(), level,
				                       module ? String(module) : String("Unknown"), message, context};
				notifyingListeners = true;
				for (const Listener& listener : snapshot)
				{
					try
					{
						listener(record);
					}
					catch (...)
					{
					}
				}
				notifyingListeners = false;
			}
		}
	}
	catch (...)
	{
	}
	std::lock_guard<std::mutex> lock(logMutex);
	try
	{
		if (logger)
		{
			logger->log(NativeLevel(level), "[{}] {}", module ? module : "Unknown",
			            std::string(message.data(), message.size()));
			return;
		}
	}
	catch (const std::exception& error)
	{
		std::fprintf(stderr, "[Ursa log] write failed: %s\n", error.what());
	}
	fallback(level, module, message);
}

} // namespace Ursa
