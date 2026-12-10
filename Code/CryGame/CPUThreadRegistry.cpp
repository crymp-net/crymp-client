#include "CPUThreadRegistry.h"

#include "Library/WinAPI.h"

#include <algorithm>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>

namespace
{
using CPUThreadRegistry::Role;

struct RegisteredThread
{
	Role role;
	WinAPI::ThreadHandle handle;
};

std::mutex g_threadMutex;
std::unordered_map<unsigned int, RegisteredThread> g_threads;

std::optional<Role> GetRole(std::string_view name)
{
	if (name == "Physics")
	{
		return Role::Physics;
	}
	if (name == "ParticleUpdate")
	{
		return Role::Particles;
	}
	if (name == "Network" || name == "NetAddressResolver" || name == "NetworkWatchdog" || name == "NetFileDownload")
	{
		return Role::Network;
	}
	return std::nullopt;
}

}

void CPUThreadRegistry::RegisterThread(unsigned int id, const char* name)
{
	if (id == static_cast<unsigned int>(-1))
	{
		id = WinAPI::GetCurrentThreadID();
	}

	const std::optional<Role> role = GetRole(name ? name : "");
	WinAPI::ThreadHandle handle = role ? WinAPI::OpenProcessThread(id) : WinAPI::ThreadHandle{};
	const std::lock_guard lock(g_threadMutex);
	if (handle)
	{
		std::erase_if(g_threads, [](const auto& entry) { return !WinAPI::IsThreadRunning(entry.second.handle); });
		g_threads.insert_or_assign(id, RegisteredThread{*role, std::move(handle)});
	}
	else if (!role)
	{
		g_threads.erase(id);
	}
}

CPUThreadRegistry::Samples CPUThreadRegistry::ReadSamples(bool sampleParticles)
{
	Samples samples;
	WinAPI::ThreadTimes times;
	if (WinAPI::ReadCurrentThreadTimes(times))
	{
		samples.emplace(WinAPI::GetCurrentThreadID(), Sample{Role::Main, times.created, times.cpu});
	}

	const std::lock_guard lock(g_threadMutex);
	std::erase_if(g_threads, [&](const auto& entry)
	{
		const RegisteredThread& thread = entry.second;
		if (!WinAPI::IsThreadRunning(thread.handle))
		{
			return true;
		}
		if ((sampleParticles || thread.role != Role::Particles) && WinAPI::ReadThreadTimes(thread.handle, times))
		{
			samples.emplace(entry.first, Sample{thread.role, times.created, times.cpu});
		}
		return false;
	});
	return samples;
}
