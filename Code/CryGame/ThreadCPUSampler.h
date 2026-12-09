#pragma once

#include <array>
#include <memory>

class ThreadCPUSampler
{
  public:
	using Loads = std::array<float, 4>;

	explicit ThreadCPUSampler(bool sampleParticles);
	~ThreadCPUSampler();
	bool Update();
	const Loads& GetLoads() const;

  private:
	struct State;
	std::unique_ptr<State> m_state;
};
