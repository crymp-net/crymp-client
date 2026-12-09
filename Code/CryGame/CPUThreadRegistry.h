#pragma once

#include <cstdint>
#include <unordered_map>

namespace CPUThreadRegistry
{
	enum class Role
	{
		Main,
		Physics,
		Network,
		Particles
	};

	struct Sample
	{
		Role role;
		std::uint64_t created;
		std::uint64_t cpu;
	};

	using Samples = std::unordered_map<unsigned int, Sample>;

	void RegisterThread(unsigned int id, const char* name);
	Samples ReadSamples(bool sampleParticles);
}
