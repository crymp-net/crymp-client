#include "ThreadCPUSampler.h"
#include "CryCommon/CrySystem/ISystem.h"
#include "CryCommon/CrySystem/IThreadTask.h"
#include "Library/WinAPI.h"
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
enum class ThreadRole
{
	Other,
	Main,
	Physics,
	Network,
	Particles
};

ThreadRole GetThreadRole(unsigned int threadId, unsigned int mainThreadId, IThreadTaskManager *pTasks)
{
	if (threadId == mainThreadId)
	{
		return ThreadRole::Main;
	}
	const char *name = pTasks ? pTasks->GetThreadName(threadId) : nullptr;
	if (!name)
	{
		return ThreadRole::Other;
	}
	const std::string_view label(name);
	if (label == "Physics")
	{
		return ThreadRole::Physics;
	}
	if (label == "ParticleUpdate")
	{
		return ThreadRole::Particles;
	}
	if (label == "Network" || label == "NetAddressResolver" || label == "NetworkWatchdog" || label == "NetFileDownload")
	{
		return ThreadRole::Network;
	}
	return ThreadRole::Other;
}

struct ThreadSample
{
	ThreadRole role;
	std::uint64_t created;
	std::uint64_t cpu;
};

using ThreadSamples = std::unordered_map<unsigned int, ThreadSample>;

using ThreadHandles = std::vector<WinAPI::ProcessThread>;

class ThreadDiscovery
{
  public:
	ThreadDiscovery()
	{
		m_worker = std::jthread([this](std::stop_token stop) { Run(stop); });
	}

	void UpdateCache(ThreadHandles &cached)
	{
		const std::unique_lock lock(m_mutex, std::try_to_lock);
		if (lock.owns_lock() && m_ready)
		{
			//CryMP Hand the old cache back to the worker for destruction.
			cached.swap(m_pending);
			m_ready = false;
		}
	}

  private:
	void Run(std::stop_token stop)
	{
		while (!stop.stop_requested())
		{
			auto handles = WinAPI::GetCurrentProcessThreads();
			if (handles)
			{
				const std::lock_guard lock(m_mutex);
				m_pending.swap(*handles);
				m_ready = true;
			}
			handles.reset();
			std::unique_lock lock(m_mutex);
			m_wakeup.wait_for(lock, stop, std::chrono::seconds(5), [] { return false; });
		}
	}

	std::mutex m_mutex;
	std::condition_variable_any m_wakeup;
	ThreadHandles m_pending;
	bool m_ready = false;
	std::jthread m_worker;
};

ThreadSamples ReadThreadCPU(unsigned int mainThreadId, IThreadTaskManager *pTasks, const ThreadHandles &handles,
                            bool sampleParticles)
{
	ThreadSamples samples;
	WinAPI::ThreadTimes times;
	//CryMP Call the sampler on the main thread, including before discovery completes.
	if (WinAPI::ReadCurrentThreadTimes(times))
	{
		samples.emplace(mainThreadId, ThreadSample{ThreadRole::Main, times.created, times.cpu});
	}
	for (const auto &thread : handles)
	{
		if (thread.id == mainThreadId)
		{
			continue;
		}
		//CryMP CryEngine owns this name registry. Only the main thread looks up names.
		const auto role = GetThreadRole(thread.id, mainThreadId, pTasks);
		if (role != ThreadRole::Other && (sampleParticles || role != ThreadRole::Particles) &&
		    WinAPI::ReadThreadTimes(thread, times))
		{
			samples.emplace(thread.id, ThreadSample{role, times.created, times.cpu});
		}
	}
	return samples;
}
}

struct ThreadCPUSampler::State
{
	using Clock = std::chrono::steady_clock;
	explicit State(bool particles) : sampleParticles(particles)
	{
	}

	const bool sampleParticles;
	const unsigned int mainThread = WinAPI::GetCurrentThreadID();
	ThreadDiscovery discovery;
	ThreadHandles handles;
	ThreadSamples previous;
	Clock::time_point lastSample{};
	Loads loads{-1.0f, -1.0f, -1.0f, -1.0f};
};

ThreadCPUSampler::ThreadCPUSampler(bool sampleParticles) : m_state(std::make_unique<State>(sampleParticles))
{
}
ThreadCPUSampler::~ThreadCPUSampler() = default;

bool ThreadCPUSampler::Update(ISystem &system)
{
	auto &state = *m_state;
	const auto now = State::Clock::now();
	const auto elapsed = now - state.lastSample;
	if (elapsed < std::chrono::seconds(1))
	{
		return false;
	}

	state.discovery.UpdateCache(state.handles);
	auto current =
	    ReadThreadCPU(state.mainThread, system.GetIThreadTaskManager(), state.handles, state.sampleParticles);
	state.loads.fill(-1.0f);
	if (state.lastSample != State::Clock::time_point{})
	{
		const double scale = 1e-5 / std::chrono::duration<double>(elapsed).count();
		for (const auto &[id, sample] : current)
		{
			const auto old = state.previous.find(id);
			if (old == state.previous.end() || old->second.created != sample.created ||
			    old->second.role != sample.role || old->second.cpu > sample.cpu)
			{
				continue;
			}

			const auto index = static_cast<unsigned>(sample.role) - 1;
			auto &load = state.loads[index];
			load = (load < 0.0f ? 0.0f : load) + static_cast<float>((sample.cpu - old->second.cpu) * scale);
		}
	}
	state.previous.swap(current);
	state.lastSample = now;
	return true;
}

const ThreadCPUSampler::Loads &ThreadCPUSampler::GetLoads() const
{
	return m_state->loads;
}
