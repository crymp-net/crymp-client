#include <tracy/Tracy.hpp>

#include "CryMP/Common/Executor.h"
#include "CryMP/Common/HTTPClient.h"
#include "CryCommon/CryScriptSystem/IScriptSystem.h"
#include "CryCommon/CrySystem/IConsole.h"
#include "CryCommon/CrySystem/ISystem.h"
#include "CryGame/Game.h"
#include "CrySystem/Logger.h"
#include "CrySystem/CryPak.h"

#include "Library/StringTools.h"
#include "Library/WinAPI.h"

#include "Server.h"

#include "CryMP/Common/ScriptBind_CPPAPI.h"

#include "CryMP/Server/SSM.h"
#include "CryMP/Server/SafeWriting/SafeWriting.h"

#include "CryMP/Common/Utilities.h"

Server::Server()
{
}

Server::~Server()
{
}

void Server::Init(IGameFramework* pGameFramework)
{
	this->pGameFramework = pGameFramework;

	this->pExecutor = std::make_unique<Executor>();
	this->pHttpClient = std::make_unique<HTTPClient>(*this->pExecutor);

	pGameFramework->RegisterListener(this, "crymp-server", FRAMEWORKLISTENERPRIORITY_DEFAULT);
	pGameFramework->GetILevelSystem()->AddListener(this);

	bool hasPak = false;
	const std::string serverPak(WinAPI::CmdLine::GetArgValue("-pak"));
	if (!serverPak.empty()) {
        const bool success = CryPak::GetInstance().LoadServerPak(serverPak);
		hasPak = true;
        CryLogAlways("$6[CryMP] Loading server pak '%s' %s", serverPak.c_str(), success ? "succeeded" : "failed");
	}

	// initialize the game
	// mods are not supported
	this->pGame = new CGame();
	this->pGame->Init(pGameFramework);

	if (hasPak) {
		ResetGameObjectSystem();
	}

	if (ICVar* maxPlayers = gEnv->pConsole->GetCVar("sv_maxplayers")) {
		// this overrides max 32 players cap
		maxPlayers->SetOnChangeCallback([](ICVar* cvar) -> void {
			int value = cvar->GetIVal();
			if (value < 2) {
				cvar->Set(2);
			}
		});
	}

	const std::string ssm(WinAPI::CmdLine::GetArgValue("-ssm", "SafeWriting")); // SafeWriting is the default
	if (!ssm.empty())
	{
		CryLogAlways("$6[CryMP] Detected SSM: %s", ssm.c_str());
		if (ssm == "SafeWriting")
		{
			this->pGame->SetSSM(new CSafeWriting(pGameFramework, pGameFramework->GetISystem()));
		}
		else
		{
			throw StringTools::ErrorFormat("Unknown SSM: %s", ssm.c_str());
		}
	}

	m_pScriptBind_CPPAPI = std::make_unique<ScriptBind_CPPAPI>();
}

void Server::UpdateLoop()
{
	gEnv->pConsole->ExecuteString("exec autoexec.cfg");

	const bool haveFocus = true;
	const unsigned int updateFlags = 0;

	while (this->pGame->Update(haveFocus, updateFlags))
	{
		Logger::GetInstance().OnUpdate();

		FrameMark;
	}
}

void Server::OnPostUpdate(float deltaTime)
{
	FUNCTION_PROFILER(gEnv->pSystem, PROFILE_GAME);

	this->pExecutor->OnUpdate();
	if (g_pGame && g_pGame->GetSSM()) {
		g_pGame->GetSSM()->Update(deltaTime);
	}
}

void Server::OnSaveGame(ISaveGame* saveGame)
{
}

void Server::OnLoadGame(ILoadGame* loadGame)
{
}

void Server::OnLevelEnd(const char* nextLevel)
{
}

void Server::OnActionEvent(const SActionEvent& event)
{
	FUNCTION_PROFILER(gEnv->pSystem, PROFILE_GAME);

	switch (event.m_event)
	{
		case eAE_channelCreated:
		case eAE_channelDestroyed:
		case eAE_connectFailed:
		case eAE_connected:
		case eAE_disconnected:
		case eAE_clientDisconnected:
		case eAE_resetBegin:
		case eAE_resetEnd:
		case eAE_resetProgress:
		case eAE_preSaveGame:
		case eAE_postSaveGame:
		case eAE_inGame:
		case eAE_serverName:
		case eAE_serverIp:
		case eAE_earlyPreUpdate:
		{
			break;
		}
	}
}

void Server::HttpRequest(HTTPClientRequest&& request)
{
	pHttpClient->Request(std::move(request));
}

void Server::OnLevelNotFound(const char* levelName)
{
}

void Server::OnLoadingStart(ILevelInfo* pLevel)
{
}

void Server::OnLoadingComplete(ILevel* pLevel)
{
	CGame::EnsureAINavigationMesh(pLevel);
}

void Server::OnLoadingError(ILevelInfo* pLevel, const char* error)
{
}

void Server::OnLoadingProgress(ILevelInfo* pLevel, int progressAmount)
{
}
