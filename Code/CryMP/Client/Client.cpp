#include <stdlib.h>  // atoi

#include <tracy/Tracy.hpp>

#include "CryCommon/CrySystem/ISystem.h"
#include "CryCommon/CrySystem/IConsole.h"
#include "CryCommon/CryNetwork/INetwork.h"
#include "CryCommon/CryScriptSystem/IScriptSystem.h"
#include "CryCommon/Cry3DEngine/I3DEngine.h"
#include "CryCommon/CryRenderer/IRenderer.h"
#include "CryGame/Game.h"
#include "CryGame/HUD/TeamSelectionPreview.h"
#include "CryMP/Common/Executor.h"
#include "CryMP/Common/GSMasterHook.h"
#include "CryMP/Common/ScriptBind_CPPAPI.h"
#include "CryMP/Common/ServerPAK.h"
#include "CrySystem/GameWindow.h"
#include "CrySystem/Logger.h"
#include "CrySystem/RandomGenerator.h"
#include "Launcher/Resources.h"
#include "Library/Util.h"
#include "Library/WinAPI.h"

#include "Client.h"
#include "FileDownloader.h"
#include "FileCache.h"
#include "HandGripRegistry.h"
#include "MapDownloader.h"
#include "ScriptCommands.h"
#include "ScriptCallbacks.h"
#include "ServerBrowser.h"
#include "ServerConnector.h"
#include "ParticleManager.h"
#include "DrawTools.h"
#include "FFontHooks.h"

#include "config.h"
#include "version.h"

void Client::InitMasters()
{
	m_masters.clear();

	if (const std::string_view mastersArg(WinAPI::CmdLine::GetArgValue("-masters")); !mastersArg.empty())
	{
		for (const std::string_view& master : Util::Split(mastersArg, ","))
		{
			m_masters.emplace_back(master);
		}
	}

	if (m_masters.empty())
	{
		std::string defaultMaster{ "crymp.org" };
		if (WinAPI::GetLocale() == "ru-RU") {
			defaultMaster = "proxy.crymp.org";
		}
		m_masters.emplace_back(defaultMaster);
	}

	m_pScriptCallbacks->OnMasterResolved();
}

void Client::SetVersionInLua()
{
	gEnv->pScriptSystem->SetGlobalValue("CRYMP_CLIENT", CRYMP_VERSION);
	gEnv->pScriptSystem->SetGlobalValue("CRYMP_CLIENT_STRING", CRYMP_VERSION_STRING);
	gEnv->pScriptSystem->SetGlobalValue("CRYMP_CLIENT_BITS", CRYMP_BITS);
}

std::string Client::GenerateRandomCDKey()
{
	constexpr std::string_view TABLE = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

	std::string key;
	key.resize(20);

	for (char& ch : key)
	{
		ch = TABLE[RandomGenerator::GenerateIndex(TABLE.size())];
	}

	return key;
}

void Client::SetRandomCDKey()
{
	const std::string key = GenerateRandomCDKey();

	CryLogAlways("[CryMP] Using random CD-Key '%s'", key.c_str());

	gEnv->pNetwork->SetCDKey(key.c_str());
}

void Client::OnConnectCmd(IConsoleCmdArgs *pArgs)
{
	IConsole *pConsole = gEnv->pConsole;

	const char *host = "";
	const char *port = "";

	if (pArgs->GetArgCount() > 1)
	{
		host = pArgs->GetArg(1);
	}
	else
	{
		ICVar* pClServerAddr = pConsole->GetCVar("cl_serveraddr");
		if (pClServerAddr)
		{
			host = pClServerAddr->GetString();
		}
	}

	if (pArgs->GetArgCount() > 2)
	{
		port = pArgs->GetArg(2);
	}
	else
	{
		ICVar* pClServerPort = pConsole->GetCVar("cl_serverport");
		if (pClServerPort)
		{
			port = pClServerPort->GetString();
		}
	}

	ServerInfo server;
	server.master = gClient->m_masters[0];
	server.public_host = host;
	server.public_port = atoi(port);
	server.SplitPublicPort();

	gClient->GetServerConnector()->Connect(server);
}

void Client::OnReconnectCmd(IConsoleCmdArgs *pArgs)
{
	gClient->GetServerConnector()->Reconnect();
}

void Client::OnDisconnectCmd(IConsoleCmdArgs *pArgs)
{
	gClient->GetServerConnector()->Disconnect();
}

void Client::OnKeyBindCmd(IConsoleCmdArgs* pArgs)
{
	const int argCount = pArgs->GetArgCount();

	if (argCount > 2)
	{
		std::string command;

		for (int i = 2; i < argCount; i++)
		{
			command += pArgs->GetArg(i);
			command += ' ';
		}

		gClient->AddKeyBind(pArgs->GetArg(1), command);
	}
}

void Client::OnDumpKeyBindsCmd(IConsoleCmdArgs* pArgs)
{
	struct Sink : public IKeyBindDumpSink
	{
		void OnKeyBindFound(const char* key, const char* command) override
		{
			CryLogAlways("$8%10s : %s", key, command);
		}
	};

	Sink sink;
	gEnv->pConsole->DumpKeyBinds(&sink);

	for (const KeyBind& bind : gClient->m_keyBinds)
	{
		CryLogAlways("%10s : %s", bind.key.c_str(), bind.command.c_str());
	}
}

Client::Client()
{
	m_hwid = Util::GetHWID("idsvc");
	m_locale = WinAPI::GetLocale();
	m_timezone = std::to_string(WinAPI::GetTimeZoneBias());
}

Client::~Client()
{
}

void Client::Init(IGameFramework *pGameFramework)
{
	IConsole *pConsole = gEnv->pConsole;
	IScriptSystem *pScriptSystem = gEnv->pScriptSystem;
	IEntitySystem *pEntitySystem = gEnv->pEntitySystem;

	m_pGameFramework = pGameFramework;

	// initialize client components
	m_pExecutor          = std::make_unique<Executor>();
	m_pHTTPClient        = std::make_unique<HTTPClient>(*m_pExecutor);
	m_pFileDownloader    = std::make_unique<FileDownloader>();
	m_pFileCache         = std::make_unique<FileCache>();
	m_pHandGripRegistry  = std::make_unique<HandGripRegistry>();
	m_pMapDownloader     = std::make_unique<MapDownloader>();
	m_pGSMasterHook      = std::make_unique<GSMasterHook>();
	m_pScriptCommands    = std::make_unique<ScriptCommands>();
	m_pScriptCallbacks   = std::make_unique<ScriptCallbacks>();
	m_pScriptBind_CPPAPI = std::make_unique<ScriptBind_CPPAPI>();
	m_pServerBrowser     = std::make_unique<ServerBrowser>();
	m_pServerConnector   = std::make_unique<ServerConnector>();
	m_pServerPAK         = std::make_unique<ServerPAK>();
	m_pParticleManager   = std::make_unique<ParticleManager>();
	m_pDrawTools         = std::make_unique<DrawTools>();

	PatchCryFont();

	// register engine listeners
	pGameFramework->RegisterListener(this, "crymp-client", FRAMEWORKLISTENERPRIORITY_DEFAULT);
	pGameFramework->GetILevelSystem()->AddListener(this);
	pEntitySystem->AddSink(this);

	// replace connect, disconnect, and bind console commands
	pConsole->RemoveCommand("connect");
	pConsole->RemoveCommand("disconnect");
	pConsole->RemoveCommand("bind");
	pConsole->AddCommand("connect", OnConnectCmd, VF_RESTRICTEDMODE, "Usage: connect [HOST] [PORT]");
	pConsole->AddCommand("reconnect", OnReconnectCmd, VF_RESTRICTEDMODE, "Usage: reconnect");
	pConsole->AddCommand("disconnect", OnDisconnectCmd, VF_RESTRICTEDMODE, "Usage: disconnect");
	pConsole->AddCommand("bind", OnKeyBindCmd, VF_NOT_NET_SYNCED, "Usage: bind key command");
	pConsole->AddCommand("dumpbinds", OnDumpKeyBindsCmd, VF_RESTRICTEDMODE, "Usage: dumpbinds");

	ICVar* pSvPassword = pConsole->GetCVar("sv_password");
	if (pSvPassword)
	{
		// disable adding password flag to GameSpy server report
		pSvPassword->SetOnChangeCallback(nullptr);
	}

	ICVar* pSvGsReport = pConsole->GetCVar("sv_gs_report");
	if (pSvGsReport)
	{
		// disable GameSpy server report
		pSvGsReport->Set(0);
	}

	ICVar* pSvGsTrackStats = pConsole->GetCVar("sv_gs_trackstats");
	if (pSvGsTrackStats)
	{
		// disable collecting game statistics for GameSpy
		pSvGsTrackStats->Set(0);
	}

	if (!WinAPI::CmdLine::HasArg("-keepcdkey"))
	{
		// workaround for legacy servers with CD-Key check
		SetRandomCDKey();
	}

	SetVersionInLua();

	// execute Lua scripts
	pScriptSystem->ExecuteFile("CryMP/Scripts/JSON.lua", true, true);
	pScriptSystem->ExecuteFile("CryMP/Scripts/RPC.lua", true, true);
	pScriptSystem->ExecuteFile("CryMP/Scripts/Client.lua", true, true);
	pScriptSystem->ExecuteFile("CryMP/Scripts/HandGripData.lua", true, true);

	ReloadLocalizationLua();

	InitMasters();

	m_pServerBrowser->QueryClientPublicAddress();

	// initialize the game
	// mods are not supported
	m_pGame = new CGame();
	m_pGame->Init(pGameFramework);

	m_pFileCache->Cleanup(14 * 86400);

	WarmupRendererTextPath();
}

void Client::UpdateLoop()
{
	gEnv->pConsole->ExecuteString("exec autoexec.cfg");

	const bool haveFocus = true;
	const unsigned int updateFlags = 0;

	while (GameWindow::GetInstance().OnUpdate() && m_pGame->Update(haveFocus, updateFlags))
	{
		Logger::GetInstance().OnUpdate();

		FrameMark;
	}

	GameWindow::GetInstance().OnQuit();
}

void Client::HttpGet(const std::string_view& url, std::function<void(HTTPClientResult&)> callback)
{
	HTTPClientRequest request;
	request.method = "GET";
	request.url = url;
	request.callback = std::move(callback);

	HttpRequest(std::move(request));
}

void Client::HttpRequest(HTTPClientRequest&& request)
{
	if (request.url.find("/ads") == std::string::npos)
	{
		// enrich the request if it goes towards the master, but not advertising related
		for (const std::string& master : m_masters)
		{
			if (Util::StartsWith(request.url, GetMasterServerAPI(master)))
			{
				request.headers["X-Sfwcl-HWID"] = m_hwid;
				request.headers["X-Sfwcl-Locale"] = m_locale;
				request.headers["X-Sfwcl-Tz"] = m_timezone;
				request.headers["X-Sfwcl-Ver"] = CRYMP_VERSION_STRING;
				break;
			}
		}
	}

	m_pHTTPClient->Request(std::move(request));
}

std::string Client::GetMasterServerAPI(const std::string & master)
{
	if (master.empty())
	{
		return "https://" + m_masters[0] + "/api";
	}
	else
	{
		int a = 0, b = 0, c = 0, d = 0;
		// in case it is IP, don't use HTTPS
		if (sscanf(master.c_str(), "%d.%d.%d.%d", &a, &b, &c, &d) == 4 || master == "localhost")
			return "http://" + master + "/api";
		else
			return "https://" + master + "/api";
	}
}

void Client::AddKeyBind(const std::string_view& key, const std::string_view& command)
{
	for (KeyBind& bind : m_keyBinds)
	{
		if (bind.key == key)
		{
			bind.command = command;
			return;
		}
	}

	KeyBind& bind = m_keyBinds.emplace_back();
	bind.key = key;
	bind.command = command;

	if (m_pGameFramework->GetClientActor())
	{
		bind.createdInGame = true;
	}
}

void Client::AddKeyBind(const std::string_view& key, HSCRIPTFUNCTION function)
{
	for (KeyBind& bind : m_keyBinds)
	{
		if (bind.key == key)
		{
			bind.function = SmartScriptFunction(gEnv->pScriptSystem, function);
			return;
		}
	}

	KeyBind& bind = m_keyBinds.emplace_back();
	bind.key = key;
	bind.function = SmartScriptFunction(gEnv->pScriptSystem, function);

	if (m_pGameFramework->GetClientActor())
	{
		bind.createdInGame = true;
	}
}

void Client::OnKeyPress(const std::string_view& key)
{
	if (key == "lalt")
	{
		m_hudScaleModifierDown = true;
		return;
	}

	if (m_hudScaleModifierDown)
	{
		if (key == "up")
		{
			m_hudScaleDirection = 1;
			return;
		}

		if (key == "down")
		{
			m_hudScaleDirection = -1;
			return;
		}

		if (key == "right")
		{
			ICVar* pHudScale = gEnv->pConsole->GetCVar("hud_scale");
			if (pHudScale)
				pHudScale->Set(1.0f);

			m_hudScaleDirection = 0;
			return;
		}
	}

	for (const KeyBind& bind : m_keyBinds)
	{
		if (bind.key == key)
		{
			if (!bind.command.empty())
			{
				gEnv->pConsole->ExecuteString(bind.command.c_str());
			}
			if (bind.function)
			{
				IScriptSystem* pSS = gEnv->pScriptSystem;
				if (pSS->BeginCall(bind.function))
				{
					pSS->PushFuncParam(1); //press
					pSS->EndCall();
				}
			}
		}
	}
}

void Client::OnKeyRelease(const std::string_view& key)
{
	if (key == "lalt")
	{
		m_hudScaleModifierDown = false;
		m_hudScaleDirection = 0;
		return;
	}

	if (key == "up" || key == "down" || key == "right")
	{
		m_hudScaleDirection = 0;

		if (m_hudScaleModifierDown)
			return;
	}

	for (const KeyBind& bind : m_keyBinds)
	{
		if (bind.key == key)
		{
			if (bind.function)
			{
				IScriptSystem* pSS = gEnv->pScriptSystem;
				if (pSS->BeginCall(bind.function))
				{
					pSS->PushFuncParam(2); //release
					pSS->EndCall();
				}
			}
		}
	}
}

void Client::ClearKeyBinds()
{
	const auto createdInGame = [](KeyBind& bind) -> bool
	{
		return bind.createdInGame;
	};

	m_keyBinds.erase(std::remove_if(m_keyBinds.begin(), m_keyBinds.end(), createdInGame), m_keyBinds.end());

}

void Client::OnPostUpdate(float deltaTime)
{
	FUNCTION_PROFILER(gEnv->pSystem, PROFILE_GAME);

	m_pExecutor->OnUpdate();
	m_pScriptCallbacks->OnUpdate(deltaTime);
	m_pDrawTools->OnUpdate();

	UpdateHudScale(deltaTime);
}

void Client::OnSaveGame(ISaveGame *pSaveGame)
{
}

void Client::OnLoadGame(ILoadGame *pLoadGame)
{
}

void Client::OnLevelEnd(const char *nextLevel)
{
}

void Client::OnActionEvent(const SActionEvent & event)
{
	FUNCTION_PROFILER(gEnv->pSystem, PROFILE_GAME);

	switch (event.m_event)
	{
		case eAE_disconnected:
		{
			m_pPendingPreloadLevel = nullptr;

			EDisconnectionCause reason = static_cast<EDisconnectionCause>(event.m_value);
			const char *message = event.m_description;

			m_pScriptCallbacks->OnDisconnect(reason, message);
			m_pServerPAK->OnDisconnect(reason, message);
			m_pDrawTools->OnDisconnect(reason, message);
			m_pServerConnector->OnDisconnect();

			// prevent evil servers from changing the client version
			SetVersionInLua();

			// clear binds on disconnect
			ClearKeyBinds();

			break;
		}
		case eAE_resetBegin:
		{
			m_pScriptCallbacks->OnLoadingStart();
			break;
		}
		case eAE_languageChanged:
		{
			ReloadLocalizationLua();
			break;
		}
		case eAE_channelCreated:
		case eAE_channelDestroyed:
		case eAE_connectFailed:
		case eAE_connected:
		case eAE_clientDisconnected:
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

void Client::OnLevelNotFound(const char *levelName)
{
}

void Client::OnLoadingStart(ILevelInfo *pLevel)
{
	m_pPendingPreloadLevel = nullptr;
	TeamSelectionPreview::Reset();

	this->FixCVars();

	gEnv->pScriptSystem->ForceGarbageCollection();

	m_pScriptCallbacks->OnLoadingStart();
	m_pPendingPreloadLevel = pLevel;
}

void Client::OnLoadingComplete(ILevel *pLevel)
{
	m_pPendingPreloadLevel = nullptr;
	CGame::EnsureAINavigationMesh(pLevel);
	TeamSelectionPreview::Preload();
}

void Client::OnLoadingError(ILevelInfo *pLevel, const char *error)
{
	m_pPendingPreloadLevel = nullptr;
	TeamSelectionPreview::Reset();
}

void Client::OnLoadingProgress(ILevelInfo *pLevel, int progressAmount)
{
	if (pLevel && pLevel == m_pPendingPreloadLevel)
	{
		// The preload can report more loading progress while creating CGA instances.
		m_pPendingPreloadLevel = nullptr;
		m_pServerPAK->OnFirstLoadingProgress();
	}
}

bool Client::OnBeforeSpawn(SEntitySpawnParams& params)
{
	FUNCTION_PROFILER(gEnv->pSystem, PROFILE_GAME);

	//CryMP: Archetype Loader
	if (params.sName && params.sName[0] == '*')
	{
		const char* name = params.sName + 1;
		const char* archetypeEnd = strchr(name, '|');

		if (archetypeEnd)
		{
			const std::string archetypeName(name, archetypeEnd - name);

			if (!gEnv->bServer)
			{
				params.sName = archetypeEnd + 1;
			}
			params.pArchetype = gEnv->pEntitySystem->LoadEntityArchetype(archetypeName.c_str());

			if (!params.pArchetype && params.pClass)
			{
				CryLogWarningAlways("[CryMP] Archetype '%s' not found for entity %s",
					archetypeName.c_str(),
					params.pClass->GetName()
				);

				if (gEnv->bServer) //If archetype loading failed, don't proceed spawn on the server
					return false;
			}
		}
	}

	return true;
}

void Client::OnSpawn(IEntity *pEntity, SEntitySpawnParams & params)
{
	FUNCTION_PROFILER(gEnv->pSystem, PROFILE_GAME);

	m_pScriptCallbacks->OnSpawn(pEntity);

	m_lastSpawnId = pEntity->GetId();
}

bool Client::OnRemove(IEntity *pEntity)
{
	return true;
}

void Client::OnEvent(IEntity *pEntity, SEntityEvent & event)
{
	if (gEnv->bServer || !gEnv->bMultiplayer)
		return;

	if (event.event == ENTITY_EVENT_START_GAME)
	{
		IPhysicalEntity* pPhysEnt = pEntity->GetPhysics();
		if (!pPhysEnt)
			return;

		pEntity->SetTimer(Timers::PHYSICS_POS_SYNC, 1000.f);
	}
	else if (event.event == ENTITY_EVENT_TIMER)
	{
		if (event.nParam[0] == Timers::PHYSICS_POS_SYNC)
		{
			SynchWithPhysicsPosition(pEntity);
		}
	}
}

void Client::SynchWithPhysicsPosition(IEntity* pEntity)
{
	IPhysicalEntity* pPhysEnt = pEntity ? pEntity->GetPhysics() : nullptr;
	if (!pPhysEnt)
		return;

	pe_status_pos status;
	if (pPhysEnt->GetStatus(&status))
	{
		const Vec3 physicsPos = status.pos;
		const Vec3 worldPos = pEntity->GetWorldPos();

		const float dist = worldPos.GetDistance(physicsPos);

		if (dist > 0.5f)
		{
			CryLog("%s [%s] synching object position (Distance: %.2f)",
				pEntity->GetClass()->GetName(),
				pEntity->GetName(),
				dist
			);

			pe_action_awake awake;
			awake.bAwake = 1;
			pPhysEnt->Action(&awake);
		}
	}
}

template<int Value>
static void LockCVarValueTo(const char* cvar)
{
	ICVar* pCVar = gEnv->pConsole->GetCVar(cvar);
	if (pCVar)
	{
		if (gEnv->bMultiplayer)
		{
			pCVar->Set(Value);
		}

		pCVar->SetOnChangeCallback([](ICVar* pCVar) {
			if (gEnv->bMultiplayer)
			{
				pCVar->Set(Value);
			}
		});
	}
}

static void LimitDetailMaterialsViewDistMinValue(const char* cvar)
{
	constexpr float MIN_VALUE = 64.f;  // low spec

	ICVar* pCVar = gEnv->pConsole->GetCVar(cvar);
	if (pCVar)
	{
		if (gEnv->bMultiplayer && pCVar->GetFVal() < MIN_VALUE)
		{
			pCVar->Set(MIN_VALUE);
		}

		// can't be net-synced because the value is not the same in all specs:
		// ... e_detail_materials_view_dist_xy = 64/2048/2048/2048/2048
		// ... e_detail_materials_view_dist_z = 64/128/128/128/128
		pCVar->SetOnChangeCallback([](ICVar* pCVar) {
			if (gEnv->bMultiplayer && pCVar->GetFVal() < MIN_VALUE)
			{
				pCVar->Set(MIN_VALUE);
			}
		});
	}
}

void Client::FixCVars()
{
	ICVar* pLodMin = gEnv->pConsole->GetCVar("e_lod_min");
	if (pLodMin && pLodMin->GetIVal())
	{
		// CryMP: Temporary fix for invisible objects
		pLodMin->Set(0);
		CryLogAlways("$3[CryMP] Setting Min LOD to zero");
	}

	// CryMP: problematic cvars that aren't net-synced
	LockCVarValueTo<0>("r_ATOC");  // non-zero value hides vegetation
	LockCVarValueTo<1>("e_decals");  // zero value hides roads and stuff
	LockCVarValueTo<1>("r_WaterReflections");  // zero value makes the ocean black

	// CryMP: these cvars are not net-synced and break terrain textures when set too low (zero)
	LimitDetailMaterialsViewDistMinValue("e_detail_materials_view_dist_xy");
	LimitDetailMaterialsViewDistMinValue("e_detail_materials_view_dist_z");
}

void Client::ReloadLocalizationLua()
{
	if (!gEnv->pScriptSystem->ExecuteFile("CryMP/Scripts/Localization.lua", true, true))
	{
		CryLogAlways("$4[CryMP] Failed to load Localization.lua");
	}
}

void Client::WarmupRendererTextPath()
{
	// TEMP WORKAROUND for black console bug (mainly DX10).
	//
	// Queues one 2D text draw so the renderer/CryFont text path is initialized
	// early. Without this, the console can render black on some maps
	// (for example Poolday) because the text pipeline was not touched yet.
	//
	// Note:
	// - The string must not be empty, otherwise fix won't work
	// - This draw only happens for one frame and is effectively not visible.
	//
	// Proper fix belongs in the renderer / CryFont initialization path.

	float color[] = { 1.f, 1.f, 1.f, 0.f };
	gEnv->pRenderer->Draw2dLabel(1.f, 1.f, 1.f, color, false, ".");
}

void Client::UpdateHudScale(float deltaTime)
{
	if (!m_hudScaleDirection)
		return;

	ICVar* pHudScale = gEnv->pConsole->GetCVar("hud_scale");
	if (!pHudScale)
		return;

	constexpr float minScale = 0.4f;
	constexpr float maxScale = 1.2f;
	constexpr float speed = 0.45f;

	float scale = pHudScale->GetFVal();
	scale += speed * deltaTime * static_cast<float>(m_hudScaleDirection);
	scale = clamp_tpl(scale, minScale, maxScale);

	pHudScale->Set(scale);
}
