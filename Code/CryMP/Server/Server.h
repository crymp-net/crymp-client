#pragma once

#include <memory>
#include <optional>
#include <string>

#include "CryCommon/CryAction/IGameFramework.h"
#include "CryCommon/CryAction/ILevelSystem.h"

class CGame;
class Executor;
class HTTPClient;
class ScriptBind_CPPAPI;

class Server : public IGameFrameworkListener, public ILevelSystemListener
{
public:
	CGame *pGame = nullptr;
	IGameFramework* pGameFramework = nullptr;

	std::unique_ptr<Executor> pExecutor;
	std::unique_ptr<HTTPClient> pHttpClient;

	std::unique_ptr<ScriptBind_CPPAPI> m_pScriptBind_CPPAPI;

	Server();
	~Server();

	void Init(IGameFramework* pGameFramework);
	void UpdateLoop();
	
	void HttpRequest(HTTPClientRequest&& request);

private:
	// IGameFrameworkListener
	void OnPostUpdate(float deltaTime) override;
	void OnSaveGame(ISaveGame* saveGame) override;
	void OnLoadGame(ILoadGame* loadGame) override;
	void OnLevelEnd(const char* nextLevel) override;
	void OnActionEvent(const SActionEvent& event) override;

	// ILevelSystemListener
	void OnLevelNotFound(const char* levelName) override;
	void OnLoadingStart(ILevelInfo* pLevel) override;
	void OnLoadingComplete(ILevel* pLevel) override;
	void OnLoadingError(ILevelInfo* pLevel, const char* error) override;
	void OnLoadingProgress(ILevelInfo* pLevel, int progressAmount) override;
};

///////////////////////
inline Server* gServer;
///////////////////////
