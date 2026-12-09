#include "ThreadCPUSampler.h"
#include "CPUThreadRegistry.h"

#include <chrono>

struct ThreadCPUSampler::State
{
	using Clock = std::chrono::steady_clock;
	explicit State(bool particles) : sampleParticles(particles)
	{
	}

	const bool sampleParticles;
	CPUThreadRegistry::Samples previous;
	Clock::time_point lastSample{};
	Loads loads{-1.0f, -1.0f, -1.0f, -1.0f};
};

ThreadCPUSampler::ThreadCPUSampler(bool sampleParticles) : m_state(std::make_unique<State>(sampleParticles))
{
}
ThreadCPUSampler::~ThreadCPUSampler() = default;

bool ThreadCPUSampler::Update()
{
	auto &state = *m_state;
	const auto now = State::Clock::now();
	const auto elapsed = now - state.lastSample;
	if (elapsed < std::chrono::seconds(1))
	{
		return false;
	}

	CPUThreadRegistry::Samples current = CPUThreadRegistry::ReadSamples(state.sampleParticles);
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

			const auto index = static_cast<unsigned>(sample.role);
			auto &load = state.loads[index];
			load = (load < 0.0f ? 0.0f : load) + static_cast<float>((sample.cpu - old->second.cpu) * scale);
		}
	}
	state.previous.swap(current);
	state.lastSample = now;
	return true;
}

const ThreadCPUSampler::Loads& ThreadCPUSampler::GetLoads() const
{
	return m_state->loads;
}
