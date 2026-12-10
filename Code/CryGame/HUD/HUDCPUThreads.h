#pragma once

#include "CryGame/ThreadCPUSampler.h"

#include <chrono>
#include <optional>
#include <span>
#include <string>

class CGameRules;
struct IFlashPlayer;
struct INetChannel;

class CHUDCPUThreads
{
	using Clock = std::chrono::steady_clock;
	using ClientLoads = ThreadCPUSampler::Loads;
	using ServerLoads = std::array<float, 3>;

  public:
	void Sample(int logLevel);

	void Update(const INetChannel *pChannel, CGameRules *pRules);

	void Render(float frameTime);

  private:
	void LoadMovie();
	void SetBars(const char *prefix, std::span<const float> values);

	struct FlashRelease
	{
		void operator()(IFlashPlayer *pMovie) const;
	};

	std::unique_ptr<IFlashPlayer, FlashRelease> m_movie;
	bool m_movieLoadAttempted = false;
	int m_viewportHeight = 0;
	int m_viewportWidth = 0;
	std::optional<ClientLoads> m_renderedLocal;
	std::optional<ServerLoads> m_renderedServer;
	bool m_serverVisibilitySet = false;
	ThreadCPUSampler m_sampler{true};
	const INetChannel *m_channel = nullptr;
	std::string m_lastPacket;
	Clock::time_point m_packetTime{};
	Clock::time_point m_nextPacketCheck{};
	std::optional<ServerLoads> m_server;
};
