#include "HUDCPUThreads.h"
#include "CryGame/Game.h"
#include "CryGame/GameRules.h"
#include "CryCommon/CrySystem/IFlashPlayer.h"
#include "CryCommon/CryRenderer/IRenderer.h"

#include <cstdio>

void CHUDCPUThreads::LoadMovie()
{
	m_movieLoadAttempted = true;
	m_movie.reset(gEnv->pSystem->CreateFlashPlayerInstance());
	if (m_movie && m_movie->Load("Libs/UI/HUD_CPUThreads.gfx", IFlashPlayer::DEFAULT_NO_MOUSE))
	{
		m_movie->SetBackgroundAlpha(0.0f);
	}
	else
	{
		m_movie.reset();
	}
}

namespace
{
	void LogThreadCPU(const char* side, std::span<const float> loads)
	{
		char values[4][16];
		for (std::size_t i = 0; i < 4; ++i)
		{
			if (i < loads.size() && loads[i] >= 0.0f)
			{
				const float load = i == 0 ? clamp_tpl(loads[i], 0.0f, 100.0f) : loads[i];
				std::snprintf(values[i], sizeof(values[i]), "%.1f%%", load);
			}
			else
			{
				std::snprintf(values[i], sizeof(values[i]), "n/a");
			}
		}

		CryLogAlways("[Thread CPU] %-6s  Main %8s  Physics %8s  Network %8s  Particles %8s",
			side, values[0], values[1], values[2], values[3]);
	}
}

void CHUDCPUThreads::Sample(int logLevel)
{
	if (!m_sampler.Update(*gEnv->pSystem) || logLevel < 1)
	{
		return;
	}

	const ClientLoads& loads = m_sampler.GetLoads();
	if (loads[0] < 0.0f)
	{
		return;
	}

	LogThreadCPU("Client", loads);
	if (logLevel >= 2)
	{
		LogThreadCPU("Server", m_server ? std::span<const float>(*m_server) : std::span<const float>());
	}
}

void CHUDCPUThreads::Update(const INetChannel *pChannel, CGameRules *pRules)
{
	const auto now = Clock::now();

	if (pChannel != m_channel)
	{
		m_channel = pChannel;
		m_lastPacket.clear();
		m_server.reset();
		m_nextPacketCheck = {};
	}

	if (now < m_nextPacketCheck)
	{
		return;
	}
	m_nextPacketCheck = now + std::chrono::milliseconds(250);
	std::string packet;
	if (!pChannel || !pRules || !pRules->GetSynchedGlobalValue(GLOBAL_SERVER_CPU_THREADS_KEY, packet) || packet.empty())
	{
		m_lastPacket.clear();
		m_server.reset();
		return;
	}

	if (packet != m_lastPacket)
	{
		m_lastPacket = packet;
		m_packetTime = now;
		unsigned int sequence;
		int main, physics, network;
		char extra;
		if (std::sscanf(packet.c_str(), "cpu1 %10u %7d %7d %7d %c", &sequence, &main, &physics, &network, &extra) ==
		        4 &&
		    main >= 0 && main <= 1000 && physics >= -1 && physics <= 256000 && network >= -1 && network <= 256000)
		{
			m_server = ServerLoads{main * 0.1f, physics * 0.1f, network * 0.1f};
		}
		else
		{
			m_server.reset();
		}
	}
	if (now - m_packetTime > std::chrono::seconds(4))
	{
		m_server.reset();
	}
}

void CHUDCPUThreads::Render(float frameTime)
{
	if (!m_movieLoadAttempted)
	{
		LoadMovie();
	}

	if (!m_movie)
	{
		return;
	}

	const int height = gEnv->pRenderer->GetHeight();
	const int width = gEnv->pRenderer->GetWidth();
	if (height != m_viewportHeight || width != m_viewportWidth)
	{
		m_viewportHeight = height;
		m_viewportWidth = width;
		const int margin = 12 * height / 600;
		const int panelWidth = m_movie->GetWidth() * height / 600;
		const int panelHeight = m_movie->GetHeight() * height / 600;
		m_movie->SetViewport(width - margin - panelWidth, margin, panelWidth, panelHeight);
	}

	const auto &local = m_sampler.GetLoads();
	if (!m_renderedLocal || *m_renderedLocal != local)
	{
		SetBars("_root.client.", local);
		m_renderedLocal = local;
	}
	if (!m_serverVisibilitySet || m_renderedServer != m_server)
	{
		m_movie->SetVariable("_root.server._visible", m_server.has_value());
		m_movie->SetVariable("_root.client._x", m_server ? 0 : 94);
		if (m_server)
		{
			SetBars("_root.server.", *m_server);
		}
		m_renderedServer = m_server;
		m_serverVisibilitySet = true;
	}

	m_movie->Advance(frameTime);
	m_movie->Render();
}

void CHUDCPUThreads::SetBars(const char *prefix, std::span<const float> values)
{
	for (unsigned i = 0; i < values.size(); ++i)
	{
		char path[40];
		std::snprintf(path, sizeof(path), "%sbar%u._xscale", prefix, i);
		m_movie->SetVariable(path, clamp_tpl(values[i], 0.0f, 100.0f));
		char value[16] = "n/a";
		if (values[i] >= 0.0f)
		{
			std::snprintf(value, sizeof(value), "%.1f%%", i == 0 ? clamp_tpl(values[i], 0.0f, 100.0f) : values[i]);
		}
		std::snprintf(path, sizeof(path), "%svalue%u.text", prefix, i);
		m_movie->SetVariable(path, value);
	}
}

void CHUDCPUThreads::FlashRelease::operator()(IFlashPlayer *pMovie) const
{
	pMovie->Release();
}
