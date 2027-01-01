/*************************************************************************
Crytek Source File.
Copyright (C), Crytek Studios, 2001-2004.
-------------------------------------------------------------------------
$Id$
$DateTime$

-------------------------------------------------------------------------
History:
- 29:9:2004: Created by Filippo De Luca

*************************************************************************/
#include "CryCommon/CrySystem/ISystem.h"
#include "CryGame/Game.h"
#include "CryGame/GameCVars.h"
#include "CryGame/GameActions.h"
#include "Player.h"
#include "PlayerView.h"
#include "CryCommon/CryGame/GameUtils.h"

#include "CryGame/Items/Weapons/Weapon.h"
#include "CryGame/Items/Weapons/WeaponSystem.h"
#include "CryGame/Items/Weapons/OffHand.h"
#include "CryGame/Items/Weapons/Fists.h"
#include "CryGame/GameRules.h"

#include "CryCommon/CryAction/IViewSystem.h"
#include "CryCommon/CryAction/IItemSystem.h"
#include "CryCommon/CryPhysics/IPhysics.h"
#include "CryCommon/CryAnimation/ICryAnimation.h"
#include "CryCommon/CryAISystem/IAISystem.h"
#include "CryCommon/CryAISystem/IAgent.h"
#include "CryCommon/CryAction/IVehicleSystem.h"
#include "CryCommon/CryNetwork/ISerialize.h"
#include "CryCommon/CrySoundSystem/ISound.h"
#include "CryCommon/CryAction/IMaterialEffects.h"
#include "CryCommon/CryAction/IGameplayRecorder.h"
#include "CryCommon/CrySystem/IConsole.h"

#include "CryCommon/CryRenderer/IRenderAuxGeom.h"
#include "CryCommon/CryAction/IWorldQuery.h"

#include "CryCommon/CryAction/IGameTokens.h"

#include "CryCommon/CryAction/IDebugHistory.h"

#include "CryCommon/CrySoundSystem/IMusicSystem.h"
#include "CryCommon/CryCore/StringUtils.h"


#include "PlayerMovementController.h"

#include "CryGame/HUD/HUD.h"
#include "CryGame/HUD/HUDRadar.h"
#include "CryGame/HUD/HUDCrosshair.h"
#include "CryGame/HUD/HUDVehicleInterface.h"
#include "CryGame/HUD/HUDScopes.h"

#include "PlayerMovement.h"
#include "PlayerRotation.h"
#include "PlayerInput.h"
#include "NetPlayerInput.h"

#include "CryCommon/CryAnimation/CryCharAnimationParams.h"

#include "CryGame/Vehicles/VehicleClient.h"

#include "CryGame/Items/Weapons/Projectiles/AVMine.h"
#include "CryGame/Items/Weapons/Projectiles/Claymore.h"

#include "CryGame/Items/Weapons/Binocular.h"
#include "CryGame/SoundMoods.h"

// enable this to check nan's on position updates... useful for debugging some weird crashes
#define ENABLE_NAN_CHECK

#ifdef ENABLE_NAN_CHECK
#define CHECKQNAN_FLT(x) \
	assert(((*(unsigned*)&(x))&0xff000000) != 0xff000000u && (*(unsigned*)&(x) != 0x7fc00000))
#else
#define CHECKQNAN_FLT(x) (void*)0
#endif

#define CHECKQNAN_VEC(v) \
	CHECKQNAN_FLT(v.x); CHECKQNAN_FLT(v.y); CHECKQNAN_FLT(v.z)

#define REUSE_VECTOR(table, name, value)	\
	{ if (table->GetValueType(name) != svtObject) \
	{ \
	table->SetValue(name, (value)); \
	} \
		else \
	{ \
	SmartScriptTable v; \
	table->GetValue(name, v); \
	v->SetValue("x", (value).x); \
	v->SetValue("y", (value).y); \
	v->SetValue("z", (value).z); \
	} \
	}

#define RANDOM() ((((float)cry_rand()/(float)RAND_MAX)*2.0f)-1.0f)
#define RANDOMR(a,b) ((float)a + ((cry_rand()/(float)RAND_MAX)*(float)(b-a)))

#undef CALL_PLAYER_EVENT_LISTENERS
#define CALL_PLAYER_EVENT_LISTENERS(func) \
{ \
	if (m_playerEventListeners.empty() == false) \
	{ \
		CPlayer::TPlayerEventListeners::const_iterator iter = m_playerEventListeners.begin(); \
		CPlayer::TPlayerEventListeners::const_iterator cur; \
		while (iter != m_playerEventListeners.end()) \
		{ \
			cur = iter; \
			++iter; \
			(*cur)->func; \
		} \
	} \
}

static bool		m_merciTimeStarted = false;
static bool		m_merciHealthUpdated = false;	//client only mercy time
static float	m_merciTimeLastHit = 0.0f;

CPlayer::TAlienInterferenceParams CPlayer::m_interferenceParams;
unsigned int CPlayer::s_ladderMaterial = 0;

#define SafePhysEntGetStatus(pPhysEnt, status)		\
if ((pPhysEnt != NULL) &&													\
		(pPhysEnt->GetStatus(status) == 0))						\
{																									\
	int t = status.type;														\
	memset(&status, 0, sizeof(status));							\
	status.type = t;																\
}																									\

#define SafePhysEntGetParams(pPhysEnt, params)		\
if ((pPhysEnt != NULL) &&													\
		(pPhysEnt->GetParams(params) == 0))						\
{																									\
	int t = params.type;														\
	memset(&params, 0, sizeof(params));							\
	params.type = t;																\
}																									\


CPlayer::CPlayer()
{
	m_pInteractor = 0;

	for (int i = 0; i < ESound_Player_Last; ++i)
		m_sounds[i] = 0;
	m_sprintTimer = 0.0f;
	m_bSpeedSprint = false;
	m_bHasAssistance = false;
	m_timedemo = false;
	m_ignoreRecoil = false;

	m_pNanoSuit = NULL;
	m_pVehicleClient = 0;

	m_pVoiceListener = NULL;

	m_lastRequestedVelocity.Set(0, 0, 0);

	m_openingParachute = false;

	m_drownEffectDelay = 0.0f;
	m_underwaterBubblesDelay = 0.0f;
	m_stickySurfaceTimer = 0.0f;
	m_fLowHealthSoundMood = 0.0f;

	m_sufferingHighLatency = false;

	m_bConcentration = false;
	m_fConcentrationTimer = -1.0f;

	m_viewQuatFinal.SetIdentity();
	m_baseQuat.SetIdentity();
	m_eyeOffset.Set(0, 0, 0);
	m_weaponOffset.Set(0, 0, 0);

	m_pDebugHistoryManager = NULL;
	m_pSoundProxy = 0;
	m_bVoiceSoundPlaying = false;
	m_bVoiceSoundRecursionFlag = false;

	m_vehicleViewDir.Set(0, 1, 0);
	m_vehicleViewDirSmooth.Set(0, 1, 0);
	m_netAimDir.Set(0, 1, 0);
	m_netAimDirSmooth.Set(0, 1, 0);
	m_tpLeanOffset = 0.0f;
	m_tpProneOffset = 0.0f;
	m_lastAIStance = STANCE_NULL;
	m_lastAIActions = 0;
	m_lastAIMove.zero();
	m_lastAILook.Set(0, 1, 0);
	m_aiMoveDir.zero();
	m_aiLookPos.zero();
	m_aiAimPos.zero();
	m_aiFirePos.zero();
	m_aiHasFireTarget = false;
	m_aiWantFire = false;
	m_aiWantSprint = false;
	m_aiWantJump = false;
	m_aiControlActive = false;
	m_aiFiring = false;
	m_aiAllowVehicles = false;
	m_aiDriving = false;
	m_aiDriveTarget.zero();
	m_aiDriveSpeed = 0.0f;
	m_aiDriveWantExit = false;
}

CPlayer::~CPlayer()
{
	if (m_pDebugHistoryManager)
	{
		m_pDebugHistoryManager->Release();
	}

	StopLoopingSounds();

	if (IsClient())
	{
		ResetScreenFX();

		InitInterference();

		SAFE_HUD_FUNC(PlayerIdSet(0));

		g_pGame->DestroyHUD(); //CryMP
	}

	m_pPlayerInput = nullptr;

	ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
	if (pCharacter)
		pCharacter->GetISkeletonPose()->SetPostProcessCallback0(nullptr, nullptr);

	if (m_pNanoSuit)
		delete m_pNanoSuit;

	if (m_pVehicleClient)
	{
		g_pGame->GetIGameFramework()->GetIVehicleSystem()->RegisterVehicleClient(0);
		delete m_pVehicleClient;
	}

	if (m_pVoiceListener)
		GetGameObject()->ReleaseExtension("VoiceListener");
	if (m_pInteractor)
		GetGameObject()->ReleaseExtension("Interactor");

	if (gEnv->pSoundSystem && IsClient())
		gEnv->pSoundSystem->RemoveEventListener(this);
}

bool CPlayer::Init(IGameObject* pGameObject)
{
	if (!CActor::Init(pGameObject))
		return false;

	Revive(ReasonForRevive::FROM_INIT);

	if (GetEntityId() == LOCAL_PLAYER_ENTITY_ID && !m_pNanoSuit) //client player always has a nanosuit (else the HUD doesn't work)
		m_pNanoSuit = new CNanoSuit();

	return true;
}

void CPlayer::PostInit(IGameObject* pGameObject)
{
	CActor::PostInit(pGameObject);

	ResetAnimGraph();

	if (gEnv->bMultiplayer && !gEnv->bServer)
	{
		GetGameObject()->SetUpdateSlotEnableCondition(this, 0, eUEC_WithoutAI); //CryMP: Ghost Bug Fix #3
	}
}

void CPlayer::InitClient(int channelId)
{
	GetGameObject()->InvokeRMI(CActor::ClSetSpectatorMode(), CActor::SetSpectatorModeParams(GetSpectatorMode(), 0), eRMI_ToClientChannel | eRMI_NoLocalCalls, channelId);

	CActor::InitClient(channelId);
}

void CPlayer::InitLocalPlayer()
{
	GetGameObject()->SetUpdateSlotEnableCondition(this, 0, eUEC_WithoutAI);

	m_pVehicleClient = new CVehicleClient;
	m_pVehicleClient->Init();

	IVehicleSystem* pVehicleSystem = g_pGame->GetIGameFramework()->GetIVehicleSystem();
	assert(pVehicleSystem);

	pVehicleSystem->RegisterVehicleClient(m_pVehicleClient);

	if (gEnv->pSoundSystem && IsClient() && !gEnv->bMultiplayer)
		gEnv->pSoundSystem->AddEventListener(this, true);
}

void CPlayer::InitInterference()
{
	m_interferenceParams.clear();

	IEntityClassRegistry* pRegistry = gEnv->pEntitySystem->GetClassRegistry();
	IEntityClass* pClass = 0;

	if ((pClass = pRegistry->FindClass("Trooper")) != nullptr)
		m_interferenceParams.insert(std::make_pair(pClass, SAlienInterferenceParams(5.f)));

	if ((pClass = pRegistry->FindClass("Scout")) != nullptr)
		m_interferenceParams.insert(std::make_pair(pClass, SAlienInterferenceParams(20.f)));

	if ((pClass = pRegistry->FindClass("Hunter")) != nullptr)
		m_interferenceParams.insert(std::make_pair(pClass, SAlienInterferenceParams(40.f)));
}

void CPlayer::BindInputs(IAnimationGraphState* pAGState)
{
	CActor::BindInputs(pAGState);

	if (pAGState)
	{
		m_inputAction = pAGState->GetInputId("Action");
		m_inputItem = pAGState->GetInputId("Item");
		m_inputUsingLookIK = pAGState->GetInputId("UsingLookIK");
		m_inputAiming = pAGState->GetInputId("Aiming");
		m_inputVehicleName = pAGState->GetInputId("Vehicle");
		m_inputVehicleSeat = pAGState->GetInputId("VehicleSeat");
		m_inputPseudoSpeed = pAGState->GetInputId("PseudoSpeed");
	}

	ResetAnimGraph();
}

void CPlayer::ResetAnimGraph()
{
	if (m_pAnimatedCharacter)
	{
		IAnimationGraphState* pAGState = m_pAnimatedCharacter->GetAnimationGraphState();
		if (pAGState != NULL)
		{
			pAGState->SetInput(m_inputItem, "nw");
			m_pAnimatedCharacter->GetAnimationGraphState()->SetInput("Signal", "none");
			m_pAnimatedCharacter->GetAnimationGraphState()->SetInput(m_inputVehicleName, "none");
			m_pAnimatedCharacter->GetAnimationGraphState()->SetInput(m_inputVehicleSeat, 0);
			m_pAnimatedCharacter->GetAnimationGraphState()->SetInput("waterLevel", 0);
			//marcok: m_pAnimatedCharacter->GetAnimationGraphState()->SetInput( m_inputHealth, GetHealth() );
		}

		m_pAnimatedCharacter->SetParams(m_pAnimatedCharacter->GetParams().ModifyFlags(eACF_ImmediateStance, 0));
	}

	SetStance(STANCE_RELAXED);
}

void CPlayer::ProcessEvent(SEntityEvent& event)
{
	if (event.event == ENTITY_EVENT_TIMER && event.nParam[0] == CNanoSuit::CloakBlendTimer)
	{
		if (m_pNanoSuit)
		{
			m_pNanoSuit->FinishRemoteCloakBlend();
		}
		return;
	}

	if (event.event == ENTITY_EVENT_HIDE || event.event == ENTITY_EVENT_UNHIDE)
	{
		//
	}
	else
		if (event.event == ENTITY_EVENT_INVISIBLE || event.event == ENTITY_EVENT_VISIBLE)
		{
			//
		}
		else if (event.event == ENTITY_EVENT_XFORM)
		{
			if (gEnv->bMultiplayer)
			{
				// if our local player is spectating this one, move it to this position
				CPlayer* pPlayer = (CPlayer*)gEnv->pGame->GetIGameFramework()->GetClientActor();
				if (pPlayer && pPlayer->GetSpectatorMode() == CPlayer::eASM_Follow && pPlayer->GetSpectatorTarget() == GetEntityId())
				{
					// local player is spectating us. Move them to our position
					pPlayer->MoveToSpectatorTargetPosition();
				}
			}

			int flags = event.nParam[0];
			if (flags & ENTITY_XFORM_ROT && !(flags & (ENTITY_XFORM_USER | ENTITY_XFORM_PHYSICS_STEP)))
			{
				if (flags & (ENTITY_XFORM_TRACKVIEW | ENTITY_XFORM_EDITOR | ENTITY_XFORM_TIMEDEMO))
					m_forcedRotation = true;
				else
					m_forcedRotation = false;

				Quat rotation = GetEntity()->GetRotation();

				if ((m_linkStats.linkID == 0) || ((m_linkStats.flags & LINKED_FREELOOK) == 0))
				{
					if (!gEnv->pSystem->IsSerializingFile())
					{
						m_linkStats.viewQuatLinked = m_linkStats.baseQuatLinked = rotation;
						m_viewQuatFinal = m_viewQuat = m_baseQuat = rotation;
					}
				}
			}

			if (m_timedemo && !(flags & ENTITY_XFORM_TIMEDEMO))
			{
				// Restore saved position.
				GetEntity()->SetPos(m_lastKnownPosition);
			}
			m_lastKnownPosition = GetEntity()->GetPos();
		}
		else if (event.event == ENTITY_EVENT_PREPHYSICSUPDATE)
		{
			if (m_pPlayerInput)
				m_pPlayerInput->PreUpdate();

			IEntityRenderProxy* pRenderProxy = (IEntityRenderProxy*)(GetEntity()->GetProxy(ENTITY_PROXY_RENDER));
			if ((pRenderProxy != NULL) && pRenderProxy->IsCharactersUpdatedBeforePhysics())
			{
				PrePhysicsUpdate();
			}
		}

	CActor::ProcessEvent(event);

	// needs to be after CActor::ProcessEvent()
	if (event.event == ENTITY_EVENT_RESET)
	{
		//don't do that! equip them like normal weapons
		/*if (g_pGame->GetIGameFramework()->IsServer() && IsClient() && GetISystem()->IsDemoMode()!=2)
		{
			m_pItemSystem->GiveItem(this, "OffHand", false, false, false);
			m_pItemSystem->GiveItem(this, "Fists", false, false, false);
		}*/
	}

	if (event.event == ENTITY_EVENT_PRE_SERIALIZE)
	{
		SEntityEvent newEvent(ENTITY_EVENT_RESET);
		ProcessEvent(newEvent);
	}
}

//////////////////////////////////////////////////////////////////////////
void CPlayer::SetViewRotation(const Quat& rotation)
{
	m_baseQuat = rotation;

	m_viewQuat = rotation;
	m_viewQuatFinal = rotation;
}

//////////////////////////////////////////////////////////////////////////
Quat CPlayer::GetViewRotation() const
{
	return m_viewQuatFinal;
}

//////////////////////////////////////////////////////////////////////////
void CPlayer::EnableTimeDemo(bool bTimeDemo)
{
	if (bTimeDemo)
	{
		m_ignoreRecoil = true;
		m_viewAnglesOffset.Set(0, 0, 0);
	}
	else
	{
		m_ignoreRecoil = false;
		m_viewAnglesOffset.Set(0, 0, 0);
	}
	m_timedemo = bTimeDemo;
}

//////////////////////////////////////////////////////////////////////////
void CPlayer::SetViewAngleOffset(const Vec3& offset)
{
	if (!m_ignoreRecoil)
		m_viewAnglesOffset = Ang3(offset);
}

//////////////////////////////////////////////////////////////////////////
void CPlayer::Draw(bool draw)
{
	if (!GetEntity())
		return;

	uint32 slotFlags = GetEntity()->GetSlotFlags(0);

	if (draw)
		slotFlags |= ENTITY_SLOT_RENDER;
	else
		slotFlags &= ~ENTITY_SLOT_RENDER;

	GetEntity()->SetSlotFlags(0, slotFlags);
}


//FIXME: this function will need some cleanup
//MR: thats true, check especially client/server
void CPlayer::UpdateFirstPersonEffects(float frameTime)
{

	//=========================alien interference effect============================
	bool doInterference = g_pGameCVars->hud_enableAlienInterference && !m_interferenceParams.empty();
	if (doInterference)
	{
		if (CScreenEffects* pSFX = GetScreenEffects())
		{
			//look whether there is an alien around
			float aiStrength = g_pGameCVars->hud_alienInterferenceStrength;
			float interferenceRatio = 0.f;
			CHUDRadar* pRad = SAFE_HUD_FUNC_RET(GetRadar());

			if (pRad && aiStrength > 0.0f)
			{
				const std::vector<EntityId>* pNearbyEntities = pRad->GetNearbyEntities();

				if (pNearbyEntities && !pNearbyEntities->empty())
				{
					Vec3 vPos = GetEntity()->GetWorldPos();
					CNanoSuit* pSuit = GetNanoSuit();

					std::vector<EntityId>::const_iterator it = pNearbyEntities->begin();
					std::vector<EntityId>::const_iterator itEnd = pNearbyEntities->end();

					while (it != itEnd)
					{
						IEntity* pTempEnt = gEnv->pEntitySystem->GetEntity(*it);
						IEntityClass* pClass = pTempEnt ? pTempEnt->GetClass() : 0;

						if (pClass)
						{
							TAlienInterferenceParams::const_iterator it = m_interferenceParams.find(pClass);
							if (it != m_interferenceParams.end())
							{
								float minDistSq = sqr(it->second.maxdist);
								float distSq = vPos.GetSquaredDistance(pTempEnt->GetWorldPos());

								if (distSq < minDistSq)
								{
									IActor* pActor = m_pGameFramework->GetIActorSystem()->GetActor(pTempEnt->GetId());
									if (pActor && pActor->GetHealth() > 0)
									{
										float ratio = 1.f - sqrt(distSq) / it->second.maxdist; // linear falloff

										if (ratio > interferenceRatio)
											interferenceRatio = ratio;
									}
								}
							}
						}
						++it;
					}
				}
			}

			if (interferenceRatio != 0.f)
			{
				float strength = interferenceRatio * aiStrength;
				gEnv->pSystem->GetI3DEngine()->SetPostEffectParam("AlienInterference_Amount", 0.75f * strength);
				SAFE_HUD_FUNC(StartInterference(20.0f * strength, 10.0f * strength, 100.0f, 0.f));

				if (!stl::find(m_clientPostEffects, EEffect_AlienInterference))
				{
					m_clientPostEffects.push_back(EEffect_AlienInterference);
					PlaySound(ESound_Fear);
				}
			}
			else
				doInterference = false;
		}
	}

	if (!doInterference && !m_clientPostEffects.empty() && GetScreenEffects())
	{
		// turn off
		std::vector<EClientPostEffect>::iterator it = m_clientPostEffects.begin();
		for (; it != m_clientPostEffects.end(); ++it)
		{
			if ((*it) == EEffect_AlienInterference)
			{
				float aiStrength = g_pGameCVars->hud_alienInterferenceStrength;
				gEnv->pSystem->GetI3DEngine()->SetPostEffectParam("AlienInterference_Amount", 0.0f);
				SAFE_HUD_FUNC(StartInterference(20.0f * aiStrength, 10.0f * aiStrength, 100.0f, 3.f));

				PlaySound(ESound_Fear, false);
				m_clientPostEffects.erase(it);
				break;
			}
		}
	}

	//===========================Stop firing weapon while sprinting/prone moving==============

	// CRYMP (CTAO) : Fix for StopFire RMI flooding caused by missing IsFiring()
	//				  This should possibly be moved somewhere else than OnUpdate..

	if (EntityId weaponId = GetCurrentItemId())
	{
		CWeapon* pWeapon = GetWeapon(weaponId);
		if (pWeapon && pWeapon->IsFiring() && !CanFire())
			pWeapon->StopFire();
	}

	//========================================================================================

	CFists* pFists = static_cast<CFists*>(GetItemByClass(CItem::sFistsClass));
	COffHand* pOffHand = static_cast<COffHand*>(GetItemByClass(CItem::sOffHandClass));

	//update freefall/parachute effects
	bool freefallChanged(m_stats.inFreefallLast != m_stats.inFreefall.Value());
	if (m_stats.inFreefall.Value() && pFists)
	{
		bool freeFall = false;
		char buff[32];
		buff[0] = 0;
		if (m_stats.inFreefall.Value() == 1)
			if (freefallChanged)
			{
				strcpy(buff, "freefall_start");
				if (pOffHand && pOffHand->IsHoldingEntity())
				{
					//Force drop
					pOffHand->OnAction(GetEntityId(), ActionId("use"), eAAM_OnPress, 0);
					pOffHand->OnAction(GetEntityId(), ActionId("use"), eAAM_OnRelease, 0);
				}
			}
			else
			{
				strcpy(buff, "freefall_idle");
				freeFall = true;
			}
		else if (m_stats.inFreefall.Value() == 2)
			if (freefallChanged)
			{
				if (m_pNanoSuit)
					m_pNanoSuit->PlaySound(ESound_FreeFall, 1, true); //stop sound
				strcpy(buff, "parachute_start");
			}
			else
				strcpy(buff, "parachute_idle");

		pFists->EnterFreeFall(true);
		if (freefallChanged && m_stats.inFreefall.Value() == 1)
		{
			if (m_pNanoSuit)
				m_pNanoSuit->PlaySound(ESound_FreeFall);
			CItem* currentItem = (CItem*)GetCurrentItem();
			if (!currentItem || pFists->GetEntityId() != currentItem->GetEntityId())
			{
				if (currentItem)
					GetInventory()->SetLastItem(currentItem->GetEntityId());
				// we have another item selected
				if (pFists->GetEntity()->GetCharacter(0))
					pFists->GetEntity()->GetCharacter(0)->GetISkeletonPose()->SetDefaultPose();

				// deselect it
				if (currentItem)
				{
					// CryMP: Parachute forcibly switches to fists immediately.
					// Do not leave the previous weapon blending/frozen in its FP deselect pose,
					// because animation state is preserved across FP/TP switches.
					currentItem->PlayAction(
						g_pItemStrings->deselect,
						CItem::eIPAF_FirstPerson,
						false,
						CItem::eIPAF_Default
					);

					if (ICharacterInstance* pChar = currentItem->GetEntity()->GetCharacter(CItem::eIGS_FirstPerson))
					{
						pChar->GetISkeletonAnim()->StopAnimationsAllLayers();
					}
				}
				// schedule to start swimming after deselection is finished
				pFists->EnableAnimations(false);
				SelectItem(pFists->GetEntityId(), true);
				pFists->EnableAnimations(true);
				//fists->SetBusy(true);
			}
			else
			{
				// we already have the fists up
				GetInventory()->SetLastItem(pFists->GetEntityId());

				//fists->SetBusy(true);
			}
		}

		const ItemString actionName(buff);

		//play animation
		pFists->SetDefaultIdleAnimation(CItem::eIGS_FirstPerson, actionName);
		pFists->PlayAction(actionName);
	}
	else if (freefallChanged && !m_stats.inFreefall.Value() && pFists)
	{
		//fists->SetBusy(false);

		if (m_pNanoSuit)
			m_pNanoSuit->PlaySound(ESound_FreeFall, 1, true); //stop sound

	  //reactivate last item
		if (!GetLinkedVehicle())
		{
			EntityId lastItemId = GetInventory()->GetLastItem();
			CItem* lastItem = (CItem*)gEnv->pGame->GetIGameFramework()->GetIItemSystem()->GetItem(lastItemId);
			pFists->PlayAction(g_pItemStrings->idle);
			pFists->SetDefaultIdleAnimation(CItem::eIGS_FirstPerson, g_pItemStrings->idle);
			pFists->ResetAnimation();
			pFists->GetScheduler()->Reset();
			pFists->EnterFreeFall(false);

			if (lastItemId && lastItem && lastItemId != pFists->GetEntityId() && !GetInventory()->GetCurrentItem() && !m_stats.isOnLadder.Value())
			{
				lastItem->ResetAnimation();
				COffHand* pOffHand = static_cast<COffHand*>(GetWeaponByClass(CItem::sOffHandClass));
				if (!pOffHand || (pOffHand->GetOffHandState() == eOHS_INIT_STATE))
					gEnv->pGame->GetIGameFramework()->GetIItemSystem()->SetActorItem(this, lastItemId);
			}
		}
	}

	m_stats.inFreefallLast = m_stats.inFreefall.Value();
	m_bUnderwater = (m_stats.headUnderWaterTimer > 0.0f);
}

void CPlayer::Update(SEntityUpdateContext& ctx, int updateSlot)
{
	FUNCTION_PROFILER(GetISystem(), PROFILE_GAME);

	IEntityRenderProxy* pRenderProxy = (IEntityRenderProxy*)(GetEntity()->GetProxy(ENTITY_PROXY_RENDER));
	if ((pRenderProxy == NULL) || !pRenderProxy->IsCharactersUpdatedBeforePhysics())
	{
		PrePhysicsUpdate();
	}

	IEntity* pEnt = GetEntity();
	if (pEnt->IsHidden() && !(GetEntity()->GetFlags() & ENTITY_FLAG_UPDATE_HIDDEN))
		return;

	const float frameTime = ctx.fFrameTime;

	if (gEnv->bClient)
	{
		if (IsClient()) //only local
		{
			UpdateScreenEffects(frameTime);
		}
		UpdateScreenFrost();
		UpdateDraw();
		UpdateModelChangeInVehicle();
		UpdateReachBend(frameTime);
	}

	if (gEnv->bServer && !IsClient() && IsPlayer())
	{
		if (INetChannel* pNetChannel = m_pGameFramework->GetNetChannel(GetChannelId()))
		{
			if (pNetChannel->GetContextViewState() >= eCVS_InGame)
			{
				if (pNetChannel->IsSufferingHighLatency(gEnv->pTimer->GetAsyncTime()))
					SufferingHighLatency(true);
				else
					SufferingHighLatency(false);
			}
		}
	}

	if (IPhysicalEntity* pPE = pEnt->GetPhysics())
	{
		if (pPE->GetType() == PE_LIVING)
			m_stats.isRagDoll = false;
		else if (pPE && m_stats.isRagDoll)
		{
			if (IsClient() && m_fDeathTime && m_bRagDollHead)
			{
				float timeSinceDeath = gEnv->pTimer->GetFrameStartTime().GetSeconds() - m_fDeathTime;
				pe_params_part params;
				int headBoneID = GetBoneID(BONE_HEAD);
				/*/if(timeSinceDeath > 3.0f && timeSinceDeath < 8.0f) //our physics system cannot handle this dynamic size change
				{
					float timeDelta = timeSinceDeath - 3.0f;
					if(headBoneID > -1)
					{
						params.partid  = headBoneID;
						if (pPE && pPE->GetParams(&params) != 0)
						{
							if(params.scale > 3.0f)
							{
								params.scale = 8.0f - timeDelta;
								pPE->SetParams(&params);
							}
						}
					}
				}
				else*/ if (timeSinceDeath > 10.0f)
				{
					m_fDeathTime = 0.0f;
					params.flagsAND = (geom_colltype_ray | geom_floats);
					params.scale = 1.0f; //disable head scaling
					pPE->SetParams(&params);
					m_bRagDollHead = false;
				}
			}
		}
	}

	if (m_stats.isStandingUp)
	{
		m_actions = 0;

		if (ICharacterInstance* pCharacter = pEnt->GetCharacter(0))
			if (ISkeletonPose* pSkeletonPose = pCharacter->GetISkeletonPose())
				if (pSkeletonPose->StandingUp() >= 3.0f || pSkeletonPose->StandingUp() < 0.0f)
				{
					m_stats.followCharacterHead = 0;
					m_stats.isStandingUp = false;

					//Don't do this (at least for AI)...
					if (IsPlayer() && GetHolsteredItem())
						HolsterItem(false);
				}
	}

	CActor::Update(ctx, updateSlot);

	bool client(IsClient() || IsFpSpectatorTarget()); //CryMP FP Spec

	EAutoDisablePhysicsMode adpm = eADPM_Never;
	if (m_stats.isRagDoll)
		adpm = eADPM_Never;
	else if (client || (gEnv->bMultiplayer && gEnv->bServer))
		adpm = eADPM_Never;
	else if (gEnv->bMultiplayer)
		adpm = eADPM_Never;  //CryMP: Ghost Bug Fix #1: never disable physics for players in multiplayer
	else if (IsPlayer())
		adpm = eADPM_WhenInvisibleAndFarAway;
	else
		adpm = eADPM_WhenAIDeactivated;

	GetGameObject()->SetAutoDisablePhysicsMode(adpm);

	if (GetHealth() <= 0)
	{
		// if the player gets killed while para shooting, remove it
		ChangeParachuteState(0);
	}

	if (!m_stats.isRagDoll && GetHealth() > 0 && !m_stats.isFrozen.Value())
	{
		if (m_pNanoSuit)
			m_pNanoSuit->Update(frameTime);

		//		UpdateAsLiveAndMobile(ctx); // Callback for inherited CPlayer classes

		UpdateStats(frameTime);

		if (client)
		{
			float healthThrHigh = g_pGameCVars->g_playerLowHealthThreshold2;
			float healthThrLow = g_pGameCVars->g_playerLowHealthThreshold;
			if (gEnv->bMultiplayer)
			{
				healthThrLow = g_pGameCVars->g_playerLowHealthThresholdMultiplayer;
				healthThrHigh = g_pGameCVars->g_playerLowHealthThreshold2Multiplayer;
			}
			static float lastHealth = 0;
			if (m_health < healthThrHigh && !g_pGameCVars->g_godMode)
			{
				if (m_health < healthThrLow)
				{
					if (!m_merciTimeStarted)
						m_merciTimeLastHit = gEnv->pTimer->GetFrameStartTime().GetSeconds();
					m_merciTimeStarted = true;
					lastHealth = m_health;
				}

				if (m_merciTimeStarted)
				{
					float health = lastHealth;
					if (m_merciHealthUpdated && m_health < healthThrLow)
						health = m_health;
					else if (frameTime < 1.0f)
						health = lastHealth + GetNanoSuit()->GetHealthRegenRate() * frameTime;
					lastHealth = health;

					m_merciHealthUpdated = false;

					if (health < healthThrLow)
						SetPainEffect(0.5f);
					else
					{
						float delta = healthThrHigh - healthThrLow;
						float percentage = (health - healthThrLow) / delta;
						SetPainEffect((1.0f - percentage) * 0.5f);
					}
				}
			}
			else
			{
				SetPainEffect(-1.0f);
				m_merciTimeStarted = false;
				m_merciTimeLastHit = 0.0f;
			}
		}
		/*
				{
					float weaponLevel = GetStanceInfo(GetStance())->weaponOffset.z - 0.4f;
					float eyeLevel = GetStanceInfo(GetStance())->viewOffset.z - 0.4f;
					bool weaponWellBelowWater = (weaponLevel + 0.05f) < -m_stats.waterLevel;
					bool weaponWellAboveWater = (weaponLevel - 0.05f) > -m_stats.waterLevel;
					bool hasWeaponEquipped = GetCurrentItemId() != 0;
					if (!hasWeaponEquipped && weaponWellAboveWater)
						HolsterItem(false);
					else if (hasWeaponEquipped && weaponWellBelowWater)
						HolsterItem(true);
				}
		/**/

		if (m_stats.bSprinting)
		{
			if (!m_sprintTimer)
				m_sprintTimer = gEnv->pTimer->GetFrameStartTime().GetSeconds();
			else if ((m_stats.inWaterTimer <= 0.0f) && m_stance == STANCE_STAND && !m_sounds[ESound_Run] && (gEnv->pTimer->GetFrameStartTime().GetSeconds() - m_sprintTimer > 3.0f))
				PlaySound(ESound_Run);
			else if (m_sounds[ESound_Run] && ((m_stats.headUnderWaterTimer > 0.0f) || m_stance == STANCE_PRONE || m_stance == STANCE_CROUCH))
			{
				PlaySound(ESound_Run, false);
				m_sprintTimer = 0.0f;
			}

			// Report super sprint to AI system.
			if (!m_bSpeedSprint)
			{
				if (m_pNanoSuit && m_pNanoSuit->GetMode() == NANOMODE_SPEED && m_pNanoSuit->GetSprintMultiplier(false) > 1.0f)
				{
					if (GetEntity() && GetEntity()->GetAI())
						GetEntity()->GetAI()->Event(AIEVENT_PLAYER_STUNT_SPRINT, 0);
					CALL_PLAYER_EVENT_LISTENERS(OnSpecialMove(this, IPlayerEventListener::eSM_SpeedSprint));
					m_bSpeedSprint = true;
				}
				else
					m_bSpeedSprint = false;
			}
		}
		else
		{
			if (m_sounds[ESound_Run])
			{
				PlaySound(ESound_Run, false);
				PlaySound(ESound_StopRun);
			}
			m_sprintTimer = 0.0f;
			m_bSpeedSprint = false;
		}

		if (client)
		{
			UpdateFirstPersonFists();
			UpdateFirstPersonEffects(frameTime);
		}

		//Vec3 camPos(pEnt->GetSlotWorldTM(0) * GetStanceViewOffset(GetStance()));
		//gEnv->pRenderer->GetIRenderAuxGeom()->DrawSphere(camPos, 0.05f, ColorB(0,255,0,255) );
	}

	if (gEnv->bClient)
	{
		UpdateParachute(frameTime);
	}

	// need to create this even when player is dead, otherwise spectators don't see tank turrets rotate etc until they spawn in.

	if (IsClient()) //CryMP - this should be called on client only
	{
		GetGameObject()->AttachDistanceChecker();
	}

	if (m_pPlayerInput)
	{
		m_pPlayerInput->Update();
	}
	else
	{
		// init input systems if required
		if (GetGameObject()->GetChannelId())
		{
			if (IsClient())
			{
				m_pPlayerInput = std::make_unique<CPlayerInput>(this);
			}
			else
			{
				m_pPlayerInput = std::make_unique<CNetPlayerInput>(this);
			}
		}
		else if (IsDemoPlayback())
		{
			m_pPlayerInput = std::make_unique<CNetPlayerInput>(this);
		}
		else if (gEnv->bMultiplayer && !IsPlayer() && g_pGameCVars->mp_ai >= 1)
		{
			if (!gEnv->bServer)
			{
				m_pPlayerInput = std::make_unique<CNetPlayerInput>(this);
			}
			else
			{
				UpdateServerAI(frameTime);

				SSerializedPlayerInput aiInput;
				BuildAISerializedInput(aiInput);
				const uint8 aiActions =
					(aiInput.sprint ? 1u : 0u) |
					(aiInput.leanl ? 2u : 0u) |
					(aiInput.leanr ? 4u : 0u);
				if (aiInput.stance != m_lastAIStance ||
					aiActions != m_lastAIActions ||
					(aiInput.deltaMovement - m_lastAIMove).len2() > 0.0004f ||
					aiInput.lookDirection.Dot(m_lastAILook) < 0.9998f)
				{
					m_lastAIStance = aiInput.stance;
					m_lastAIActions = aiActions;
					m_lastAIMove = aiInput.deltaMovement;
					m_lastAILook = aiInput.lookDirection;
					GetGameObject()->ChangedNetworkState(IPlayerInput::INPUT_ASPECT);
				}
			}
		}

		if (m_pPlayerInput)
			GetGameObject()->EnablePostUpdates(this);
	}

	if (IsClient())
	{
		if (!m_pInteractor)
			m_pInteractor = GetGameObject()->AcquireExtension("Interactor");
	}

	// small workaround for ded server: fake a view update
	if (gEnv->bMultiplayer && gEnv->bServer && !IsClient())
	{
		SViewParams viewParams;
		UpdateView(viewParams);
	}

	UpdateWeaponRaising();

	// if spectating, send health of the spectator target to our client when it changes
	if (gEnv->bServer && gEnv->bMultiplayer && g_pGame->GetGameRules() && m_stats.spectatorMode == CActor::eASM_Follow)
	{
		IActor* pActor = g_pGame->GetIGameFramework()->GetIActorSystem()->GetActor(m_stats.spectatorTarget);
		if (pActor)
		{
			int health = pActor->GetHealth();
			if (health != m_stats.spectatorHealth)
			{
				GetGameObject()->InvokeRMI(CActor::ClSetSpectatorHealth(), CActor::SetSpectatorHealthParams(health), eRMI_ToOwnClient | eRMI_NoLocalCalls);
				m_stats.spectatorHealth = health;
			}
		}

		// also, after the player we are spectating dies (or goes into spectator mode), wait 3s then switch to new target
		CPlayer* pTargetPlayer = CPlayer::FromIActor(pActor);
		if (pTargetPlayer)
		{
			float timeSinceDeath = gEnv->pTimer->GetFrameStartTime().GetSeconds() - pTargetPlayer->GetDeathTime();
			if (pTargetPlayer && (pTargetPlayer->GetHealth() <= 0 && timeSinceDeath > 3.0f) || pTargetPlayer->GetSpectatorMode() != eASM_None)
			{
				m_stats.spectatorTarget = 0; // else if no other players found, HUD will continue to display previous name...
				g_pGame->GetGameRules()->RequestNextSpectatorTarget(this, 1);
			}
		}
		else if (!pActor)
		{
			// they might have disconnected. At any rate, they don't exist, so pick another...
			m_stats.spectatorTarget = 0;	// else if no other players found, HUD will continue to display previous name...
			g_pGame->GetGameRules()->RequestNextSpectatorTarget(this, 1);
		}
	}

	if (gEnv->bClient)
	{
		UpdateSounds(ctx.fFrameTime);
	}
}

void CPlayer::UpdateSounds(float fFrameTime)
{
	if (IsClient() || GetSpectatorTargetType() != SpectatorTargetType::NONE)
	{
		bool bConcentration = false;
		if (STANCE_CROUCH == m_stance || STANCE_PRONE == m_stance || m_stats.inRest > 8.0f)
		{
			bConcentration = true;
		}
		if (RAD2DEG(gEnv->pRenderer->GetCamera().GetFov()) < 40.0f)
		{
			bConcentration = true;
		}
		// Don't set concentration sound mood while binoculars are used
		IItem* pCurrentItem = GetCurrentItem();
		if (pCurrentItem && !strcmp(pCurrentItem->GetEntity()->GetClass()->GetName(), "Binoculars"))
		{
			bConcentration = false;
		}
		if (bConcentration != m_bConcentration)
		{
			if (bConcentration)
			{
				// Start countdown
				m_fConcentrationTimer = 0.0f;
			}
			else
			{
				SAFE_SOUNDMOODS_FUNC(AddSoundMood(SOUNDMOOD_LEAVE_CONCENTRATION));
				m_fConcentrationTimer = -1.0f;
			}
			m_bConcentration = bConcentration;
		}
		if (m_bConcentration && m_fConcentrationTimer != -1.0f)
		{
			m_fConcentrationTimer += fFrameTime;
			if (m_fConcentrationTimer >= 2.0f)
			{
				SAFE_SOUNDMOODS_FUNC(AddSoundMood(SOUNDMOOD_ENTER_CONCENTRATION));
				m_fConcentrationTimer = -1.0f;
			}
		}
	}

	if (gEnv->bMultiplayer && gEnv->bServer && gEnv->bClient && !IsClient())
	{
		if (g_pGame->GetIGameFramework()->IsGameStarted())
		{
			// make sure we have a voice listener. Bit workaround but I can't find
			//	any better place to initialise this that is actually reliable with round resets.
			if (!m_pVoiceListener)
				CreateVoiceListener();
		}
	}
}

void CPlayer::UpdateParachute(float frameTime)
{
	//FIXME:check if the player has the parachute
	if (m_parachuteEnabled && (m_stats.inFreefall.Value() == 1) && (m_actions & ACTION_JUMP))
	{
		ChangeParachuteState(3);
		if (IsClient())
			GetGameObject()->InvokeRMI(CPlayer::SvRequestParachute(), CPlayer::NoParams(), eRMI_ToServer);
	}
	else if (m_stats.inFreefall.Value() == 2)
	{
		UpdateParachuteMorph(frameTime);
	}
	else if (m_stats.inFreefall.Value() == 3)
	{
		if (m_openingParachute)
		{
			m_openParachuteTimer -= frameTime;
		}
		if (m_openingParachute && m_openParachuteTimer < 0.0f)
		{
			ChangeParachuteState(2);
			m_openingParachute = false;
		}
	}
	else if (m_stats.inFreefall.Value() == -1)
	{
		ChangeParachuteState(0);
	}

	//remove the parachute, if one was loaded. additional sounds should go in here
	if (m_ParachuteOpen && m_stats.inFreefall.Value() <= 0)
	{
		//if (m_fParachuteMorph > 0.6f)
		//{
			// update parachute morph (closing)
			//UpdateParachuteMorph(frameTime);
		//}
		//else
		//{
			DeployParachute(false, true);
		//}
	}
}

void CPlayer::UpdateParachuteIK()
{
	if (!m_ParachuteOpen)
		return;

	ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
	IAttachmentManager* pIAttachmentManager = pCharacter ? pCharacter->GetIAttachmentManager() : nullptr;
	IAttachment* pIAttachment = pIAttachmentManager->GetInterfaceByName(m_parachuteAttachmentName.data());
	if (pIAttachment)
	{
		const Vec3 parachutePos = pIAttachment->GetAttWorldAbsolute().t;

		// Define offsets in the local space (relative to the parachute or spine)
		static Vec3 leftHandOffset = Vec3(-0.55f, 0.0f, 2.3f);
		static Vec3 rightHandOffset = Vec3(0.55f, 0.0f, 2.3f);

		Quat attachmentRotation = pIAttachment->GetAttWorldAbsolute().q;
		Vec3 rotatedLeftHandOffset = attachmentRotation * leftHandOffset;
		Vec3 rotatedRightHandOffset = attachmentRotation * rightHandOffset;

		Vec3 worldPos1 = parachutePos + rotatedLeftHandOffset;
		Vec3 worldPos2 = parachutePos + rotatedRightHandOffset;

		SetIKPos("leftArm", worldPos1, 1);
		SetIKPos("rightArm", worldPos2, 1);

		//static ColorF leftColor(1, 1, 1, 1);
		//static ColorF rightColor(0, 0.5f, 1, 1);
		//gEnv->pRenderer->GetIRenderAuxGeom()->DrawSphere(worldPos1, 0.1f, leftColor);
		//gEnv->pRenderer->GetIRenderAuxGeom()->DrawSphere(worldPos2, 0.1f, rightColor);
	}
}

void CPlayer::UpdateHeldObjectIK()
{
	const EntityId objectId = GetHeldObjectId();
	IEntity* pObject = objectId ? gEnv->pEntitySystem->GetEntity(objectId) : nullptr;
	if (!pObject)
		return;

	COffHand* pOffHand = static_cast<COffHand*>(GetWeaponByClass(CItem::sOffHandClass));
	if (!pOffHand)
		return;

	IPhysicalEntity* pent = pObject->GetPhysics();
	if (!pent)
		return;

	// Quick one-hand path
	pe_status_dynamics dyn;
	Vec3 objectPos;
	if (pent->GetStatus(&dyn))
		objectPos = dyn.centerOfMass;
	else
		objectPos = pObject->GetWorldPos();

	const bool twoHand = pOffHand->IsTwoHandMode();

	if (!twoHand)
	{
		if (IActor* pActor = m_pGameFramework->GetIActorSystem()->GetActor(objectId))
		{
			Vec3 neckPos;
			if (pOffHand->GetGrabbedActorNeckWorldPos(pObject, neckPos))
			{
				SetIKPos("leftArm", neckPos, 1.0f);
				return;
			}
		}
	}

	if (!m_handGripsValid)
		return;

	Matrix34 objW = pObject->GetWorldTM(); 
	Matrix34 attW = objW;              

	if (!IsRemote())
	{
		if (ICharacterInstance* ch = GetEntity()->GetCharacter(0))
		{
			if (IAttachmentManager* am = ch->GetIAttachmentManager())
			{
				if (IAttachment* a = am->GetInterfaceByName("held_object_attachment"))
				{
					const QuatT attMR = a->GetAttModelRelative(); 
					const Matrix34 ownerW = GetEntity()->GetWorldTM();
					attW = ownerW * Matrix34(attMR);
					objW = attW;
				}
			}
		}
	}

	Vec3 leftWorld = objW.TransformPoint(m_lefthandGrip);
	Vec3 rightWorld = objW.TransformPoint(m_righthandGrip);

	SetIKPos("leftArm", leftWorld, 1.0f);
	if (twoHand)
	{
		SetIKPos("rightArm", rightWorld, 1.0f);
	}
}

void CPlayer::UpdateParachuteMorph(float frameTime)
{
	const bool open = m_stats.inFreefall.Value() == 2;
	const float speed = (frameTime * 0.3f);
	// update parachute 
	if (open)
	{
		m_fParachuteMorph += speed;
		if (m_fParachuteMorph > 1.0f)
			m_fParachuteMorph = 1.0f;
	}
	else
	{
		m_fParachuteMorph -= speed;
	}
	if (m_ParachuteOpen)
	{
		ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
		IAttachmentManager* pIAttachmentManager = pCharacter ? pCharacter->GetIAttachmentManager() : nullptr;
		IAttachment* pIAttachment = pIAttachmentManager->GetInterfaceByName(m_parachuteAttachmentName.data());
		if (pIAttachment)
		{
			CCHRAttachment* pCharacterAttachment = static_cast<CCHRAttachment*>(pIAttachment->GetIAttachmentObject());
			if (pCharacterAttachment)
			{
				if (ICharacterInstance* pInstance = pCharacterAttachment->GetICharacterInstance())
				{
					pInstance->GetIMorphing()->SetLinearMorphSequence(m_fParachuteMorph);
				}
			}
		}
	}
}

void CPlayer::UpdateWeaponRaising()
{
	uint8 pose = (uint8)eWeaponRaisedPose_None;

	EntityId currentItem = GetCurrentItemId(true);
	CWeapon* pWeapon = GetWeapon(currentItem);
	if (pWeapon != NULL)
	{
		bool raised = false;
		if (pWeapon->IsDualWield())
		{
			CWeapon* pWeaponMaster = static_cast<CWeapon*>(pWeapon->GetDualWieldMaster());
			CWeapon* pWeaponSlave = static_cast<CWeapon*>(pWeapon->GetDualWieldSlave());

			if (pWeaponMaster == NULL)
				pWeaponMaster = pWeapon;

			if (pWeaponSlave && pWeaponSlave->IsWeaponRaised())
				pose |= (uint8)eWeaponRaisedPose_DualLft;

			if (pWeaponMaster && pWeaponMaster->IsWeaponRaised())
				pose |= (uint8)eWeaponRaisedPose_DualRgt;

			if (pose != eWeaponRaisedPose_None)
				raised = true;
		}
		else if (pWeapon->IsWeaponRaised())
		{
			raised = true;
		}

		if (raised)
		{
			pose |= pWeapon->GetRaisePose();
		}
	}

	if (m_pAnimatedCharacter)
		m_pAnimatedCharacter->SetWeaponRaisedPose((EWeaponRaisedPose)pose);
}

bool CPlayer::ShouldUsePhysicsMovement()
{

	//swimming use physics, for everyone
	if (m_stats.inWaterTimer > 0.01f)
		return true;

	if (m_stats.inAir > 0.01f && InZeroG())
		return true;

	//players
	if (IsPlayer())
	{
		//the client will be use physics always but when in thirdperson
		if (IsClient())
		{
			if (!IsThirdPerson()/* || m_stats.inAir>0.01f*/)
				return true;
			else
				return false;
		}

		//other clients will use physics always
		return true;
	}

	//in demo playback - use physics for recorded entities
	if (IsDemoPlayback())
		return true;

	//AIs in normal conditions are supposed to use LM
	return false;
}

void CPlayer::ProcessCharacterOffset(float frameTime)
{
	if (m_linkStats.CanMoveCharacter() && !m_stats.followCharacterHead.Value())
	{
		const bool Client = IsClient() || IsFpSpectatorTarget();

		IEntity* pEnt = GetEntity();

		if (Client && !IsThirdPerson() && !m_stats.isOnLadder.Value())
		{
			float lookDown(m_viewQuatFinal.GetColumn1() * m_baseQuat.GetColumn2());
			float offsetZ(m_modelOffset.z);
			m_modelOffset = GetStanceInfo(m_stance)->viewOffset;

			//*
						//to make sure the character doesn't sink in the ground
			if (m_stats.onGround > 0.0f)
				m_modelOffset.z = offsetZ;

			if (m_stats.inAir > 0.0f)
				m_modelOffset.z = -1;
			/**/

						//FIXME:this is unavoidable, the character offset must be adjusted for every stance/situation.
						//more elegant ways to do this (like check if the hip bone position is inside the view) apparently dont work, its easier to just tweak the offset manually.
			if (m_stats.inFreefall.Value())
			{
				m_modelOffset.y -= max(-lookDown, 0.0f) * 0.4f;
			}
			else if (ShouldSwim())
			{
				m_modelOffset.y -= max(-lookDown, 0.0f) * 0.8f;
			}
			else if (m_stance == STANCE_CROUCH)
			{
				m_modelOffset.y -= max(-lookDown, 0.0f) * 0.6f;
			}
			else if (m_stance == STANCE_PRONE)
			{
				m_modelOffset.y -= 0.1f + max(-lookDown, 0.0f) * 0.4f;
			}
			else if (m_stats.jumped)
			{
				CNanoSuit* pSuit = GetNanoSuit();
				if ((pSuit != NULL) && (pSuit->GetMode() == NANOMODE_STRENGTH))
					m_modelOffset.y -= max(-lookDown, 0.0f) * 0.85f;
				else
					m_modelOffset.y -= max(-lookDown, 0.0f) * 0.75f;
			}
			else
			{
				m_modelOffset.y -= max(-lookDown, 0.0f) * 0.6f;
			}
		}

		m_modelOffset.z = 0.0f;

		if (!ProcessProceduralLean(frameTime))
			GetAnimatedCharacter()->SetExtraAnimationOffset(QuatT(m_modelOffset, IDENTITY));
	}
}

bool CPlayer::ProcessProceduralLean(float frameTime)
{
	//CryMP: New Lean
	//if (!IsPlayer() || m_stats.isFrozen || m_stats.isRagDoll || m_linkStats.GetLinked())
	//	return;

	//apply procedural leaning, for the third person character.
	Ang3 headAnglesGoal(0, m_viewRoll * 3.0f, 0);
	Interpolate(m_headAngles, headAnglesGoal, 10.0f, frameTime, 30.0f);

	if (m_tpLeanOffset * m_tpLeanOffset > 0.001f || m_headAngles.y * m_headAngles.y > 0.001f)
	{
		const float amount = g_pGameCVars->cl_leanAmount;
		float max = m_stats.leanAmount > 0.0f ? amount : 0.0f;
		if (m_stats.leanAmount < 0.0f)
			max = -amount;

		max *= fabs(m_stats.leanAmount);

		//lean more to the left, as weapon usually is in right hand
		if (max < 0.0f)
			max *= 1.4f;

		float zOffset = 0.0f;

		if (GetStance() == EStance::STANCE_PRONE)
		{
			max *= 3.0f;
			zOffset = 0.08f;
		}

		Interpolate(m_tpLeanOffset, max, 10.0f, frameTime, 5.0f);
		Interpolate(m_tpProneOffset, zOffset, 5.0f, frameTime, 5.0f);

		Vec3 model = m_modelOffset;
		model.z += m_tpProneOffset;

		auto quat = QuatT(model, IDENTITY);
		Ang3 offset = Ang3(0.0f, m_tpLeanOffset, 0.0f);

		const auto rot = Quat::CreateRotationXYZ(offset);
		quat.q *= rot;

		GetAnimatedCharacter()->SetExtraAnimationOffset(quat);
		return true;

	}
	else if (m_tpProneOffset * m_tpProneOffset > 0.001f)
	{
		Vec3 model = m_modelOffset;
		Interpolate(m_tpProneOffset, 0.0f, 5.0f, frameTime, 5.0f);
		model.z += m_tpProneOffset;

		auto quat = QuatT(model, IDENTITY);

		GetAnimatedCharacter()->SetExtraAnimationOffset(quat);
		return true;
	}
	return false;
}

void CPlayer::PrePhysicsUpdate()
{
	if (!IsClient())
	{
		const bool mpServer = gEnv->bServer && gEnv->bMultiplayer;
		if (!mpServer && (GetPhysicsProfile() == eAP_Ragdoll || GetPhysicsProfile() == eAP_Spectator))
		{
			return; //CryMP skip updates for ragdolls and spectators
		}
	}

	FUNCTION_PROFILER(GetISystem(), PROFILE_GAME);

	// TODO: This whole function needs to be optimized.
	// TODO: Especially when characters are dead, alot of stuff here can be skipped.

	if (!m_pAnimatedCharacter)
		return;

	IEntity* pEnt = GetEntity();
	if (pEnt->IsHidden() && !(GetEntity()->GetFlags() & ENTITY_FLAG_UPDATE_HIDDEN))
		return;

	Debug();

	const bool TP = IsThirdPerson();

	if (m_pMovementController && !gEnv->bMultiplayer) //CryMP: Ghost Bug Fix #2, disable this in mp for now
	{
		if (g_pGame->GetCVars()->g_enableIdleCheck == 1)
		{
			IActorMovementController::SStats stats;
			if (m_pMovementController->GetStats(stats) && stats.idle == true)
			{
				if (GetGameObject()->IsProbablyVisible() == false && GetGameObject()->IsProbablyDistant())
				{
					CPlayerMovementController* pMC = static_cast<CPlayerMovementController*> (m_pMovementController);
					float frameTime = gEnv->pTimer->GetFrameTime();
					pMC->IdleUpdate(frameTime);
					return;
				}
			}
		}
	}

	const bool client = IsClient() || IsFpSpectatorTarget();
	float frameTime = gEnv->pTimer->GetFrameTime();

	//FIXME:
	// small workaround to make first person ignore animation speed, and everything else use it
	// will need to be reconsidered for multiplayer
	SAnimatedCharacterParams params = m_pAnimatedCharacter->GetParams();
	params.flags &= ~(eACF_AlwaysAnimation | eACF_PerAnimGraph | eACF_AlwaysPhysics | eACF_ConstrainDesiredSpeedToXY | eACF_NoLMErrorCorrection);

	if (ShouldUsePhysicsMovement())
	{
		params.flags |= eACF_AlwaysPhysics | eACF_ImmediateStance | eACF_NoLMErrorCorrection;

		if ((gEnv->bMultiplayer && !client) || TP)
		{
			params.physErrorInnerRadiusFactor = 0.05f;
			params.physErrorOuterRadiusFactor = 0.2f;
			params.physErrorMinOuterRadius = 0.2f;
			params.physErrorMaxOuterRadius = 0.5f;
			params.flags |= eACF_UseHumanBlending;
			params.flags &= ~(eACF_NoLMErrorCorrection | eACF_AlwaysPhysics);
			params.flags |= eACF_PerAnimGraph;
		}
	}
	else
		params.flags |= eACF_ImmediateStance | eACF_PerAnimGraph | eACF_UseHumanBlending | eACF_ConstrainDesiredSpeedToXY;

	const bool firstperson = (IsClient() || IsFpSpectatorTarget()) && !TP;
	if (firstperson)
	{
		params.flags &= ~(eACF_AlwaysAnimation | eACF_PerAnimGraph);
		params.flags |= eACF_AlwaysPhysics;
	}

	params.flags &= ~eACF_Frozen;
	if (IsFrozen())
		params.flags |= eACF_Frozen;

	m_pAnimatedCharacter->SetParams(params);

	bool fpMode = true;
	if (!IsPlayer())
		fpMode = false;

	m_pAnimatedCharacter->GetAnimationGraphState()->SetFirstPersonMode(fpMode);

	if (m_pMovementController)
	{
		SActorFrameMovementParams frameMovementParams;
		if (m_pMovementController->Update(frameTime, frameMovementParams))
		{
			/*
			#ifdef _DEBUG
						if(m_pMovementDebug)
							m_pMovementDebug->AddValue(frameMovementParams.desiredVelocity.len());
						if(m_pDeltaXDebug)
							m_pDeltaXDebug->AddValue(frameMovementParams.desiredVelocity.x);
						if(m_pDeltaYDebug)
							m_pDeltaYDebug->AddValue(frameMovementParams.desiredVelocity.y);
			#endif
			*/

			if (m_linkStats.CanRotate())
			{
				Quat baseQuatBackup(m_baseQuat);

				// process and apply movement requests
				CPlayerRotation playerRotation(*this, frameMovementParams, frameTime);
				playerRotation.Process();
				playerRotation.Commit(*this);

				if (m_forcedRotation)
				{
					//m_baseQuat = baseQuatBackup;
					m_forcedRotation = false;
				}
			}
			else
			{
				Quat baseQuatBackup(m_baseQuat);

				// process and apply movement requests
				frameMovementParams.deltaAngles.x = 0.0f;
				frameMovementParams.deltaAngles.y = 0.0f;
				frameMovementParams.deltaAngles.z = 0.0f;
				CPlayerRotation playerRotation(*this, frameMovementParams, frameTime);
				playerRotation.Process();
				playerRotation.Commit(*this);

				if (m_forcedRotation)
				{
					//m_baseQuat = baseQuatBackup;
					m_forcedRotation = false;
				}
			}

			if (m_linkStats.CanMove())
			{
				CPlayerMovement playerMovement(*this, frameMovementParams, frameTime);
				playerMovement.Process(*this);
				playerMovement.Commit(*this);

				if (m_stats.forceCrouchTime > 0.0f)
					m_stats.forceCrouchTime -= frameTime;

				if (/*m_stats.inAir &&*/ m_stats.inZeroG)
					SetStance(STANCE_ZEROG);
				else if (ShouldSwim())
					SetStance(STANCE_SWIM);
				else if (m_stats.bSprinting && m_stance != STANCE_PRONE && m_pNanoSuit && m_pNanoSuit->GetMode() == NANOMODE_SPEED && m_pNanoSuit->GetSuitEnergy() > 10.0f)
					SetStance(STANCE_STAND);
				else if (m_stats.grabbedHeavyEntity == 2) //Holding and NPC
					SetStance(STANCE_STAND);
				else if (m_stats.forceCrouchTime > 0.0f)
					SetStance(STANCE_CROUCH);
				else if (frameMovementParams.stance != STANCE_NULL)
				{
					//Check if it's possible to change to prone (most probably we come from crouch here)
					if (frameMovementParams.stance == STANCE_PRONE)
					{
						CItem* pItem = static_cast<CItem*>(GetCurrentItem());
						if (m_stats.grabbedHeavyEntity || (pItem && pItem->GetParams().prone_not_usable))
							SetStance(STANCE_CROUCH);
						else
							SetStance(frameMovementParams.stance);
					}
					else
						SetStance(frameMovementParams.stance);
				}
			}
			else
			{
				frameMovementParams.desiredVelocity = {};
				CPlayerMovement playerMovement(*this, frameMovementParams, frameTime);
				playerMovement.Process(*this);
				playerMovement.Commit(*this);
			}

			if (m_linkStats.CanDoIK() || (gEnv->bMultiplayer && GetLinkedVehicle()))
			{
				SetIK(frameMovementParams);
			}
		}
	}

	//offset the character so its hip is at entity's origin
	ICharacterInstance* pCharacter = pEnt ? pEnt->GetCharacter(0) : NULL;

	if (pCharacter)
	{
		ProcessCharacterOffset(frameTime);

		if (client || (IsPlayer() && gEnv->bServer))
			pCharacter->GetISkeletonPose()->SetForceSkeletonUpdate(4);

		if (client)
		{
			// clear the players look target every frame
			if (m_pMovementController)
			{
				CMovementRequest mr;
				mr.ClearLookTarget();
				m_pMovementController->RequestMovement(mr);
			}
		}
		else
		{
			//CryMP: Ghost Bug Fix 10.05.2022
			if (IsPlayer() && GetPhysicsProfile() == eAP_Alive)
			{
				if (IPhysicalEntity* pPhysics = GetEntity()->GetPhysics())
				{
					pCharacter->GetISkeletonPose()->SynchronizeWithPhysicalEntity(pPhysics);
				}
			}
		}
	}
	//

	if (m_pMovementController)
		m_pMovementController->PostUpdate(frameTime);
}

IActorMovementController* CPlayer::CreateMovementController()
{
	return new CPlayerMovementController(this);
}

void CPlayer::SetIK(const SActorFrameMovementParams& frameMovementParams)
{
	if (!m_pAnimatedCharacter)
		return;

	//if (!IsThirdPerson() && !IsFpSpectatorTarget()) //Needed for shadows in FP
	//	return;

	IAnimationGraphState* pGraph = m_pAnimatedCharacter ? m_pAnimatedCharacter->GetAnimationGraphState() : NULL;
	if (!pGraph)
		return;

	SMovementState curMovementState;
	m_pMovementController->GetMovementState(curMovementState);

	IEntity* pEntity = GetEntity();
	pGraph->SetInput(m_inputUsingLookIK, int(frameMovementParams.lookIK || frameMovementParams.aimIK));
	if (ICharacterInstance* pCharacter = pEntity->GetCharacter(0))
	{
		ISkeletonPose* pSkeletonPose = pCharacter->GetISkeletonPose();
		if (frameMovementParams.lookIK && !m_stats.isGrabbed && (!GetAnimatedCharacter() || GetAnimatedCharacter()->IsLookIkAllowed()))
		{
			if (IsClient())
			{
				float lookIKBlends[5];
				// Emphasize the head more for the player.
				lookIKBlends[0] = 0.04f;		// spine 1
				lookIKBlends[1] = 0.06f;		// spine 2
				lookIKBlends[2] = 0.08f;		// spine 3
				lookIKBlends[3] = 0.10f;		// neck
				lookIKBlends[4] = 0.85f;		// head   // 0.60f

				pSkeletonPose->SetLookIK(true, /*gf_PI*0.7f*/ DEG2RAD(120), frameMovementParams.lookTarget, 0);
			}
			else
			{
				if (GetLinkedVehicle())
				{
					IMovementController* pMC = GetMovementController();
					if (pMC)
					{
						// don't allow spine to move in vehicles else the hands won't be on the wheel
						float lookIKBlends[5];
						lookIKBlends[0] = 0.00f;		// spine 1
						lookIKBlends[1] = 0.00f;		// spine 2
						lookIKBlends[2] = 0.00f;		// spine 3
						lookIKBlends[3] = 0.00f;		// neck
						lookIKBlends[4] = 0.7f;		// head

						SMovementState info;
						pMC->GetMovementState(info);
						Vec3 target = info.eyePosition + 5.0f * m_vehicleViewDir;
						pSkeletonPose->SetLookIK(true, DEG2RAD(110), target, lookIKBlends);
					}
				}
				else
				{
					pSkeletonPose->SetLookIK(true, DEG2RAD(120), frameMovementParams.lookTarget, 0);
				}
			}
		}
		else
		{
			pSkeletonPose->SetLookIK(false, 0, frameMovementParams.lookTarget);
		}

		Vec3 aimTarget = frameMovementParams.aimTarget;
		bool aimEnabled = frameMovementParams.aimIK && (!GetAnimatedCharacter() || GetAnimatedCharacter()->IsLookIkAllowed());
		if (IsPlayer())
		{
			SMovementState info;
			m_pMovementController->GetMovementState(info);

			if (!GetAimTargetAdjusted(aimTarget))
			{
				//Fall back to default code otherwise
				aimTarget = info.eyePosition + info.aimDirection * 5.0f; // If this is too close the aiming will fade out.
			}

			aimEnabled = true;

			// TODO: This should probably be moved somewhere else and not done every frame.
			ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
			if (pCharacter)
				pCharacter->GetISkeletonPose()->SetAimIKFadeOut(0);
		}
		else
		{
			// Even for AI we need to guarantee a valid aim target position (only needed for LAW/Rockets though).
			// We should not set aimEnabled to true though, because that will force aiming for all weapons.
			// The AG templates will communicate an animation synched "force aim" flag to the animation playback.
			if (!aimEnabled)
			{
				if (frameMovementParams.lookIK)
				{
					// Use look target
					aimTarget = frameMovementParams.lookTarget;
				}
				else
				{
					// Synthesize target
					SMovementState info;
					m_pMovementController->GetMovementState(info);
					aimTarget = info.eyePosition + info.aimDirection * 5.0f; // If this is too close the aiming will fade out.
				}
			}
		}
		pSkeletonPose->SetAimIK(aimEnabled, aimTarget);

		pGraph->SetInput(m_inputAiming, aimEnabled ? 1 : 0);
	}
}

//CryMP: Weapon direction in 3rd person matching 1st person
bool CPlayer::GetAimTargetAdjusted(Vec3 & aimTarget)
{
	if (!g_pGameCVars->mp_usePostProcessAimDir)
		return false;

	if (!IsThirdPerson() || IsSprinting())
		return false;

	if (!GetGameObject()->IsProbablyVisible() || GetGameObject()->IsProbablyDistant())
		return false;

	SMovementState info;
	m_pMovementController->GetMovementState(info);
	const Vec3 p = info.fireDirection;

	CWeapon* pWeapon = GetCurrentWeapon(false);
	if (!pWeapon || pWeapon->IsWeaponRaised() || pWeapon->IsReloading())
		return false;

	Vec3 cameraPosition;
	if (IsClient())
		cameraPosition = GetViewMatrix().GetTranslation();
	else
		cameraPosition = info.eyePosition;

	const Vec3 startPos = info.weaponPosition;
	Vec3 HitPos = startPos;
	const Vec3 WPos = pWeapon->GetEntity()->GetWorldPos();
	float distance = 250.f;
	HitPos = startPos + info.fireDirection * distance;
	const Vec3 direction = (HitPos - WPos);
	const Vec3 cameraAimDirection = info.aimDirection.normalized() * distance;
	ray_hit hit;
	const uint32 flags = rwi_colltype_any | rwi_force_pierceable_noncoll | rwi_stop_at_pierceable;
	IPhysicalEntity* pSkipEnt = GetEntity()->GetPhysics();

	gEnv->pPhysicalWorld->RayWorldIntersection(startPos, direction, ent_all, flags, &hit, 1, &pSkipEnt, 1);

	if (hit.dist >= 1.0f) // Target is actually in front of the gun
	{
		aimTarget = hit.pt;
	}
	else
	{
		aimTarget = startPos + direction;
	}

	return true;
}

bool CPlayer::UpdateFpSpectatorView(SViewParams& viewParams)
{
	if (!IsFpSpectator())
	{
		return false;
	}

	const auto frameTime = viewParams.frameTime;

	CPlayer* pTarget = CPlayer::FromIActor(GetSpectatorTargetActor());
	if (pTarget && pTarget->IsFpSpectatorTarget())
	{
		CItem* pItem = static_cast<CItem*>(pTarget->GetCurrentItem(true));
		CWeapon* pWeapon = pItem ? static_cast<CWeapon*>(pItem->GetIWeapon()) : nullptr;

		const IVehicle* pVehicle = pTarget->GetLinkedVehicle();
		if (pVehicle)
		{
			Interpolate(pTarget->m_vehicleViewDirSmooth, pTarget->m_vehicleViewDir, 5.0f, frameTime);
		}
		else
		{
			float netAimFactor = g_pGameCVars->mp_netAimLerpFactor;
			if (netAimFactor > 1.0f && netAimFactor < 50.f)
			{
				bool skipSmooth = false;
				const bool CryMP_Enhanced = g_pGameCVars->mp_crymp;
				if (CryMP_Enhanced)
				{
					netAimFactor = g_pGameCVars->mp_netAimLerpFactorCrymp;

					if (pWeapon && (pWeapon->IsFiring() || pWeapon->IsZoomed()))
					{
						skipSmooth = true; //use raw data
					}
				}
				else if (pWeapon)
				{
					if (pWeapon->IsZoomed())
						netAimFactor = 4.0f; //special high smoothing when lower FoV (zooming)

					if (pWeapon->IsFiring())
						netAimFactor *= 1.5f; //increase responsivness a bit
				}

				if (skipSmooth)
				{
					pTarget->m_netAimDirSmooth = pTarget->m_netAimDir;
				}
				else
				{
					const auto speed = CLAMP(netAimFactor, 1.0f, 50.f);
					Interpolate(pTarget->m_netAimDirSmooth, pTarget->m_netAimDir, speed, frameTime);
				}
			}
			else
			{
				pTarget->m_netAimDirSmooth = pTarget->m_netAimDir;
			}
		}

		pTarget->m_PlayerView.Update(m_FirstPersonSpectatorParams);

		pTarget->m_stats.isHidden = false;

		m_viewBlending = false;	// only disable blending for one frame

		Vec3 shakeVec(m_FirstPersonSpectatorParams.currentShakeShift * 0.85f);
		pTarget->m_stats.FPWeaponPos = m_FirstPersonSpectatorParams.position + pTarget->m_stats.FPWeaponPosOffset + shakeVec;

		Quat wQuat(m_FirstPersonSpectatorParams.rotation * Quat::CreateRotationXYZ(pTarget->m_stats.FPWeaponAnglesOffset * gf_PI / 180.0f));
		wQuat *= Quat::CreateSlerp(m_FirstPersonSpectatorParams.currentShakeQuat, IDENTITY, 0.5f);
		wQuat.Normalize();

		pTarget->m_stats.FPWeaponAngles = Ang3(wQuat);
		pTarget->m_stats.FPSecWeaponPos = pTarget->m_stats.FPWeaponPos;
		pTarget->m_stats.FPSecWeaponAngles = pTarget->m_stats.FPWeaponAngles;

		viewParams = m_FirstPersonSpectatorParams;

		if (pWeapon)
		{
			pWeapon->UpdateFPView(frameTime);
			if (pWeapon->IsMounted())
			{
				pWeapon->FilterView(viewParams);
				pWeapon->PostFilterView(viewParams);

				viewParams.viewID = 0; //CryMP: This has to be 0 otherwise blank screen
			}
		}
		else if (pItem)
		{
			pItem->UpdateFPView(frameTime);
			pItem->FilterView(viewParams);
			pItem->PostFilterView(viewParams);
		}

		//Pickup HUD and animations
		COffHand* pOffhand = static_cast<COffHand*>(pTarget->GetItemByClass(CItem::sOffHandClass));
		if (pOffhand)
		{
			pOffhand->UpdateFPView(frameTime);
		}

		viewParams.frameTime = frameTime;

		return true;
	}

	return false;
}

void CPlayer::UpdateView(SViewParams& viewParams)
{
	//CryMP: This function is called only for the local client

	if (!m_pAnimatedCharacter)
		return;

	if (UpdateFpSpectatorView(viewParams))
		return;

	if (viewParams.groundOnly)
	{
		if (m_stats.inAir > 0.0f)
		{
			float factor = m_stats.inAir;
			Limit(factor, 0.0f, 0.2f);
			factor = 1.0f - factor / 0.2f;
			factor = factor * factor;

			viewParams.currentShakeQuat.SetSlerp(IDENTITY, viewParams.currentShakeQuat, factor);
			viewParams.currentShakeShift *= factor;
		}
	}

	m_PlayerView.Update(viewParams);

	if (!IsThirdPerson())
	{
		float animControlled = m_pAnimatedCharacter->FilterView(viewParams);

		if (animControlled >= 1.f)
		{
			m_baseQuat = m_viewQuat = m_viewQuatFinal = viewParams.rotation;
			m_lastAnimContPos = viewParams.position;
			m_lastAnimContRot = viewParams.rotation;
		}
		else if (animControlled > 0.f && m_lastAnimControlled > animControlled)
		{
			m_viewQuat = m_viewQuatFinal = m_lastAnimContRot;
			viewParams.position = m_lastAnimContPos;
			viewParams.rotation = m_lastAnimContRot;
		}

		m_lastAnimControlled = animControlled;

		if (CItem* pItem = GetItem(GetInventory()->GetCurrentItem()))
		{
			if (pItem->FilterView(viewParams))
				m_baseQuat = m_viewQuat = m_viewQuatFinal = viewParams.rotation;
		}
	}

	viewParams.blend = m_viewBlending;
	m_viewBlending = true;	// only disable blending for one frame

	//store the view matrix, without vertical component tough, since its going to be used by the VectorToLocal function.
	Vec3 forward(viewParams.rotation.GetColumn1());
	Vec3 up(m_baseQuat.GetColumn2());
	Vec3 right(-(up % forward));

	m_clientViewMatrix.SetFromVectors(right, up % right, up, viewParams.position);
	m_clientViewMatrix.OrthonormalizeFast();

	// finally, update the network system
	if (gEnv->bMultiplayer && IsClient())
		g_pGame->GetIGameFramework()->GetNetContext()->ChangedFov(GetEntityId(), viewParams.fov);
}

void CPlayer::PostUpdateView(SViewParams& viewParams)
{
	if (IsFpSpectator())
		return;

	Vec3 shakeVec(viewParams.currentShakeShift * 0.85f);
	m_stats.FPWeaponPos = viewParams.position + m_stats.FPWeaponPosOffset + shakeVec;

	Quat wQuat(viewParams.rotation * Quat::CreateRotationXYZ(m_stats.FPWeaponAnglesOffset * gf_PI / 180.0f));
	wQuat *= Quat::CreateSlerp(viewParams.currentShakeQuat, IDENTITY, 0.5f);
	wQuat.Normalize();

	m_stats.FPWeaponAngles = Ang3(wQuat);
	m_stats.FPSecWeaponPos = m_stats.FPWeaponPos;
	m_stats.FPSecWeaponAngles = m_stats.FPWeaponAngles;


	if (CItem* pItem = GetItem(GetInventory()->GetCurrentItem()))
		pItem->PostFilterView(viewParams);

	//Update grabbed NPC if needed
	COffHand* pOffHand = static_cast<COffHand*>(GetWeaponByClass(CItem::sOffHandClass));
	if (pOffHand && (pOffHand->GetOffHandState() & (eOHS_GRABBING_NPC | eOHS_HOLDING_NPC | eOHS_THROWING_NPC)))
		pOffHand->PostFilterView(viewParams);
}

void CPlayer::RegisterPlayerEventListener(IPlayerEventListener* pPlayerEventListener)
{
	stl::push_back_unique(m_playerEventListeners, pPlayerEventListener);
}

void CPlayer::UnregisterPlayerEventListener(IPlayerEventListener* pPlayerEventListener)
{
	stl::find_and_erase(m_playerEventListeners, pPlayerEventListener);
}

void CPlayer::ResetOpacity()
{
	//CryMP: reset opacity (just incase)
	IEntityRenderProxy* pRenderProxy = static_cast<IEntityRenderProxy*>(GetEntity()->GetProxy(ENTITY_PROXY_RENDER));
	if (pRenderProxy)
	{
		pRenderProxy->SetOpacity(1.0f);
	}
}

namespace
{
	void ReleaseAIVehicleControl(IVehicle* pVehicle, EntityId actorId)
	{
		if (!pVehicle)
			return;

		IVehicleMovement* pMove = pVehicle->GetMovement();
		if (!pMove)
			return;

		IActor* pDriver = pVehicle->GetDriver();
		if (pDriver && pDriver->GetEntityId() != actorId)
			return;

		CMovementRequest stopReq;
		stopReq.ClearMoveTarget();
		stopReq.ClearLookTarget();
		stopReq.ClearDesiredSpeed();
		stopReq.ClearForcedNavigation();
		pMove->RequestMovement(stopReq);
		pMove->ResetInput();
		pMove->StopEngine();
	}
}

IEntity* CPlayer::LinkToVehicle(EntityId vehicleId)
{
	IVehicle* pPrevVehicle = (vehicleId == 0 && gEnv->bServer && !IsPlayer()) ? GetLinkedVehicle() : nullptr;
	IEntity* pLinkedEntity = CActor::LinkToVehicle(vehicleId);

	if (!pLinkedEntity && pPrevVehicle)
	{
		m_aiDriving = false;
		m_aiDriveSpeed = 0.0f;
		m_aiDriveWantExit = false;
		ReleaseAIVehicleControl(pPrevVehicle, GetEntityId());
	}

	if (pLinkedEntity)
	{
		CHECKQNAN_VEC(m_modelOffset);
		m_modelOffset.Set(0, 0, 0);
		GetAnimatedCharacter()->SetExtraAnimationOffset(QuatT(m_modelOffset, IDENTITY));
		CHECKQNAN_VEC(m_modelOffset);

		//		ResetAnimations();

		IVehicle* pVehicle = gEnv->pGame->GetIGameFramework()->GetIVehicleSystem()->GetVehicle(vehicleId);

		if (IVehicleSeat* pSeat = pVehicle ? pVehicle->GetSeatForPassenger(GetEntity()->GetId()) : nullptr)
		{
			CALL_PLAYER_EVENT_LISTENERS(OnEnterVehicle(this, pVehicle->GetEntity()->GetClass()->GetName(), pSeat->GetSeatName(), m_stats.isThirdPerson));
		}

		// don't interpolate to vehicle camera (otherwise it intersects the vehicle)
		if (IsClient())
		{
			SupressViewBlending();

			ResetOpacity();

			if (CHUD* pHUD = g_pGame->GetHUD())
			{
				pHUD->GetCrosshair()->SetUsability(0); //CryMP: immediately hide the usability HUD when entering vehicle
			}
		}
	}
	else
	{
		if (IsClient())
		{
			CPlayerInput* pPlayerInput = static_cast<CPlayerInput*>(GetPlayerInput());
			bool shouldStayInTp = pPlayerInput ? pPlayerInput->ShouldKeepThirdPerson() : false;
			if (!g_pGameCVars->mp_thirdPerson)
			{
				shouldStayInTp = false;
			}
			EnableThirdPerson(shouldStayInTp);
		}

		CALL_PLAYER_EVENT_LISTENERS(OnExitVehicle(this));
		m_vehicleViewDir.Set(0, 1, 0);

		// don't interpolate back from vehicle camera (otherwise you see your own legs)
		if (IsClient())
			SupressViewBlending();

		m_PlayerView.OnExitVehicle();
	}

	return pLinkedEntity;
}

IEntity* CPlayer::LinkToEntity(EntityId entityId, bool bKeepTransformOnDetach)
{
#ifdef __PLAYER_KEEP_ROTATION_ON_ATTACH
	Quat rotation = GetEntity()->GetRotation();
#endif
	IEntity* pLinkedEntity = CActor::LinkToEntity(entityId, bKeepTransformOnDetach);

	if (pLinkedEntity)
	{
		CHECKQNAN_VEC(m_modelOffset);
		m_modelOffset.Set(0, 0, 0);
		GetAnimatedCharacter()->SetExtraAnimationOffset(QuatT(m_modelOffset, IDENTITY));
		CHECKQNAN_VEC(m_modelOffset);

#ifdef __PLAYER_KEEP_ROTATION_ON_ATTACH
		if (bKeepTransformOnDetach)
		{
			m_linkStats.viewQuatLinked = m_linkStats.baseQuatLinked = rotation;
			m_viewQuatFinal = m_viewQuat = m_baseQuat = rotation;
		}
		else
#endif
		{
			m_baseQuat.SetIdentity();
			m_viewQuat.SetIdentity();
			m_viewQuatFinal.SetIdentity();
		}
	}

	return pLinkedEntity;
}

void CPlayer::LinkToMountedWeapon(EntityId weaponId)
{
	m_stats.mountedWeaponID = weaponId;

	if (!m_pAnimatedCharacter)
		return;

	SAnimatedCharacterParams params = m_pAnimatedCharacter->GetParams();

	if (weaponId)
	{
		if (!IsClient())
			params.flags &= ~eACF_EnableMovementProcessing;
		params.flags |= eACF_NoLMErrorCorrection;
	}
	else
	{
		if (!IsClient())
			params.flags |= eACF_EnableMovementProcessing;
		params.flags &= ~eACF_NoLMErrorCorrection;
	}

	m_pAnimatedCharacter->SetParams(params);
}

void CPlayer::SufferingHighLatency(bool highLatency)
{
	if (highLatency && !m_sufferingHighLatency)
	{
		if (IsClient() && !gEnv->bServer)
			g_pGameActions->FilterNoConnectivity()->Enable(true);
	}
	else if (!highLatency && m_sufferingHighLatency)
	{
		if (IsClient() && !gEnv->bServer)
			g_pGameActions->FilterNoConnectivity()->Enable(false);

		// deal with vehicles here as well
	}

	// the following is done each frame on the server, and once on the client, when we're suffering high latency
	if (highLatency)
	{
		const EStance previousStance = GetStance();

		if (m_pPlayerInput)
			m_pPlayerInput->Reset();

		//CryMP: Restore stance after network lag
		SetStance(previousStance);

		if (IVehicle* pVehicle = GetLinkedVehicle())
		{
			if (IActor* pActor = pVehicle->GetDriver())
			{
				if (pActor->GetEntityId() == GetEntityId())
				{
					if (IVehicleMovement* pMovement = pVehicle->GetMovement())
						pMovement->ResetInput();
				}
			}
		}
	}

	m_sufferingHighLatency = highLatency;
}

void CPlayer::EnableFpSpectatorTarget(bool activate)
{
	if (IsClient())
		return;

	if (!activate)
	{
		m_PlayerView.StopVehicleViewUpdates();
	}

	CPlayer* pPlayer = (CPlayer*)gEnv->pGame->GetIGameFramework()->GetClientActor();
	if (pPlayer)
	{
		pPlayer->SetFpSpectator(activate);
	}

	SetSpectatorTargetType(activate ? SpectatorTargetType::FIRST_PERSON : SpectatorTargetType::THIRD_PERSON);

	EnableThirdPerson(!activate);

	m_netAimDirSmooth = m_netAimDir;

	CItem* pItem = static_cast<CItem*>(GetCurrentItem());
	if (pItem)
	{
		pItem->CheckViewChange();

		SAFE_HUD_FUNC(UpdateCrosshair());
	}

	COffHand* pOffHand = static_cast<COffHand*>(GetWeaponByClass(CItem::sOffHandClass));
	if (pOffHand)
	{
		pOffHand->UpdateFPView(0); //hopefully this will fix floating hands ...
	}

	CALL_PLAYER_EVENT_LISTENERS(OnToggleThirdPerson(this, m_stats.isThirdPerson));

	CWeapon* pWeapon = static_cast<CWeapon*>(pItem ? pItem->GetIWeapon() : nullptr);
	if (pWeapon)
	{
		IZoomMode* pZoomMode = pWeapon->GetActiveZoomMode();
		if (!pZoomMode)
			return;

		//CryLogAlways("%s $9FirstPerson Spectator on %s (%s)", activate ? "Enabling" : "Disabling", GetEntity()->GetName(), pWeapon->GetEntity()->GetName());

		if (activate)
		{
			const float zoomFov = GetActorParams()->zoomFoV;
			const int currentZoomStep = pWeapon->GetZoomStepFromFoV(zoomFov);

			if (currentZoomStep > 0)
			{
				pZoomMode->NetSetZoomStep(currentZoomStep);
			}
			else
			{
				pWeapon->ExitZoom();
			}
		}
		else
		{
			pWeapon->ExitZoom();
		}

		//Update Binoculars
		if (pWeapon->GetEntity()->GetClass() == CItem::sBinocularsClass)
		{
			CBinocular* pBinocular = static_cast<CBinocular*>(pWeapon);
			if (pBinocular && pBinocular->IsSelected())
			{
				pBinocular->ActivateBinocularView(activate);
			}
		}
	}

	if (!activate)
	{
		ResetFPView();
	}
}

void CPlayer::SetViewInVehicle(Quat viewRotation)
{
	m_vehicleViewDir = viewRotation * Vec3(0, 1, 0);
	GetGameObject()->ChangedNetworkState(IPlayerInput::INPUT_ASPECT);
}

void CPlayer::StanceChanged(EStance lastStance, EStance newStance)
{
	FUNCTION_PROFILER(GetISystem(), PROFILE_GAME);

	CHECKQNAN_VEC(m_modelOffset);
	if (IsPlayer())
	{
		float delta(GetStanceInfo(lastStance)->modelOffset.z - GetStanceInfo(newStance)->modelOffset.z);
		if (delta > 0.0f)
			m_modelOffset.z -= delta;
	}
	CHECKQNAN_VEC(m_modelOffset);

	IPhysicalEntity* pPhysEnt = GetEntity()->GetPhysics();

	//this is to keep track of the eyes height
	if (pPhysEnt)
	{
		pe_player_dimensions playerDim;
		if (pPhysEnt->GetParams(&playerDim) != 0)
			m_stats.heightPivot = playerDim.heightPivot;
	}

	if (GetEntity() && GetEntity()->GetAI())
	{
		IAIActor* pAIActor = CastToIAIActorSafe(GetEntity()->GetAI());
		if (pAIActor)
		{
			int iGroupID = pAIActor->GetParameters().m_nGroup;
			IAIObject* pLeader = gEnv->pAISystem->GetLeaderAIObject(iGroupID);
			if (pLeader == GetEntity()->GetAI()) // if the leader is changing stance
			{
				IAISignalExtraData* pData = gEnv->pAISystem->CreateSignalExtraData();
				pData->iValue = newStance;
				gEnv->pAISystem->SendSignal(SIGNALFILTER_LEADER, 1, "OnChangeStance", pLeader, pData);
			}
		}
	}

	CALL_PLAYER_EVENT_LISTENERS(OnStanceChanged(this, newStance));

	// lets stop upper-body animations (reloading, etc) when changing stance
	// to fix bug pointing weapon up when prone-reload, standUp while reloading
	if (IsThirdPerson())
	{
		ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
		ISkeletonAnim* pSkeletonAnim = (pCharacter != NULL) ? pCharacter->GetISkeletonAnim() : NULL;
		if (pSkeletonAnim)
			pSkeletonAnim->StopAnimationInLayer(1, .1f);
	}

	StanceSound(lastStance, newStance);
}

void CPlayer::StanceSound(EStance lastStance, EStance newStance)
{
	if (lastStance == STANCE_NULL)
		return;
	
	if (newStance == STANCE_CROUCH || newStance == STANCE_STEALTH)
	{
		PlaySound(ESound_CrouchOn);
	}
	else if (newStance == STANCE_PRONE)
	{
		PlaySound(ESound_ProneOn);
	}
	else
	{
		// standup
		if (lastStance == STANCE_PRONE)
		{
			PlaySound(ESound_ProneOff);
		}
		else
		{
			PlaySound(ESound_CrouchOff);
		}
	}
}

float CPlayer::CalculatePseudoSpeed(bool wantSprint) const
{
	CNanoSuit* pSuit = GetNanoSuit();
	bool inSpeedMode = ((pSuit != NULL) && (pSuit->GetMode() == NANOMODE_SPEED));
	bool hasEnergy = (pSuit == NULL) || (pSuit->GetSuitEnergy() > (0.2f * NANOSUIT_ENERGY)); // AI has no suit and can sprint endlessly.

	if (!wantSprint)
		return 1.0f;
	else if (!inSpeedMode || !hasEnergy)
		return 2.0f;
	else
		return 3.0f;
}

float CPlayer::GetStanceMaxSpeed(EStance stance) const
{
	return GetStanceInfo(stance)->maxSpeed * m_params.speedMultiplier * GetZoomSpeedMultiplier();
}

float CPlayer::GetStanceNormalSpeed(EStance stance) const
{
	return GetStanceInfo(stance)->normalSpeed * m_params.speedMultiplier * GetZoomSpeedMultiplier();
}

void CPlayer::SetParams(SmartScriptTable& rTable, bool resetFirst)
{
	//not sure about this
	if (resetFirst)
	{
		m_params = SPlayerParams();
	}

	CScriptSetGetChain params(rTable);

	params.GetValue("camoFading", m_camoFading);
	params.GetValue("camoState", m_camoState);

	if (ShouldUseMPParams())
	{
		params.GetValue("speedMultiplier", m_params.speedMultiplier);
		SmartScriptTable nanoTable;
		if (m_pNanoSuit && params.GetValue("nanoSuit", nanoTable))
		{
			m_pNanoSuit->SetParams(nanoTable, resetFirst);
		}
		int followHead = m_stats.followCharacterHead.Value();
		params.GetValue("followCharacterHead", followHead);
		m_stats.followCharacterHead = followHead;
		return;
	}

	CActor::SetParams(rTable, resetFirst);

	params.GetValue("sprintMultiplier", m_params.sprintMultiplier);
	params.GetValue("strafeMultiplier", m_params.strafeMultiplier);
	params.GetValue("backwardMultiplier", m_params.backwardMultiplier);
	params.GetValue("grabMultiplier", m_params.grabMultiplier);
	params.GetValue("afterburnerMultiplier", m_params.afterburnerMultiplier);

	params.GetValue("inertia", m_params.inertia);
	params.GetValue("inertiaAccel", m_params.inertiaAccel);

	params.GetValue("jumpHeight", m_params.jumpHeight);

	params.GetValue("slopeSlowdown", m_params.slopeSlowdown);

	params.GetValue("leanShift", m_params.leanShift);
	params.GetValue("leanAngle", m_params.leanAngle);

	params.GetValue("thrusterImpulse", m_params.thrusterImpulse);
	params.GetValue("thrusterStabilizeImpulse", m_params.thrusterStabilizeImpulse);

	params.GetValue("gravityBootsMultipler", m_params.gravityBootsMultipler);

	params.GetValue("weaponBobbingMultiplier", m_params.weaponBobbingMultiplier);
	params.GetValue("weaponInertiaMultiplier", m_params.weaponInertiaMultiplier);

	params.GetValue("viewPivot", m_params.viewPivot);
	params.GetValue("viewDistance", m_params.viewDistance);
	params.GetValue("viewHeightOffset", m_params.viewHeightOffset);

	params.GetValue("speedMultiplier", m_params.speedMultiplier);

	//view related
	params.GetValue("viewLimitDir", m_params.vLimitDir);
	params.GetValue("viewLimitYaw", m_params.vLimitRangeH);
	params.GetValue("viewLimitPitch", m_params.vLimitRangeV);

	params.GetValue("hudOffset", m_params.hudOffset);
	params.GetValue("hudAngleOffset", (Vec3&)m_params.hudAngleOffset);

	params.GetValue("viewFoVScale", m_params.viewFoVScale);
	params.GetValue("viewSensitivity", m_params.viewSensitivity);

	//TODO:move to SetStats()
	int followHead = m_stats.followCharacterHead.Value();
	params.GetValue("followCharacterHead", followHead);
	m_stats.followCharacterHead = followHead;

	//
	SmartScriptTable nanoTable;
	if (m_pNanoSuit && params.GetValue("nanoSuit", nanoTable))
	{
		m_pNanoSuit->SetParams(nanoTable, resetFirst);
	}
}

void CPlayer::SetParamsMP(bool resetFirst)
{
	//not sure about this
	if (resetFirst)
	{
		m_params = SPlayerParams();
	}

	{
		SStanceInfo sInfo;
		sInfo.heightCollider = 1.200000f;
		sInfo.heightPivot = 0.000000f;
		sInfo.leanLeftViewOffset = Vec3(-0.500000f, 0.100000f, 1.525000f);
		sInfo.leanRightViewOffset = Vec3(0.500000f, 0.100000f, 1.525000f);
		sInfo.leanLeftWeaponOffset = Vec3(-0.450000f, 0.000000f, 1.300000f);
		sInfo.leanRightWeaponOffset = Vec3(0.650000f, 0.000000f, 1.300000f);
		sInfo.maxSpeed = 4.500000f;
		sInfo.modelOffset = Vec3(0.000000f, 0.000000f, 0.000000f);
		strcpy(sInfo.name, "combat");
		sInfo.normalSpeed = 1.750000f;
		sInfo.size = Vec3(0.400000f, 0.400000f, 0.300000f);
		sInfo.useCapsule = true;
		sInfo.viewOffset = Vec3(0.000000f, 0.150000f, 1.625000f);
		sInfo.weaponOffset = Vec3(0.200000f, 0.000000f, 1.350000f);

		SetupStance(EStance::STANCE_STAND, &sInfo);
	}
	{
		SStanceInfo sInfo;
		sInfo.heightCollider = 0.900000f;
		sInfo.heightPivot = 0.000000f;
		sInfo.leanLeftViewOffset = Vec3(-0.550000f, 0.000000f, 0.950000f);
		sInfo.leanRightViewOffset = Vec3(0.550000f, 0.000000f, 0.950000f);
		sInfo.leanLeftWeaponOffset = Vec3(-0.500000f, 0.000000f, 0.650000f);
		sInfo.leanRightWeaponOffset = Vec3(0.500000f, 0.000000f, 0.650000f);
		sInfo.maxSpeed = 1.500000f;
		sInfo.modelOffset = Vec3(0.000000f, 0.000000f, 0.000000f);
		strcpy(sInfo.name, "crouch");
		sInfo.normalSpeed = 1.000000f;
		sInfo.size = Vec3(0.400000f, 0.400000f, 0.100000f);
		sInfo.useCapsule = true;
		sInfo.viewOffset = Vec3(0.000000f, 0.100000f, 1.000000f);
		sInfo.weaponOffset = Vec3(0.200000f, 0.000000f, 0.850000f);

		SetupStance(EStance::STANCE_CROUCH, &sInfo);
	}
	{
		SStanceInfo sInfo;
		sInfo.heightCollider = 0.400000f;
		sInfo.heightPivot = 0.000000f;
		sInfo.leanLeftViewOffset = Vec3(0.000000f, 0.000000f, 0.500000f);
		sInfo.leanRightViewOffset = Vec3(0.000000f, 0.000000f, 0.500000f);
		sInfo.leanLeftWeaponOffset = Vec3(0.000000f, 0.000000f, 0.000000f);
		sInfo.leanRightWeaponOffset = Vec3(0.000000f, 0.000000f, 0.000000f);
		sInfo.maxSpeed = 0.750000f;
		sInfo.modelOffset = Vec3(0.000000f, 0.000000f, 0.000000f);
		strcpy(sInfo.name, "prone");
		sInfo.normalSpeed = 0.375000f;
		sInfo.size = Vec3(0.350000f, 0.350000f, 0.001000f);
		sInfo.useCapsule = true;
		sInfo.viewOffset = Vec3(0.000000f, 0.000000f, 0.500000f);
		sInfo.weaponOffset = Vec3(0.000000f, 0.000000f, 0.000000f);

		SetupStance(EStance::STANCE_PRONE, &sInfo);
	}
	{
		SStanceInfo sInfo;
		sInfo.heightCollider = 1.000000f;
		sInfo.heightPivot = 0.000000f;
		sInfo.leanLeftViewOffset = Vec3(0.000000f, 0.100000f, 1.500000f);
		sInfo.leanRightViewOffset = Vec3(0.000000f, 0.100000f, 1.500000f);
		sInfo.leanLeftWeaponOffset = Vec3(0.300000f, 0.000000f, 0.000000f);
		sInfo.leanRightWeaponOffset = Vec3(0.300000f, 0.000000f, 0.000000f);
		sInfo.maxSpeed = 2.500000f;
		sInfo.modelOffset = Vec3(0.000000f, 0.000000f, 0.000000f);
		strcpy(sInfo.name, "swim");
		sInfo.normalSpeed = 1.000000f;
		sInfo.size = Vec3(0.400000f, 0.400000f, 0.350000f);
		sInfo.useCapsule = true;
		sInfo.viewOffset = Vec3(0.000000f, 0.100000f, 1.500000f);
		sInfo.weaponOffset = Vec3(0.300000f, 0.000000f, 0.000000f);

		SetupStance(EStance::STANCE_SWIM, &sInfo);
	}
	{
		SStanceInfo sInfo;
		sInfo.heightCollider = 0.000000f;
		sInfo.heightPivot = 0.000000f;
		sInfo.leanLeftViewOffset = Vec3(0.000000f, 0.000000f, 0.350000f);
		sInfo.leanRightViewOffset = Vec3(0.000000f, 0.000000f, 0.350000f);
		sInfo.leanLeftWeaponOffset = Vec3(0.300000f, 0.000000f, 0.000000f);
		sInfo.leanRightWeaponOffset = Vec3(0.300000f, 0.000000f, 0.000000f);
		sInfo.maxSpeed = 3.500000f;
		sInfo.modelOffset = Vec3(0.000000f, 0.000000f, 0.000000f);
		strcpy(sInfo.name, "zerog");
		sInfo.normalSpeed = 1.750000f;
		sInfo.size = Vec3(0.600000f, 0.600000f, 0.001000f);
		sInfo.useCapsule = true;
		sInfo.viewOffset = Vec3(0.000000f, 0.000000f, 0.350000f);
		sInfo.weaponOffset = Vec3(0.300000f, 0.000000f, 0.000000f);

		SetupStance(EStance::STANCE_ZEROG, &sInfo);
	}
	
	m_params.afterburnerMultiplier = 2.000000f;
	strcpy(m_params.animationAppendix, "nw");
	m_params.backwardMultiplier = 0.700000f;
	m_params.grabMultiplier = 0.500000f;
	m_params.gravityBootsMultipler = 0.800000f;
	m_params.hudAngleOffset = Ang3(0.000000f, 0.000000f, 0.000000f);
	m_params.hudOffset = Vec3(0.000000f, 0.000000f, 0.000000f);
	m_params.inertia = 10.000000f;
	m_params.inertiaAccel = 11.000000f;
	m_params.jumpHeight = 1.000000f;
	m_params.leanAngle = 15.000000f;
	m_params.leanShift = 0.350000f;
	m_params.maxGrabMass = 70.000000f;
	m_params.maxGrabVolume = 2.000000f;
	m_params.nanoSuitActive = true;
	m_params.slopeSlowdown = 3.000000f;
	m_params.speedMultiplier = 1.000000f;
	m_params.sprintMultiplier = 1.500000f;
	m_params.strafeMultiplier = 1.000000f;
	m_params.thrusterImpulse = 14.000000f;
	m_params.thrusterStabilizeImpulse = 0.010000f;
	m_params.timeImpulseRecover = 0.000000f;
	m_params.viewDistance = 0.000000f;
	m_params.viewFoVScale = 1.000000f;
	m_params.viewHeightOffset = 0.000000f;
	m_params.viewPivot = Vec3(0.000000f, 0.000000f, 0.000000f);
	m_params.viewSensitivity = 1.000000f;
	m_params.vLimitDir = Vec3(0.000000f, 0.000000f, 0.000000f);
	m_params.vLimitRangeH = 0.000000f;
	m_params.vLimitRangeV = 0.000000f;
	m_params.vLimitRangeVDown = 0.000000f;
	m_params.vLimitRangeVUp = 0.000000f;
	m_params.weaponBobbingMultiplier = 1.000000f;
	m_params.weaponInertiaMultiplier = 1.000000f;
	m_params.zoomFoV = 1.000000f;

	//TODO:move to SetStats()
	int followHead = m_stats.followCharacterHead.Value();
	//params.GetValue("followCharacterHead", followHead);
	m_stats.followCharacterHead = followHead;
}

//fill the status table for the scripts
bool CPlayer::GetParams(SmartScriptTable& rTable)
{
	CScriptSetGetChain params(rTable);

	params.SetValue("sprintMultiplier", m_params.sprintMultiplier);
	params.SetValue("strafeMultiplier", m_params.strafeMultiplier);
	params.SetValue("backwardMultiplier", m_params.backwardMultiplier);
	params.SetValue("grabMultiplier", m_params.grabMultiplier);

	params.SetValue("jumpHeight", m_params.jumpHeight);
	params.SetValue("leanShift", m_params.leanShift);
	params.SetValue("leanAngle", m_params.leanAngle);
	params.SetValue("thrusterImpulse", m_params.thrusterImpulse);
	params.SetValue("thrusterStabilizeImpulse", m_params.thrusterStabilizeImpulse);
	params.SetValue("gravityBootsMultiplier", m_params.gravityBootsMultipler);


	params.SetValue("weaponInertiaMultiplier", m_params.weaponInertiaMultiplier);
	params.SetValue("weaponBobbingMultiplier", m_params.weaponBobbingMultiplier);

	params.SetValue("speedMultiplier", m_params.speedMultiplier);

	REUSE_VECTOR(rTable, "viewPivot", m_params.viewPivot);

	params.SetValue("viewDistance", m_params.viewDistance);
	params.SetValue("viewHeightOffset", m_params.viewHeightOffset);

	REUSE_VECTOR(rTable, "hudOffset", m_params.hudOffset);
	REUSE_VECTOR(rTable, "hudAngleOffset", m_params.hudAngleOffset);

	//view related
	REUSE_VECTOR(rTable, "viewLimitDir", m_params.vLimitDir);
	params.SetValue("viewLimitYaw", m_params.vLimitRangeH);
	params.SetValue("viewLimitPitch", m_params.vLimitRangeV);

	params.SetValue("viewFoVScale", m_params.viewFoVScale);
	params.SetValue("viewSensitivity", m_params.viewSensitivity);

	return true;
}
void CPlayer::SetStats(SmartScriptTable& rTable)
{
	CActor::SetStats(rTable);

	rTable->GetValue("inFiring", m_stats.inFiring);
}

//fill the status table for the scripts
void CPlayer::UpdateScriptStats(SmartScriptTable& rTable)
{
	FUNCTION_PROFILER(gEnv->pSystem, PROFILE_GAME);

	CActor::UpdateScriptStats(rTable);

	CScriptSetGetChain stats(rTable);

	m_stats.isFrozen.SetDirtyValue(stats, "isFrozen");
	//stats.SetValue("isWalkingOnWater",m_stats.isWalkingOnWater);

	//stats.SetValue("shakeAmount",m_stats.shakeAmount);
	m_stats.followCharacterHead.SetDirtyValue(stats, "followCharacterHead");
	m_stats.firstPersonBody.SetDirtyValue(stats, "firstPersonBody");
	m_stats.isOnLadder.SetDirtyValue(stats, "isOnLadder");

	stats.SetValue("gravityBoots", GravityBootsOn());
	m_stats.inFreefall.SetDirtyValue(stats, "inFreeFall");

	//nanosuit stats
	//FIXME:create a CNanoSuit::GetStats instead?
	//stats.SetValue("nanoSuitHeal", (m_pNanoSuit)?m_pNanoSuit->GetHealthRegenRate():0);
	stats.SetValue("nanoSuitArmor", (m_pNanoSuit) ? m_pNanoSuit->GetSlotValue(NANOSLOT_ARMOR) : 0);
	stats.SetValue("nanoSuitStrength", (m_pNanoSuit) ? m_pNanoSuit->GetSlotValue(NANOSLOT_STRENGTH) : 0);
	//stats.SetValue("cloakState",(m_pNanoSuit)?m_pNanoSuit->GetCloak()->GetState():0);
	//stats.SetValue("visualDamp",(m_pNanoSuit)?m_pNanoSuit->GetCloak()->GetVisualDamp():0);
	stats.SetValue("soundDamp", (m_pNanoSuit) ? m_pNanoSuit->GetCloak()->GetSoundDamp() : 0);
	//stats.SetValue("heatDamp",(m_pNanoSuit)?m_pNanoSuit->GetCloak()->GetHeatDamp():0);
}

//------------------------------------------------------------------------
bool CPlayer::ShouldSwim()
{
	if (m_stats.relativeBottomDepth < 1.3f)
		return false;

	if ((m_stats.relativeBottomDepth < 2.0f) && (m_stats.inWaterTimer > -1.0f) && (m_stats.inWaterTimer < -0.0f))
		return false;

	if (m_stats.relativeWaterLevel > 3.0f)
		return false;

	if ((m_stats.relativeWaterLevel > 0.1f) && (m_stats.inWaterTimer < -2.0f))
		return false;

	if ((m_stats.velocity.z < -1.0f) && (m_stats.relativeWaterLevel > 0.0f) && (m_stats.inWaterTimer < -2.0f))
		return false;

	if (GetLinkedVehicle() != NULL)
		return false;

	if (m_stats.isOnLadder.Value())
		return false;

	return true;
}

//------------------------------------------------------------------------
void CPlayer::UpdateSwimStats(float frameTime)
{
	bool isClient(IsClient());

	Vec3 localReferencePos;
	int spineID = GetBoneID(BONE_SPINE3);
	if (spineID > -1)
	{
		ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
		ISkeletonPose* pSkeletonPose = (pCharacter != NULL) ? pCharacter->GetISkeletonPose() : NULL;
		if (pSkeletonPose != NULL)
		{
			localReferencePos = pSkeletonPose->GetAbsJointByID(spineID).t;
			localReferencePos.x = 0.0f;
			localReferencePos.y = 0.0f;
			if (!localReferencePos.IsValid())
				localReferencePos = {};
			if (localReferencePos.GetLengthSquared() > (2.0f * 2.0f))
				localReferencePos = {};
		}
	}

	Vec3 referencePos = GetEntity()->GetWorldPos() + GetEntity()->GetWorldRotation() * localReferencePos;
	float worldWaterLevel = gEnv->p3DEngine->GetWaterLevel(&referencePos);
	float worldBottomLevel = gEnv->p3DEngine->GetBottomLevel(referencePos, 10.0f);
	m_stats.worldWaterLevelDelta = CLAMP(worldWaterLevel - m_stats.worldWaterLevel, -0.5f, +0.5f); // In case worldWaterLevel is reset or fucked up, preventing huge deltas.
	m_stats.worldWaterLevel = worldWaterLevel;
	float playerWaterLevel = -WATER_LEVEL_UNKNOWN;
	float bottomDepth = 0;
	Vec3 surfacePos(referencePos.x, referencePos.y, m_stats.worldWaterLevel);
	Vec3 bottomPos(referencePos.x, referencePos.y, worldBottomLevel);

	/*
		Vec3 bottomPos(referencePos.x, referencePos.y, gEnv->p3DEngine->GetTerrainElevation(referencePos.x, referencePos.y));

		if (bottomPos.z > referencePos.z)
			bottomPos.z = referencePos.z - 100.0f;

		ray_hit hit;
		int rayFlags = geom_colltype_player<<rwi_colltype_bit | rwi_stop_at_pierceable;
		if (gEnv->pPhysicalWorld->RayWorldIntersection(referencePos + Vec3(0,0,0.2f),
																										bottomPos - referencePos - Vec3(0,0,0.4f),
																										ent_terrain|ent_static|ent_sleeping_rigid|ent_rigid,
																										rayFlags, &hit, 1))
		{
			bottomPos = hit.pt;
		}
	*/

	playerWaterLevel = referencePos.z - surfacePos.z;
	bottomDepth = surfacePos.z - bottomPos.z;

	m_stats.relativeWaterLevel = CLAMP(playerWaterLevel, -5, 5);
	m_stats.relativeBottomDepth = bottomDepth;

	Vec3 localHeadPos = GetLocalEyePos() + Vec3(0, 0, 0.2f);
	if (m_stance == STANCE_PRONE)
		localHeadPos = Vec3(0, 0, 0.4f);

	Vec3 worldHeadPos = GetEntity()->GetWorldPos() + localHeadPos;
	float headWaterLevel = worldHeadPos.z - surfacePos.z;

	// when inside a vehicle (like a boat or amphibious APC) we always assume to be 'above water'
	//	 so long as the vehicle allows it.
	if (IVehicle* pVehicle = GetLinkedVehicle())
	{
		const SVehicleStatus& status = pVehicle->GetStatus();
		const SVehicleDamageParams& damageParams = pVehicle->GetDamageParams();

		if (status.submergedRatio < damageParams.submergedRatioMax)
			headWaterLevel = 0.3f;
	}

	if (headWaterLevel < 0.0f)
	{
		if (m_stats.headUnderWaterTimer < 0.0f)
		{
			PlaySound(ESound_DiveIn);
			m_stats.headUnderWaterTimer = 0.0f;
		}
		else
		{
			m_stats.headUnderWaterTimer += frameTime;
		}
	}
	else
	{
		if (m_stats.headUnderWaterTimer > 0.0f)
		{
			PlaySound(ESound_DiveOut);
			m_stats.headUnderWaterTimer = 0.0f;
		}
		else
		{
			m_stats.headUnderWaterTimer -= frameTime;
		}
	}

	UpdateUWBreathing(frameTime, referencePos /*worldHeadPos*/);

	// Update inWater timer (positive is in water, negative is out of water).
	if (ShouldSwim())
	{
		//by design : AI cannot swim and drowns no matter what
		if ((GetHealth() > 0) && !isClient && !gEnv->bMultiplayer)
		{
			// apply damage same way as all the other kinds
			HitInfo hitInfo;
			hitInfo.damage = max(1.0f, 30.0f * frameTime);
			hitInfo.targetId = GetEntity()->GetId();
			g_pGame->GetGameRules()->ServerHit(hitInfo);
			//			SetHealth(GetHealth() - max(1.0f, 30.0f * frameTime));
			CreateScriptEvent("splash", 0);
		}

		if (m_stats.inWaterTimer < 0.0f)
		{
			m_stats.inWaterTimer = 0.0f;
			if (m_stats.inAir > 0.0f)
				CreateScriptEvent("jump_splash", m_stats.worldWaterLevel - GetEntity()->GetWorldPos().z, "NoSound");
		}
		else
		{
			m_stats.inWaterTimer += frameTime;

			if (m_stats.inWaterTimer > 1000.0f)
				m_stats.inWaterTimer = 1000.0f;
		}
	}
	else
	{
		if (m_stats.inWaterTimer > 0.0f)
		{
			m_stats.inWaterTimer = 0.0f;
		}
		else
		{
			m_stats.inWaterTimer -= frameTime;

			if (m_stats.inWaterTimer < -1000.0f)
				m_stats.inWaterTimer = -1000.0f;
		}
	}

	// This is currently not used anywhere (David: and I don't see what this would be used for. Our hero is not Jesus).
	m_stats.isWalkingOnWater = false;

	// Set underwater level for sound listener.
	if (gEnv->pSoundSystem && isClient)
	{
		CCamera& camera = gEnv->pSystem->GetViewCamera();
		float cameraWaterLevel = (camera.GetPosition().z - surfacePos.z);

		IListener* pListener = gEnv->pSoundSystem->GetListener(LISTENERID_STANDARD);
		pListener->SetUnderwater(cameraWaterLevel); // TODO: Make sure listener interface expects zero at surface and negative under water.

		PlaySound(ESound_Underwater, (cameraWaterLevel < 0.0f));
	}

	// DEBUG RENDERING
	bool debugSwimming = (g_pGameCVars->cl_debugSwimming != 0);
	if (debugSwimming && (playerWaterLevel > -10.0f) && (playerWaterLevel < 10.0f))
	{
		Vec3 vRight(m_baseQuat.GetColumn0());

		static ColorF referenceColor(1, 1, 1, 1);
		static ColorF surfaceColor1(0, 0.5f, 1, 1);
		static ColorF surfaceColor0(0, 0, 0.5f, 0);
		static ColorF bottomColor(0, 0.5f, 0, 1);

		gEnv->pRenderer->GetIRenderAuxGeom()->DrawSphere(referencePos, 0.1f, referenceColor);

		gEnv->pRenderer->GetIRenderAuxGeom()->DrawLine(referencePos, surfaceColor1, surfacePos, surfaceColor1, 2.0f);
		gEnv->pRenderer->GetIRenderAuxGeom()->DrawSphere(surfacePos, 0.2f, surfaceColor1);
		gEnv->pRenderer->DrawLabel(referencePos + vRight * 0.5f, 1.5f, "WaterLevel %3.2f (HWL %3.2f) (SurfaceZ %3.2f)", playerWaterLevel, headWaterLevel, surfacePos.z);
		gEnv->pRenderer->DrawLabel(referencePos + vRight * 0.5f - Vec3(0, 0, -0.2f), 1.5f, "InWaterTimer %3.2f", m_stats.inWaterTimer);

		static int lines = 16;
		static float radius0 = 0.5f;
		static float radius1 = 1.0f;
		static float radius2 = 2.0f;
		for (int i = 0; i < lines; ++i)
		{
			float radians = ((float)i / (float)lines) * gf_PI2;
			Vec3 offset0(radius0 * cry_cosf(radians), radius0 * cry_sinf(radians), 0);
			Vec3 offset1(radius1 * cry_cosf(radians), radius1 * cry_sinf(radians), 0);
			Vec3 offset2(radius2 * cry_cosf(radians), radius2 * cry_sinf(radians), 0);
			gEnv->pRenderer->GetIRenderAuxGeom()->DrawLine(surfacePos + offset0, surfaceColor0, surfacePos + offset1, surfaceColor1, 2.0f);
			gEnv->pRenderer->GetIRenderAuxGeom()->DrawLine(surfacePos + offset1, surfaceColor1, surfacePos + offset2, surfaceColor0, 2.0f);
		}

		if (bottomDepth > 0.0f)
		{
			gEnv->pRenderer->GetIRenderAuxGeom()->DrawLine(referencePos, bottomColor, bottomPos, bottomColor, 2.0f);
			gEnv->pRenderer->GetIRenderAuxGeom()->DrawSphere(bottomPos, 0.2f, bottomColor);
			gEnv->pRenderer->DrawLabel(bottomPos + Vec3(0, 0, 0.5f) - vRight * 0.5f, 1.5f, "BottomDepth %3.3f", bottomDepth);
		}
	}
}

//------------------------------------------------------------------------
void CPlayer::UpdateUWBreathing(float frameTime, Vec3 worldBreathPos)
{
	if (!IsPlayer())
		return;

	bool debugSwimming = (g_pGameCVars->cl_debugSwimming != 0);

	bool breath = (m_stats.headUnderWaterTimer > 0.0f);

	static float drowningStartDelay = 60.0f;
	if ((m_stats.headUnderWaterTimer > drowningStartDelay) && (GetHealth() > 0))	// player drowning
	{
		static float energyDrainDuration = 30.0f;
		float energyDrainRate = NANOSUIT_ENERGY / energyDrainDuration;
		float energy = m_pNanoSuit->GetSuitEnergy();
		energy -= (m_pNanoSuit->GetEnergyRechargeRate() + energyDrainRate) * frameTime;
		if (gEnv->bServer)
			m_pNanoSuit->SetSuitEnergy(energy);

		if (energy <= 0)
		{
			breath = false;

			static float drownEffectDelay = 1.0f;
			m_drownEffectDelay -= frameTime;
			if (m_drownEffectDelay < 0.0f)
			{
				static float healthDrainDuration = 10.0f;
				float healthDrainRate = (float)GetMaxHealth() / healthDrainDuration;
				float damage = (int)(healthDrainRate * drownEffectDelay);
				damage += m_pNanoSuit->GetHealthRegenRate() * drownEffectDelay;
				if (gEnv->bServer)
				{
					HitInfo hitInfo(GetEntityId(), GetEntityId(), GetEntityId(), -1, 0, 0, -1, 0, {}, {}, {});
					hitInfo.SetDamage(damage);

					if (CGameRules* pGameRules = g_pGame->GetGameRules())
						pGameRules->ServerHit(hitInfo);
				}

				m_drownEffectDelay = drownEffectDelay; // delay until effect is retriggered (sound and screen flashing).

				PlaySound(ESound_Drowning, true);

				if (IsClient())
				{
					IMaterialEffects* pMaterialEffects = gEnv->pGame->GetIGameFramework()->GetIMaterialEffects();
					SMFXRunTimeEffectParams params;
					params.pos = GetEntity()->GetWorldPos();
					params.soundSemantic = eSoundSemantic_HUD;
					TMFXEffectId id = pMaterialEffects->GetEffectIdByName("player_fx", "player_damage_armormode");
					pMaterialEffects->ExecuteEffect(id, params);
				}
			}
		}
	}
	else
	{
		m_drownEffectDelay = 0.0f;
	}

	if (breath && (m_stats.headUnderWaterTimer > 0.0f))
	{
		static float breathInDuration = 2.0f;
		static float breathOutDuration = 2.0f;
		if (m_underwaterBubblesDelay >= breathInDuration)
		{
			PlaySound(ESound_UnderwaterBreathing, false); // This sound is fake-looping to keep a handle. Need to release the handle here before we start a new one.
			PlaySound(ESound_UnderwaterBreathing, true); // Start new 'one-shot' instance.
			m_underwaterBubblesDelay = -0.01f;
		}
		else if (m_underwaterBubblesDelay <= -breathOutDuration)
		{
			if (!IsClient() || IsThirdPerson())
				SpawnParticleEffect("misc.underwater.player_breath", worldBreathPos, GetEntity()->GetWorldRotation().GetColumn1());
			else
				SpawnParticleEffect("misc.underwater.player_breath_FP", worldBreathPos, GetEntity()->GetWorldRotation().GetColumn1());

			m_underwaterBubblesDelay = +0.01f;
		}

		float breathDebugFraction = 0.0f;
		if (m_underwaterBubblesDelay >= 0.0f)
		{
			m_underwaterBubblesDelay += frameTime;
			breathDebugFraction = 1.0f - m_underwaterBubblesDelay / breathInDuration;
		}
		else
		{
			m_underwaterBubblesDelay -= frameTime;
			breathDebugFraction = -m_underwaterBubblesDelay / breathOutDuration;
		}

		if (debugSwimming)
			gEnv->pRenderer->GetIRenderAuxGeom()->DrawSphere(worldBreathPos, 0.2f + 0.2f * breathDebugFraction, ColorB(128, 196, 255, 255));
	}
	else
	{
		m_underwaterBubblesDelay = 0.0f;
		PlaySound(ESound_UnderwaterBreathing, false);
	}

}

//------------------------------------------------------------------------
//TODO: Clean up this whole function, unify this with CAlien via CActor.
void CPlayer::UpdateStats(float frameTime)
{
	FUNCTION_PROFILER(gEnv->pSystem, PROFILE_GAME);

	if (!GetEntity())
		return;

	bool isClient(IsClient());
	//update god mode status
	if (isClient)
	{
		SAFE_HUD_FUNC(SetGODMode(g_pGameCVars->g_godMode));

		//FIXME:move this when the UpdateDraw function in player.lua gets moved here
		/*if (m_stats.inWater>0.1f)
			m_stats.firstPersonBody = 0;//disable first person body when swimming
		else*/
		m_stats.firstPersonBody = (uint8)g_pGameCVars->cl_fpBody;
	}

	IAnimationGraphState* pAGState = GetAnimationGraphState();

	IPhysicalEntity* pPhysEnt = GetEntity()->GetPhysics();

	if (!pPhysEnt)
		return;

	if (gEnv->pSystem->IsDedicated() && GetLinkedVehicle())
	{
		// leipzig: force inactive (was active on ded. servers)
		pe_player_dynamics paramsGet;
		if (pPhysEnt->GetParams(&paramsGet))
		{
			if (paramsGet.bActive && m_pAnimatedCharacter)
				m_pAnimatedCharacter->RequestPhysicalColliderMode(eColliderMode_Disabled, eColliderModeLayer_Game, "Player::UpdateStats");
		}
	}

	bool isPlayer(IsPlayer());

	// Update always the logical representation.
	// [Mikko] The logical representation used to be updated later in the function
	// but since an animation driven movement can cause the physics to be disabled,
	// We update these valued before handling the non-collider case below.
	CHECKQNAN_VEC(m_modelOffset);
	Interpolate(m_modelOffset, GetStanceInfo(m_stance)->modelOffset, 5.0f, frameTime);
	CHECKQNAN_VEC(m_modelOffset);

	CHECKQNAN_VEC(m_eyeOffset);
	//players use a faster interpolation, and using only the Z offset. A bit different for AI.
	if (isPlayer)
		Interpolate(m_eyeOffset, GetStanceViewOffset(m_stance), 15.0f, frameTime);
	else
		Interpolate(m_eyeOffset, GetStanceViewOffset(m_stance, &m_stats.leanAmount, true), 5.0f, frameTime);
	CHECKQNAN_VEC(m_eyeOffset);

	CHECKQNAN_VEC(m_weaponOffset);
	Interpolate(m_weaponOffset, GetWeaponOffsetWithLean(m_stance, m_stats.leanAmount, m_eyeOffset), 5.0f, frameTime);
	CHECKQNAN_VEC(m_weaponOffset);

	pe_player_dynamics simPar;

	if (pPhysEnt->GetParams(&simPar) == 0)
	{
		int simParType = simPar.type;
		memset(&simPar, 0, sizeof(pe_player_dynamics));
		simPar.type = simParType;
	}

	//if (GetLinkedVehicle())
	const SAnimationTarget* pTarget = NULL;
	if (GetAnimationGraphState())
		pTarget = GetAnimationGraphState()->GetAnimationTarget();
	bool forceForAnimTarget = false;
	if (pTarget && pTarget->doingSomething)
		forceForAnimTarget = true;

	UpdateSwimStats(frameTime);

	//FIXME:
	if ((m_stats.spectatorMode || (!simPar.bActive && !isClient) || m_stats.flyMode || GetLinkedVehicle()) && !forceForAnimTarget)
	{
		ChangeParachuteState(0);

		m_stats.velocity = m_stats.velocityUnconstrained.Set(0, 0, 0);
		m_stats.speed = m_stats.speedFlat = 0.0f;
		m_stats.fallSpeed = 0.0f;
		m_stats.inFiring = 0;
		m_stats.jumpLock = 0;
		m_stats.inWaterTimer = -1000.0f;
		m_stats.groundMaterialIdx = -1;

		pe_player_dynamics simParSet;
		simParSet.bSwimming = true;
		simParSet.gravity.zero();
		pPhysEnt->SetParams(&simParSet);

		bool shouldReturn = false;

		if (!m_stats.isOnLadder.Value() && !IsFrozen())  //Underwater ladders ... 8$
		{
			/*
						// We should not clear any of these. They should be maintained properly.
						// The worldWaterLevel is used to calculate the surface wave delta (for sticky surface).
						// Also, ShouldSwim() will anyway prevent swimming while in a vehicle, etc.
						m_stats.relativeWaterLevel = 0.0f;
						m_stats.relativeBottomDepth = 0.0f;
						m_stats.headUnderWaterTimer = 0.0f;
						m_stats.worldWaterLevel = 0.0f;
			*/
			shouldReturn = true;
		}
		else
		{
			if (m_stats.isOnLadder.Value())
			{
				assert((m_stats.ladderTop - m_stats.ladderBottom).GetLengthSquared() > 0.0001f);
				m_stats.upVector = (m_stats.ladderTop - m_stats.ladderBottom).GetNormalized();
			}

			if (!ShouldSwim())
				shouldReturn = true;
		}

		if (shouldReturn)
		{
			//UpdateDrowning(frameTime);
			return;
		}

	}

	//retrieve some information about the status of the player
	pe_status_dynamics dynStat;
	pe_status_living livStat;

	int dynStatType = dynStat.type;
	memset(&dynStat, 0, sizeof(pe_status_dynamics));
	dynStat.type = dynStatType;

	int livStatType = livStat.type;
	memset(&livStat, 0, sizeof(pe_status_living));
	livStat.groundSlope = Vec3(0, 0, 1);
	livStat.type = livStatType;

	pPhysEnt->GetStatus(&dynStat);
	pPhysEnt->GetStatus(&livStat);

	m_stats.physCamOffset = livStat.camOffset;
	m_stats.gravity = simPar.gravity;

	{
		float groundNormalBlend = CLAMP(frameTime / 0.15f, 0.0f, 1.0f);
		m_stats.groundNormal = LERP(m_stats.groundNormal, livStat.groundSlope, groundNormalBlend);
	}

	if (livStat.groundSurfaceIdxAux > 0)
		m_stats.groundMaterialIdx = livStat.groundSurfaceIdxAux;
	else
		m_stats.groundMaterialIdx = livStat.groundSurfaceIdx;

	Vec3 ppos(GetWBodyCenter());

	bool bootableSurface(false);

	bool groundMatBootable(IsMaterialBootable(m_stats.groundMaterialIdx));

	if (GravityBootsOn() && m_stats.onGroundWBoots >= 0.0f)
	{
		bootableSurface = true;

		Vec3 surfaceNormal(0, 0, 0);
		int surfaceNum(0);

		ray_hit hit;
		int rayFlags = (COLLISION_RAY_PIERCABILITY & rwi_pierceability_mask);

		Vec3 vUp(m_baseQuat.GetColumn2());


		if (m_stats.onGroundWBoots > 0.001f)
		{
			Vec3 testSpots[5];
			testSpots[0] = vUp * -1.3f;

			Vec3 offset(dynStat.v * 0.35f);
			Vec3 vRight(m_baseQuat.GetColumn0());
			Vec3 vForward(m_baseQuat.GetColumn1());

			testSpots[1] = testSpots[0] + vRight * 0.75f + offset;
			testSpots[2] = testSpots[0] + vForward * 0.75f + offset;
			testSpots[3] = testSpots[0] - vRight * 0.75f + offset;
			testSpots[4] = testSpots[0] - vForward * 0.75f + offset;

			for (int i = 0;i < 5;++i)
			{
				if (gEnv->pPhysicalWorld->RayWorldIntersection(ppos, testSpots[i], ent_terrain | ent_static | ent_rigid, rayFlags, &hit, 1, &pPhysEnt, 1) && IsMaterialBootable(hit.surface_idx))
				{
					surfaceNormal += hit.n;
					//gEnv->pRenderer->GetIRenderAuxGeom()->DrawLine(hit.pt, ColorB(0,255,0,100), hit.pt + hit.n, ColorB(255,0,0,100));
					++surfaceNum;
				}
			}
		}
		else
		{
			if (gEnv->pPhysicalWorld->RayWorldIntersection(ppos, vUp * -1.3f, ent_terrain | ent_static | ent_rigid, rayFlags, &hit, 1, &pPhysEnt, 1) && IsMaterialBootable(hit.surface_idx))
			{
				surfaceNormal = hit.n;
				surfaceNum = 1;
			}
		}

		Vec3 gravityVec;

		if (surfaceNum)
		{
			Vec3 newUp(surfaceNormal / (float)surfaceNum);

			m_stats.upVector = Vec3::CreateSlerp(m_stats.upVector, newUp.GetNormalized(), min(3.0f * frameTime, 1.0f));

			gravityVec = -m_stats.upVector * 9.81f;
			//gEnv->pRenderer->GetIRenderAuxGeom()->DrawLine(ppos, ColorB(255,255,0,255), ppos - gravityVec, ColorB(255,255,0,255));
		}
		else
		{
			m_stats.upVector = m_upVector;
			gravityVec = -m_stats.upVector * 9.81f;
		}

		if (!livStat.bFlying || m_stats.onGroundWBoots > 0.001f)
		{
			if (groundMatBootable)
				m_stats.onGroundWBoots = 0.5f;

			livStat.bFlying = false;

			pe_player_dynamics newGravity;
			newGravity.gravity = gravityVec;
			pPhysEnt->SetParams(&newGravity);
		}
	}
	else if (InZeroG())
	{
		m_stats.upVector = m_upVector;

		m_stats.jumped = false;
		if (pAGState)
		{
			char action[256];
			pAGState->GetInput(m_inputAction, action);
			if (strcmp(action, "jumpMP") == 0 || strcmp(action, "jumpMPStrength") == 0)
				pAGState->SetInput(m_inputAction, "idle");
		}
	}
	else
	{
		if (m_stance != STANCE_PRONE)
			m_stats.upVector.Set(0, 0, 1);
		else
		{
			m_stats.upVector.Set(0, 0, 1);
			//m_stats.upVector = m_stats.groundNormal;
		}
	}

	//
	if (m_stats.forceUpVector.len2() > 0.01f)
	{
		m_stats.upVector = m_stats.forceUpVector;
		m_stats.forceUpVector.zero();
	}
	//


	DebugGraph_AddValue("PhysVelo", livStat.vel.GetLength());
	DebugGraph_AddValue("PhysVeloX", livStat.vel.x);
	DebugGraph_AddValue("PhysVeloY", livStat.vel.y);
	DebugGraph_AddValue("PhysVeloZ", livStat.vel.z);

	DebugGraph_AddValue("PhysVeloUn", livStat.velUnconstrained.GetLength());
	DebugGraph_AddValue("PhysVeloUnX", livStat.velUnconstrained.x);
	DebugGraph_AddValue("PhysVeloUnY", livStat.velUnconstrained.y);
	DebugGraph_AddValue("PhysVeloUnZ", livStat.velUnconstrained.z);

	bool onGround = false;
	bool isFlying = (livStat.bFlying != 0);
	bool isStuck = (livStat.bStuck != 0);
	// if not flying then character is currently touching ground.
	// if flying but was not flying character is seen as on ground still, unless he has jumped.
	// wasFlying tracks the last frame, since flying and stuck altenates/toggles when living entity is stuck, in which case we wanna move and jump as if on ground.
	// Given the stuck timeout wasFlying might be redundant.
	if (!isFlying || (!m_stats.wasFlying && !m_stats.jumped) || (m_stats.stuckTimeout > 0.0f))
	{
		if (livStat.groundHeight > -1E10f) // Sanity check to prohibit "false landing" on quickload (physics/isFlying not updated in first frame)
			onGround = true;
	}

	if (isStuck)
		m_stats.stuckTimeout = 0.3f;
	else
		m_stats.stuckTimeout = max(0.0f, m_stats.stuckTimeout - frameTime);

	m_stats.wasStuck = isStuck;
	m_stats.wasFlying = isFlying;

	if (livStat.groundHeight > -1E10f)
	{
		float feetHeight = GetEntity()->GetWorldPos().z;
		float feetElevation = (feetHeight - livStat.groundHeight);
		// Only consider almost on ground if not jumped and not yet having been well in the air.
		if ((feetElevation < 0.1f) && !m_stats.jumped && (m_stats.inAir == 0.0f))
			onGround = true;
	}

	//*
	DebugGraph_AddValue("OnGround", onGround ? 1.0f : 0.0f);
	DebugGraph_AddValue("Jumping", m_stats.jumped ? 1.0f : 0.0f);
	DebugGraph_AddValue("Flying", isFlying ? 1.0f : 0.0f);
	DebugGraph_AddValue("StuckTimer", m_stats.stuckTimeout);
	DebugGraph_AddValue("InAirTimer", m_stats.inAir);
	DebugGraph_AddValue("OnGroundTimer", m_stats.onGround);
	DebugGraph_AddValue("InWaterTimer", m_stats.inWaterTimer);
	/**/

		//update status table
	if (!onGround && !m_stats.spectatorMode && !GetLinkedVehicle())
	{
		if (ShouldSwim())
		{
			if (pAGState)
			{
				char action[256];
				pAGState->GetInput(m_inputAction, action);
				if (strcmp(action, "jumpMP") == 0 || strcmp(action, "jumpMPStrength") == 0)
					pAGState->SetInput(m_inputAction, "idle");
			}
		}
		else
		{
			//no freefalling in zeroG
			if (!InZeroG() && !m_stats.inFreefall.Value() && (m_stats.fallSpeed > (g_pGameCVars->pl_fallDamage_Normal_SpeedFatal - 1.0f))) //looks better if happening earlier
			{
				float terrainHeight = gEnv->p3DEngine->GetTerrainZ((int)GetEntity()->GetWorldPos().x, (int)GetEntity()->GetWorldPos().y);
				float playerHeight = GetEntity()->GetWorldPos().z;
				if (playerHeight > terrainHeight + 2.5f)
				{
					//CryLogAlways("%f %f %f", terrainHeight, playerHeight, playerHeight-terrainHeight);
					ChangeParachuteState(1);
				}
			}

			m_stats.inAir += frameTime;
			// Danny - changed this since otherwise AI has a fit going down stairs - it seems that when off
			// the ground it can only decelerate.
			// If you revert this (as it's an ugly workaround) - test AI on stairs!
			static float minTimeForOffGround = 0.5f;
			if (m_stats.inAir > minTimeForOffGround || isPlayer)
				m_stats.onGround = 0.0f;

			if (m_stats.isOnLadder.Value())
				m_stats.inAir = 0.0f;
		}
	}
	else
	{
		if (bootableSurface && m_stats.onGroundWBoots < 0.001f && !groundMatBootable)
		{
			bootableSurface = false;
		}
		else
		{
			bool landed = false;
			// Requiring a jump to land prevents landing when simply falling of a cliff.
			// Keep commented until when the reason for putting the jump condition in reappears.
			if (/*m_stats.jumped &&*/ (m_stats.inAir > 0.0f) && onGround && !m_stats.isOnLadder.Value())
				landed = true;

			// This is needed when jumping while standing directly under something that causes an immediate land,
			// before and without even being airborne for one frame.
			// PlayerMovement set m_stats.onGround=0.0f when the jump is triggered,
			// which prevents the on ground timer from before the jump to be inherited
			// and incorrectly and prematurely used to identify landing in MP.
			bool jumpFailed = (m_stats.jumped && (m_stats.onGround > 0.0f) && (livStat.velUnconstrained.z <= 0.0f));

			if (jumpFailed)
				m_stats.jumped = false;

			if (landed)
			{
				if (m_stats.inAir > 0.3f)
					m_stats.landed = true; // This is only used for landing camera bobbing in PlayerView.cpp.

				m_stats.jumped = false;
				m_stats.jumpLock = 0.2f;
				Landed(m_stats.fallSpeed); // fallspeed might be incorrect on a dedicated server (pos is synced from client, but also smoothed).
			}
			else
			{
				m_stats.landed = false;
			}

			m_stats.onGround += frameTime;
			m_stats.inAir = 0.0f;

			if (landed || ShouldSwim() || jumpFailed)
			{
				if (pAGState)
				{
					char action[256];
					pAGState->GetInput(m_inputAction, action);
					if (strcmp(action, "jumpMP") == 0 || strcmp(action, "jumpMPStrength") == 0)
						pAGState->SetInput(m_inputAction, "idle");
				}
			}

			if (landed && m_stats.fallSpeed)
			{
				CreateScriptEvent("landed", m_stats.fallSpeed);
				m_stats.fallSpeed = 0.0f;

				Vec3 playerPos = GetEntity()->GetWorldPos();

				if (playerPos.z < m_stats.worldWaterLevel)
					CreateScriptEvent("jump_splash", m_stats.worldWaterLevel - playerPos.z);
			}

			ChangeParachuteState(0);
		}
	}

	Vec3 prevVelocityU = m_stats.velocityUnconstrained;
	m_stats.velocity = livStat.vel - livStat.velGround;//dynStat.v;
	m_stats.velocityUnconstrained = livStat.velUnconstrained;

	// On dedicated server the player can still be flying this frame as well,
	// since synced pos from client is interpolated/smoothed and will not land immediately,
	// even though the velocity is set to zero.
	// Thus we need to use the velocity change instead of landing to identify impact.
	m_stats.downwardsImpactVelocity = max(0.0f, min(m_stats.velocityUnconstrained.z, 0.0f) - min(prevVelocityU.z, 0.0f));

	// If you land while in a vehicle, don't apply damage.
	if (GetLinkedVehicle() != NULL)
		m_stats.downwardsImpactVelocity = 0.0f;

	// If you land in deep enough water, don't apply damage.
	// (In MP the remote ShouldSwim() might lag behind though, so you will get damage unless you have a parachute).
	if (ShouldSwim())
		m_stats.downwardsImpactVelocity = 0.0f;

	// Zero downwards impact velocity used for fall damage calculations if player was in water within the last 0.5 seconds.
	// Strength jumping straight up and down should theoretically land with a safe velocity,
	// but together with the water surface stickyness the velocity can sometimes go above the safe impact velocity threshold.
	if (m_stats.inWaterTimer > -0.5f)
		m_stats.downwardsImpactVelocity = 0.0f;

	// If you land in with a parachute, don't apply damage.
	// You will still get damage if you don't open a parachute in time.
	if (m_stats.inFreefall.Value() == 2)
		m_stats.downwardsImpactVelocity = 0.0f;

	// Apply Fall Damage
	assert(NumberValid(m_stats.downwardsImpactVelocity));
	if (m_stats.downwardsImpactVelocity > 0.0f)
	{
		float velSafe = g_pGameCVars->pl_fallDamage_Normal_SpeedSafe;
		float velFatal = g_pGameCVars->pl_fallDamage_Normal_SpeedFatal;

		float velFraction = 1.0f;
		if (velFatal > velSafe)
			velFraction = (m_stats.downwardsImpactVelocity - velSafe) / (velFatal - velSafe);
		assert(NumberValid(velFraction));

		if (velFraction > 0.0f)
		{
			velFraction = powf(velFraction, g_pGameCVars->pl_fallDamage_SpeedBias);

			CNanoSuit* pSuit = GetNanoSuit();
			float maxEnergy = (pSuit != NULL) ? NANOSUIT_ENERGY : 0.0f;
			float damagePerEnergy = 1.0f;

			if (IGameRules* pGameRules = g_pGame->GetGameRules())
			{
				if (IScriptTable* pGameRulesScript = pGameRules->GetEntity()->GetScriptTable())
				{
					HSCRIPTFUNCTION pfnGetEnergyAbsorptionValue = 0;
					if (pGameRulesScript->GetValue("GetEnergyAbsorptionValue", pfnGetEnergyAbsorptionValue) && pfnGetEnergyAbsorptionValue)
					{
						Script::CallReturn(gEnv->pScriptSystem, pfnGetEnergyAbsorptionValue, pGameRulesScript, damagePerEnergy);
						gEnv->pScriptSystem->ReleaseFunc(pfnGetEnergyAbsorptionValue);
					}
				}
			}

			float maxHealth = (float)GetMaxHealth();
			float maxDamage = maxHealth + (maxEnergy * damagePerEnergy);

			HitInfo hit;
			hit.damage = velFraction * maxDamage;
			hit.targetId = GetEntity()->GetId();
			hit.shooterId = GetEntity()->GetId();

			if (m_stats.inFreefall.Value() == 1)
				hit.damage = 1000.0f;

			// Apply actual damage only on server.
			if (gEnv->bServer)
			{
				g_pGame->GetGameRules()->ServerHit(hit);

				// workaround PATCH2 : Apply previous downward velocity to make ragdoll fall with continuous velocity.
				// Ragdoll is spawned in mid air (safely inside collider), but with zero velocity (entity collides to full stop).
				IPhysicalEntity* pRagDoll = GetEntity()->GetPhysics();
				if (pRagDoll->GetType() == PE_ARTICULATED)
				{
					// Restore previous velocity
					pe_action_set_velocity v;
					v.v = Vec3(0, 0, -m_stats.downwardsImpactVelocity);
					for (v.ipart = 0; v.ipart < 15; v.ipart++)
						pRagDoll->Action(&v);
				}
			}

			if (g_pGameCVars->pl_debugFallDamage != 0)
			{
				const char* side = gEnv->bServer ? "Server" : "Client";

				const char* color = "";
				if (velFraction < 0.33f)
					color = "$6"; // Yellow
				else if (velFraction < 0.66f)
					color = "$8"; // Orange
				else
					color = "$4"; // Red

				CryLogAlways("%s[%s][%s] ImpactVelo=%3.2f, FallSpeed=%3.2f, FallDamage=%3.1f (ArmorMode=%2.0f%%, NonArmorMode=%2.0f%%)",
					color, side, GetEntity()->GetName(), m_stats.downwardsImpactVelocity, m_stats.fallSpeed,
					hit.damage, hit.damage / maxDamage * 100.0f, hit.damage / maxHealth * 100.0f);
			}
		}
		else if (g_pGameCVars->pl_debugFallDamage != 0)
		{
			if (m_stats.downwardsImpactVelocity > 0.5f)
			{
				const char* side = gEnv->bServer ? "Server" : "Client";
				const char* color = "$3"; // Green
				CryLogAlways("%s[%s][%s] ImpactVelo=%3.2f, FallSpeed=%3.2f, FallDamage: NONE",
					color, side, GetEntity()->GetName(), m_stats.downwardsImpactVelocity, m_stats.fallSpeed);
			}
		}
	}


	//calculate the flatspeed from the player ground orientation
	Vec3 flatVel(m_baseQuat.GetInverted() * m_stats.velocity);
	if (!m_stats.isOnLadder.Value())
		flatVel.z = 0;
	m_stats.speedFlat = flatVel.len();

	if (m_stats.inAir && m_stats.velocity * m_stats.gravity > 0.0f && (m_stats.inWaterTimer <= 0.0f) && !m_stats.isOnLadder.Value())
	{
		if (!m_stats.fallSpeed)
			CreateScriptEvent("fallStart", 0);

		m_stats.fallSpeed = -m_stats.velocity.z;
	}
	else
	{
		m_stats.fallSpeed = 0.0f;
		//CryLogAlways( "[player] end falling %f", ppos.z);
	}

	if (g_pGameCVars->pl_debugFallDamage == 2)
	{
		Vec3 pos = GetEntity()->GetWorldPos();
		const char* side = gEnv->bServer ? "Sv" : "Cl";
		CryLogAlways("[%s] liv.vel=%0.1f,%0.1f,%3.2f liv.velU=%0.1f,%0.1f,%3.2f impactVel=%3.2f posZ=%3.2f (liv.velReq=%0.1f,%0.1f,%3.2f) (fallspeed=%3.2f) gt=%3.3f, pt=%3.3f",
			side,
			livStat.vel.x, livStat.vel.y, livStat.vel.z,
			livStat.velUnconstrained.x, livStat.velUnconstrained.y, livStat.velUnconstrained.z,
			m_stats.downwardsImpactVelocity,
			/*pos.x, pos.y,*/ pos.z,
			livStat.velRequested.x, livStat.velRequested.y, livStat.velRequested.z,
			m_stats.fallSpeed,
			gEnv->pTimer->GetCurrTime(), gEnv->pPhysicalWorld->GetPhysicsTime());
	}

	m_stats.mass = dynStat.mass;

	if (m_stats.speedFlat > 0.1f)
	{
		m_stats.inMovement += frameTime;
		m_stats.inRest = 0;
	}
	else
	{
		m_stats.inMovement = 0;
		m_stats.inRest += frameTime;
	}

	if (ShouldSwim())
	{
		m_stats.inAir = 0.0f;
		ChangeParachuteState(0);
	}

	/*if (m_stats.inAir>0.001f)
	Interpolate(m_modelOffset,GetStanceInfo(m_stance)->modelOffset,3.0f,frameTime,3.0f);
	else*/

	if (livStat.groundHeight > -0.001f)
		m_groundElevation = livStat.groundHeight - ppos * GetEntity()->GetRotation().GetColumn2();

	if (m_stats.inAir < 0.5f)
	{
		/*Vec3 touch_point = ppos + GetEntity()->GetRotation().GetColumn2()*m_groundElevation;
		gEnv->pRenderer->GetIRenderAuxGeom()->DrawLine(touch_point, ColorB(0,255,255,255), touch_point - GetEntity()->GetRotation().GetColumn2()*m_groundElevation, ColorB(0,255,255,255));
		gEnv->pRenderer->GetIRenderAuxGeom()->DrawSphere(touch_point,0.12f,ColorB(0,255,0,100) );*/

		//Interpolate(m_modelOffset.z,m_groundElevation,5.0f,frameTime);
		//m_modelOffset.z = m_groundElevation;
	}



	//
	pe_player_dimensions ppd;
	/*	switch (m_stance)
		{
		default:
		case STANCE_STAND:ppd.heightHead = 1.6f;break;
		case STANCE_CROUCH:ppd.heightHead = 0.8f;break;
		case STANCE_PRONE:ppd.heightHead = 0.35f;break;
		}
		*/
	ppd.headRadius = 0.0f;
	pPhysEnt->SetParams(&ppd);

	pe_player_dynamics simParSet;
	bool shouldSwim = ShouldSwim();
	simParSet.bSwimming = (m_stats.spectatorMode || m_stats.flyMode || shouldSwim || (InZeroG() && !bootableSurface) || m_stats.isOnLadder.Value());
	//set gravity to 0 in water
	if ((shouldSwim && m_stats.relativeWaterLevel <= 0.0f) || m_stats.isOnLadder.Value())
		simParSet.gravity.zero();

	pPhysEnt->SetParams(&simParSet);

	//update some timers
	m_stats.inFiring = max(0.0f, m_stats.inFiring - frameTime);
	m_stats.jumpLock = max(0.0f, m_stats.jumpLock - frameTime);
	//	m_stats.waitStance = max(0.0f,m_stats.waitStance - frameTime);

	if (m_stats.onGroundWBoots < 0.0f)
		m_stats.onGroundWBoots = min(m_stats.onGroundWBoots + frameTime, 0.0f);
	else
		m_stats.onGroundWBoots = max(m_stats.onGroundWBoots - frameTime, 0.0f);

	//m_stats.thrusterSprint = min(m_stats.thrusterSprint + frameTime, 1.0f);
}


//
//-----------------------------------------------------------------------------
void CPlayer::ToggleThirdPerson()
{
	EnableThirdPerson(!m_stats.isThirdPerson);
}

//-----------------------------------------------------------------------------
void CPlayer::EnableThirdPerson(bool enable)
{
	if (enable)
	{
		//CryMP: Remove annoying blood effect spawning everytime
		ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
		IAttachmentManager* pIAttachmentManager = pCharacter ? pCharacter->GetIAttachmentManager() : nullptr;
		if (pIAttachmentManager)
		{
			pIAttachmentManager->RemoveAttachmentByName("wound");
		}

		if (IsClient())
		{
			m_PlayerView.SetFastCameraCorrectionMode(1.0f);
		}
	}

	m_stats.isThirdPerson = enable;

	CALL_PLAYER_EVENT_LISTENERS(OnToggleThirdPerson(this, m_stats.isThirdPerson));

	if (m_stats.isShattered.Value())
	{
		//CryMP: Fix visible model on shatter
		//Following is already done OnShatter, but we have to do it here as well incase we switch to ThirdPerson
		//Gets reset OnRevive
		GetEntity()->SetSlotFlags(0, GetEntity()->GetSlotFlags(0) & (~ENTITY_SLOT_RENDER));
	}
	
	ResetOpacity(); 
}

int CPlayer::IsGod()
{
	if (!m_pGameFramework->CanCheat())
		return 0;

	int godMode(g_pGameCVars->g_godMode);

	// Demi-Gods are not Gods
	if (godMode == 3)
		return 0;

	//check if is the player
	if (IsClient())
		return godMode;

	//check if is a squadmate
	IAIActor* pAIActor = CastToIAIActorSafe(GetEntity()->GetAI());
	if (pAIActor)
	{
		int group = pAIActor->GetParameters().m_nGroup;
		if (group >= 0 && group < 10)
			return (godMode == 2 ? 1 : 0);
	}
	return 0;
}

bool CPlayer::IsThirdPerson() const
{
	//CryMP: Fp Spec
	if (IsFpSpectatorTarget())
		return false;

	//force thirdperson view for non-clients
	if (!IsClient())
		return true;

	return m_stats.isThirdPerson;
}


void CPlayer::Revive(ReasonForRevive reason)
{
	if (ShouldUseMPParams())
	{
		SetParamsMP(true);
	}

	CActor::Revive(reason);

	ResetScreenFX();

	InitInterference();

	if (CNanoSuit* pSuit = GetNanoSuit())
	{
		bool active = pSuit->IsActive(); // CNanoSuit::Reset resets the active flag

		pSuit->Reset(this);

		if (active || IsPlayer())
			ActivateNanosuit(true);
	}

	m_parachuteEnabled = false; // no parachute by default
	m_openParachuteTimer = -1.0f;
	m_openingParachute = false;

	DeployParachute(false, false);

	m_hideMaster = false;
	m_bSwimming = false;
	m_actions = 0;
	m_forcedRotation = false;
	m_bStabilize = false;
	m_fSpeedLean = 0.0f;
	m_bRagDollHead = false;

	m_frozenAmount = 0.0f;

	m_viewAnglesOffset.Set(0, 0, 0);

	if (IsClient())
	{
		//CryMP if spectatorTarget still exists..
		//Edit: Move it up here before m_stats are reset to prevent bugs..
		if (m_stats.spectatorTarget && reason == ReasonForRevive::SPAWN)
			SAFE_HUD_FUNC(SetSpectatorMode(0, m_stats.spectatorTarget, 0));

	}
	else
	{
		CPlayer* pPlayer = (CPlayer*)gEnv->pGame->GetIGameFramework()->GetClientActor();
		if (pPlayer && pPlayer->GetSpectatorTarget() == GetEntityId())
		{
			SAFE_HUD_FUNC(EnergyChanged(NANOSUIT_ENERGY)); //CryMP: Need to update HUD on revive, due to network delay we are not getting initial suit energy, but its always max so..
		}
	}

	const uint8 spectator = m_stats.spectatorMode;
	const EntityId spectatorId = m_stats.spectatorTarget;
	const uint8 fpSpectator = m_stats.fpSpectator;
	const SpectatorTargetType spectatorTargetType = m_stats.spectatorTargetType;
	const bool thirdPerson = m_stats.isThirdPerson;	
	m_stats = SPlayerStats();
	m_stats.spectatorMode = spectator;
	m_stats.fpSpectator = fpSpectator;

	if (IsClient())
	{
		if (reason == ReasonForRevive::SCRIPT_BIND)
		{
			EnableThirdPerson(thirdPerson);
		}
	}
	else
	{
		if (reason != ReasonForRevive::SCRIPT_BIND && reason != ReasonForRevive::SPAWN)
		{
			SetSpectatorTargetType(SpectatorTargetType::NONE);
		}
		else
		{
			if (spectatorTargetType != SpectatorTargetType::NONE)
			{
				if (spectatorTargetType == SpectatorTargetType::FIRST_PERSON)
				{
					EnableFpSpectatorTarget(true);
				}
				else
				{
					SetSpectatorTargetType(spectatorTargetType);
				}
			}
		}
	}

	if (IsClient())
	{
		//Check if Client has respawned, remove old FP target if necessary
		UpdateSpectator(spectatorId, 0);

		if (reason != ReasonForRevive::SCRIPT_BIND)
		{
			//Restore Third person mode settings
			CPlayerInput* pPlayerInput = static_cast<CPlayerInput*>(GetPlayerInput());
			bool shouldStayInTp = pPlayerInput ? pPlayerInput->ShouldKeepThirdPerson() : false;
			if (!g_pGameCVars->mp_thirdPerson && !GetLinkedVehicle())
			{
				shouldStayInTp = false;
			}

			EnableThirdPerson(shouldStayInTp);
		}
	}

	m_headAngles.Set(0, 0, 0);
	// default to standing, to prevent the 'spawning in the floor' feeling
	m_eyeOffset = GetStanceInfo(STANCE_STAND)->viewOffset;
	m_eyeOffsetView = GetStanceInfo(STANCE_STAND)->viewOffset;
	m_modelOffset.Set(0, 0, 0);
	m_weaponOffset.Set(0, 0, 0);
	m_groundElevation = 0.0f;

	m_velocity.Set(0, 0, 0);
	m_bobOffset.Set(0, 0, 0);

	m_FPWeaponOffset.Set(0, 0, 0);
	m_FPWeaponAngleOffset.Set(0, 0, 0);
	m_FPWeaponLastDirVec.Set(0, 0, 0);

	m_lastAnimContPos = {};

	m_angleOffset.Set(0, 0, 0);

	//m_baseQuat.SetIdentity();
	m_viewQuatFinal = m_baseQuat = m_viewQuat = GetEntity()->GetRotation();
	m_clientViewMatrix.SetIdentity();

	m_turnTarget = GetEntity()->GetRotation();
	m_lastRequestedVelocity.Set(0, 0, 0);
	m_lastAnimControlled = 0.f;

	m_viewRoll = 0;
	m_upVector.Set(0, 0, 1);

	m_viewBlending = true;
	m_fDeathTime = 0.0f;

	m_fLowHealthSoundMood = 0.0f;

	m_bConcentration = false;
	m_fConcentrationTimer = -1.0f;

	m_bVoiceSoundPlaying = false;

	GetEntity()->SetFlags(GetEntity()->GetFlags() | (ENTITY_FLAG_CASTSHADOW));
	GetEntity()->SetSlotFlags(0, GetEntity()->GetSlotFlags(0) | ENTITY_SLOT_RENDER);

	if (m_pPlayerInput)
		m_pPlayerInput->Reset();

	ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);

	if (pCharacter)
		pCharacter->EnableStartAnimation(true);

	ResetAnimations();
	// if we're coming from initialize, then we're not part of the game object yet -- therefore we can't
	// receive events from the animation graph, and hence, we'll delay the initial update until PostInit()
	// is called...
	//if (!fromInit)
	//	UpdateAnimGraph();

	//	m_nanoSuit.Reset(this);
	//	m_nanoSuit.Activate(m_params.nanoSuitActive);

	const bool fromInit = reason == ReasonForRevive::FROM_INIT;

	if (!fromInit || GetISystem()->IsSerializingFile() == 1)
		ResetAnimGraph();

	if (!fromInit && (IsClient() || IsFpSpectatorTarget()))
	{
		if (CHUD* pHUD = g_pGame->GetHUD())
		{
			pHUD->BreakHUD(0);
			pHUD->GetCrosshair()->SetUsability(-1);
		}

		if (gEnv->bMultiplayer && IsClient())
		{
			if (GetHealth() > 0 || (g_pGame && g_pGame->GetGameRules() && !g_pGame->GetGameRules()->IsPlayerActivelyPlaying(GetEntityId())))
			{
				// Only cancel respawn cycle timer if we're 'leaving the game' again and going to spectator mode.
				// Still want it shown if we're 3rd-person spectating and waiting to respawn...
				SAFE_HUD_FUNC(ShowReviveCycle(false));
			}

			IView* pView = g_pGame->GetIGameFramework()->GetIViewSystem()->GetViewByEntityId(GetEntityId());
			if (pView)
				pView->ResetShaking();

			// stop menu music
			if (gEnv->pMusicSystem)
			{
				gEnv->pMusicSystem->EndTheme(EThemeFade_FadeOut, 0, true);
			}

			// cancel voice recording (else channel can be stuck open)
			g_pGame->GetIGameFramework()->EnableVoiceRecording(false);
		}

		SetPainEffect(-1.0f);
	}

	if (!GetInventory()->GetCurrentItem() && !GetISystem()->IsSerializingFile())
	{
		CFists* pFists = static_cast<CFists*>(GetItemByClass(CItem::sFistsClass));
		if (pFists)
			g_pGame->GetIGameFramework()->GetIItemSystem()->SetActorItem(this, pFists->GetEntityId());
	}

	if (!fromInit && m_pNanoSuit)
	{
		m_pNanoSuit->SetMode(NANOMODE_DEFENSE, true, true);
		m_pNanoSuit->SetCloakLevel(CLOAKMODE_REFRACTION);
		//m_pNanoSuit->ActivateMode(NANOMODE_CLOAK, false);	// cloak must be picked up or bought

		if (GetEntity()->GetAI())	//just for the case the player was still cloaked (happens in editor when exiting game cloaked)
			gEnv->pAISystem->SendSignal(SIGNALFILTER_SENDER, 1, "OnNanoSuitUnCloak", GetEntity()->GetAI());
	}

	// marcio: reset pose on the dedicated server (dedicated server doesn't update animationgraphs)
	if (!gEnv->bClient && gEnv->bServer)
	{
		if (ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0))
			pCharacter->GetISkeletonPose()->SetDefaultPose();
	}

	//Restore near fov to default value (60.0f) and FP weapon position, just in case
	if (IsClient())
	{
		ResetFPView();
	}

	if (COffHand* pOffHand = static_cast<COffHand*>(GetItemByClass(CItem::sOffHandClass)))
	{
		pOffHand->OnPlayerRevive(this);
	}
}

void CPlayer::Kill()
{
	//CryMP
	NotifyObjectGrabbed(false, 0, false);

	if (IsClient())
	{
		ResetOpacity();
	}

	if (CNanoSuit* pSuit = GetNanoSuit())
		pSuit->Death();

	// notify any claymores/mines that this player has died
	//	(they will be removed 30s later)
	RemoveAllExplosives(g_pGameCVars->mp_explosiveRemovalTime * 1000.0f);

	CActor::Kill();

	if (COffHand* pOffHand = static_cast<COffHand*>(GetItemByClass(CItem::sOffHandClass)))
	{
		pOffHand->OnPlayerDied(this);
	}
}

#if 0 // AlexL 14.03.2007: no more bootable materials for now. and scriptable doesn't provide custom params anyway (after optimization)

bool CPlayer::IsMaterialBootable(int matId) const
{
	ISurfaceType* pSurfaceType = gEnv->p3DEngine->GetMaterialManager()->GetSurfaceType(matId);
	IScriptTable* pTable = pSurfaceType ? pSurfaceType->GetScriptTable() : NULL;

	bool GBootable(false);

	if (pTable)
		pTable->GetValue("GBootable", GBootable);

	return GBootable;
}
#endif

Vec3 CPlayer::GetStanceViewOffset(EStance stance, float* pLeanAmt, bool withY) const
{
	if ((m_stats.inFreefall.Value() == 1) || (m_isClient && m_stats.isGrabbed) || m_stats.mountedWeaponID)
	{
		return GetLocalEyePos2();
	}
	Vec3 offset(GetStanceInfo(m_stance)->viewOffset);

	//apply leaning
	float leanAmt;
	if (!pLeanAmt)
		leanAmt = m_stats.leanAmount;
	else
		leanAmt = *pLeanAmt;

	if (IsPlayer())
	{
		if (leanAmt * leanAmt > 0.01f)
		{
			offset.x += leanAmt * m_params.leanShift;
			if (stance != STANCE_PRONE)
				offset.z -= fabs(leanAmt) * m_params.leanShift * 0.33f;
		}

		if (m_stats.bSprinting && stance == STANCE_CROUCH && m_stats.inMovement > 0.1f)
			offset.z += 0.1f;
	}
	else
	{
		offset = GetStanceInfo(stance)->GetViewOffsetWithLean(leanAmt);
	}

	if (!withY)
		offset.y = 0.0f;

	return offset;
}

void CPlayer::RagDollize(bool fallAndPlay)
{
	if (m_stats.isRagDoll && !gEnv->pSystem->IsSerializingFile())
	{
		if (!IsPlayer() && !fallAndPlay)
			DropAttachedItems();
		return;
	}

	ResetAnimations();

	CActor::RagDollize(fallAndPlay);

	if (gEnv->bMultiplayer && !IsThirdPerson() && (IsClient() || IsFpSpectatorTarget()))
	{
		//CryMP
		EnableThirdPerson(true);
	}
	else
	{
		//original code
		m_stats.followCharacterHead = 1;
	}

	IPhysicalEntity* pPhysEnt = GetEntity()->GetPhysics();

	if (pPhysEnt)
	{
		pe_simulation_params sp;
		sp.gravity = sp.gravityFreefall = m_stats.gravity;
		//sp.damping = 1.0f;
		sp.dampingFreefall = 0.0f;

		const bool bUnrestrictedRagdolls = g_pGameCVars->mp_ragdollUnrestricted;

		if (!bUnrestrictedRagdolls)
		{
			//CryMP: Default code
			sp.mass = m_stats.mass * 2.0f;
		}

		if (sp.mass <= 0.0f)
		{
			CryLogWarning("Tried ragdollizing player with 0 mass.");
			sp.mass = 80.0f;
		}

		pPhysEnt->SetParams(&sp);

		if (IsClient() && m_stats.inWaterTimer < 0.0f)
		{
			float terrainHeight = gEnv->p3DEngine->GetTerrainZ((int)GetEntity()->GetWorldPos().x, (int)GetEntity()->GetWorldPos().y);
			if (GetEntity()->GetWorldPos().z - terrainHeight < 3.0f)
			{
				int headBoneID = GetBoneID(BONE_HEAD);
				if (headBoneID > -1)
				{
					pe_params_part params;
					params.partid = headBoneID;
					params.scale = 8.0f; //make sure the camera doesn't clip through the ground
					params.flagsAND = ~(geom_colltype_ray | geom_floats);
					pPhysEnt->SetParams(&params);
					m_bRagDollHead = true;
				}
			}
		}

		if (gEnv->bMultiplayer && !bUnrestrictedRagdolls)
		{
			pe_params_part pp;
			pp.flagsAND = ~(geom_colltype_player | geom_colltype_vehicle | geom_colltype6);
			pp.flagsColliderAND = pp.flagsColliderOR = geom_colltype_debris;
			pPhysEnt->SetParams(&pp);
		}

		if (bUnrestrictedRagdolls)
		{
			//CryMP
			//Enable reaction to explosions, bullets and vehicles;
			pe_params_part colltype;
			colltype.flagsOR = (geom_colltype_explosion | geom_colltype_foliage_proxy/*bullets*/ | geom_colltype_vehicle);

			pPhysEnt->SetParams(&colltype);
		}
	}

	if (!fallAndPlay)
	{
		ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
		if (pCharacter)
			pCharacter->EnableStartAnimation(false);
		if (!IsPlayer())
			DropAttachedItems();
	}
	else
	{
		if (ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0))
			pCharacter->GetISkeletonPose()->Fall();
	}
}

void CPlayer::PostPhysicalize()
{
	CActor::PostPhysicalize();

	if (m_pAnimatedCharacter)
	{
		//set inertia, it will get changed again soon, with slidy surfaces and such
		SAnimatedCharacterParams params = m_pAnimatedCharacter->GetParams();
		params.SetInertia(m_params.inertia, m_params.inertiaAccel);
		params.timeImpulseRecover = GetTimeImpulseRecover();
		params.flags |= eACF_EnableMovementProcessing | eACF_ZCoordinateFromPhysics | eACF_ConstrainDesiredSpeedToXY;
		m_pAnimatedCharacter->SetParams(params);
	}

	ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
	if (!pCharacter)
		return;

	//--------------------
	//this function will be called from the engine at the right time, since bones editing must be placed at the right time.
	pCharacter->GetISkeletonPose()->SetPostProcessCallback0(
		[](ICharacterInstance* pCharacter, void* player) -> int
		{
			CPlayer* pPlayer = static_cast<CPlayer*>(player);
			const uint8 profile = pPlayer->GetPhysicsProfile();

			//CryMP: IK not working with ragdolls / frozen, can be skipped
			if (pPlayer->GetEntity()->IsHidden() || profile == eAP_Ragdoll || profile == eAP_Frozen) 
			{
				return 1;
			}

			const float timeFrame = gEnv->pTimer->GetFrameTime();

			ISkeletonAnim* pISkeletonAnim = pCharacter->GetISkeletonAnim();
			const uint32 numAnim = pISkeletonAnim->GetNumAnimsInFIFO(0);
			if (numAnim)
			{
				//process bones specific stuff (IK, torso rotation, etc)
				pPlayer->ProcessBonesRotation(pCharacter, timeFrame);
			}

			return 1;
		},
		this
	);

	pe_simulation_params sim;
	sim.maxLoggedCollisions = 5;
	pe_params_flags flags;
	flags.flagsOR = pef_log_collisions;
	pCharacter->GetISkeletonPose()->GetCharacterPhysics()->SetParams(&sim);
	pCharacter->GetISkeletonPose()->GetCharacterPhysics()->SetParams(&flags);

	//set a default offset for the character, so in the editor the bbox is correct
	if (m_pAnimatedCharacter)
	{
		m_pAnimatedCharacter->SetExtraAnimationOffset(QuatT(GetStanceInfo(STANCE_STAND)->modelOffset, IDENTITY));

		// Physicalize() was overriding some things for spectators on loading (eg gravity). Forcing a collider mode update
		//	will reinit it properly.
		if (GetSpectatorMode() != CActor::eASM_None)
		{
			EColliderMode mode = m_pAnimatedCharacter->GetPhysicalColliderMode();
			m_pAnimatedCharacter->ForceRefreshPhysicalColliderMode();
			m_pAnimatedCharacter->RequestPhysicalColliderMode(mode, eColliderModeLayer_Game, "Player::PostPhysicalize");
		}
	}

	//Ghost Sector
	if (!IsClient())
	{
		if (IEntityRenderProxy* pProxy = (IEntityRenderProxy*)GetEntity()->GetProxy(ENTITY_PROXY_RENDER))
		{
			if (IRenderNode* pRenderNode = pProxy->GetRenderNode())
			{
				if (!((pRenderNode->GetRndFlags() & ERF_RENDER_ALWAYS) == ERF_RENDER_ALWAYS))
				{
					//CryMP: Added ERF_RENDER_ALWAYS
					const auto CryMPflags = pRenderNode->GetRndFlags() | ERF_RENDER_ALWAYS;
					pRenderNode->SetRndFlags(CryMPflags, true);
				}
				pRenderNode->SetViewDistUnlimited();
			}
			if (!((pCharacter->GetFlags() & CS_FLAG_UPDATE_ALWAYS) == CS_FLAG_UPDATE_ALWAYS))
			{
				//CryMP: Added CS_FLAG_UPDATE_ALWAYS
				pCharacter->SetFlags(pCharacter->GetFlags() | CS_FLAG_UPDATE_ALWAYS);
			}
		}
	}

	UpdateCharacter(pCharacter, true);
}

void CPlayer::UpdateAnimGraph(IAnimationGraphState* pState)
{
	CActor::UpdateAnimGraph(pState);
}

void CPlayer::PostUpdate(float frameTime)
{
	CActor::PostUpdate(frameTime);
	if (m_pPlayerInput)
		m_pPlayerInput->PostUpdate();
}

void CPlayer::PostRemoteSpawn()
{
	CActor::PostRemoteSpawn();

	if (gEnv->bMultiplayer && !IsClient())
	{
		CreateVoiceListener();
	}
}

void CPlayer::CreateVoiceListener()
{
	if (gEnv->bMultiplayer && gEnv->bClient && !IsClient())
	{
		// remote players need a voice listener
		if (!m_pVoiceListener)
		{
			m_pVoiceListener = GetGameObject()->AcquireExtension("VoiceListener");
		}
	}
}

void CPlayer::CameraShake(float angle, float shift, float duration, float frequency, Vec3 pos, int ID, const char* source)
{
	float angleAmount(max(-90.0f, min(90.0f, angle)) * gf_PI / 180.0f);
	float shiftAmount(shift);

	if (IVehicle* pVehicle = GetLinkedVehicle())
	{
		if (IVehicleSeat* pSeat = pVehicle->GetSeatForPassenger(GetEntityId()))
			pSeat->OnCameraShake(angleAmount, shiftAmount, pos, source);
	}

	Ang3 shakeAngle(\
		RANDOMR(0.0f, 1.0f) * angleAmount * 0.15f,
		(angleAmount * min(1.0f, max(-1.0f, RANDOM() * 7.7f))) * 1.15f,
		RANDOM() * angleAmount * 0.05f
	);

	Vec3 shakeShift(RANDOM() * shiftAmount, 0, RANDOM() * shiftAmount);

	IView* pView = g_pGame->GetIGameFramework()->GetIViewSystem()->GetViewByEntityId(GetEntityId());
	if (pView)
		pView->SetViewShake(shakeAngle, shakeShift, duration, frequency, 0.5f, ID);

	/*//if a position is defined, execute directional shake
	if (pos.len2()>0.01f)
	{
	Vec3 delta(pos - GetEntity()->GetWorldPos());
	delta.NormalizeSafe();

	float dotSide(delta * m_viewQuatFinal.GetColumn0());
	float dotFront(delta * m_viewQuatFinal.GetColumn1() - delta * m_viewQuatFinal.GetColumn2());

	float randomRatio(0.5f);
	dotSide += RANDOM() * randomRatio;
	dotFront += RANDOM() * randomRatio;

	m_viewShake.angle.Set(dotFront*shakeAngle, -dotSide*shakeAngle*RANDOM()*0.5f, dotSide*shakeAngle);
	}
	else
	{
	m_viewShake.angle.Set(RANDOMR(0.0f,1.0f)*shakeAngle, RANDOM()*shakeAngle*0.15f, RANDOM()*shakeAngle*0.75f);
	}*/
}


void CPlayer::ResetAnimations()
{
	ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);

	if (pCharacter)
	{
		pCharacter->GetISkeletonAnim()->StopAnimationsAllLayers();

		//		if (m_pAnimatedCharacter)
		//			m_pAnimatedCharacter->GetAnimationGraphState()->Pause(true, eAGP_StartGame);
				//disable any IK
				//pCharacter->SetLimbIKGoal(LIMB_LEFT_LEG);
				//pCharacter->SetLimbIKGoal(LIMB_RIGHT_LEG);
				//pCharacter->SetLimbIKGoal(LIMB_LEFT_ARM);
				//pCharacter->SetLimbIKGoal(LIMB_RIGHT_ARM);

				//
		for (int i = 0;i < BONE_ID_NUM;++i)
		{
			int boneID = GetBoneID(i);
			/*if (boneID>-1)
				pCharacter->GetISkeleton()->SetPlusRotation(boneID, IDENTITY);*/
		}

		pCharacter->GetISkeletonPose()->SetLookIK(false, 0, {});
	}
}

void CPlayer::OnHealthChanged(const int health)
{
	if (IsClient() || IsFpSpectatorTarget()) //CryMP: FP spec support
	{
		const float fHealth = static_cast<float>(health) / m_maxHealth * 100.0f + 1.0f;

		const float fMinThreshold = 20.0f;
		const float fMaxThreshold = 30.0f;

		if (fHealth < fMaxThreshold && (m_fLowHealthSoundMood == 0.0f || fHealth < m_fLowHealthSoundMood))
		{
			float fPercent = 100.0f;
			if (fHealth >= fMinThreshold)
			{
				fPercent = (MAX(fHealth, 0.0f) - fMinThreshold) * 100.0f / (fMaxThreshold - fMinThreshold);
			}
			SAFE_SOUNDMOODS_FUNC(AddSoundMood(SOUNDMOOD_LOWHEALTH, fPercent));
			m_fLowHealthSoundMood = fHealth;
		}
		else if (fHealth > fMaxThreshold && m_fLowHealthSoundMood > 0.0f)
		{
			m_fLowHealthSoundMood = 0.0f;
		}
	}
}

void CPlayer::SetHealth(int health)
{
	if (m_stats.isGrabbed)
		health -= 1;  //Trigger automatic thrown

	float oldHealth = m_health;
	CActor::SetHealth(health);

	if (gEnv->bServer && !IsPlayer() && m_health != oldHealth)
		GetGameObject()->ChangedNetworkState(ASPECT_HEALTH);

	OnHealthChanged(health);

	if (health <= 0)
	{
		const bool bIsGod = IsGod() > 0;
		if (IsClient() || IsFpSpectatorTarget())
		{
			SAFE_HUD_FUNC(ActorDeath(this));

			if (bIsGod)
			{
				SAFE_HUD_FUNC(TextMessage("GodMode:died!"));
			}
		}
		if (bIsGod)		// report GOD death
			CALL_PLAYER_EVENT_LISTENERS(OnDeath(this, true));
	}

	if (GetHealth() <= 0)	//client deathFX are triggered in the lua gamerules
	{
		StopLoopingSounds();

		ResetAnimations();
		SetDeathTimer();

		if (m_stats.isOnLadder.Value())
			RequestLeaveLadder(eLAT_Die);

		if (IsClient())
		{
			SAFE_HUD_FUNC(GetRadar()->Reset());
			SAFE_HUD_FUNC(BreakHUD(2));
			SAFE_HUD_FUNC(OnSetActorItem(NULL, NULL));

			if (IItem* pItem = GetCurrentItem(false))
				pItem->Select(false);
		}
		// report normal death
		CALL_PLAYER_EVENT_LISTENERS(OnDeath(this, false));
		if (gEnv->bMultiplayer == false && IsClient())
			g_pGame->GetIGameFramework()->GetIGameplayRecorder()->Event(GetEntity(), eGE_Death);

		SendMusicLogicEvent(eMUSICLOGICEVENT_PLAYER_KILLED);
	}
	else if (IsClient())	//damageFX
	{
		if (m_health != oldHealth)
			m_merciHealthUpdated = true;

		if (m_health < oldHealth)
		{
			if (m_merciTimeStarted)
				m_merciTimeLastHit = gEnv->pTimer->GetFrameStartTime().GetSeconds();

			IMaterialEffects* pMaterialEffects = gEnv->pGame->GetIGameFramework()->GetIMaterialEffects();

			const float healthThrHi = g_pGameCVars->g_playerLowHealthThreshold * 1.25f;
			const float healthThrLow = g_pGameCVars->g_playerLowHealthThreshold;

			if (!g_pGameCVars->g_godMode && m_health < healthThrHi)
			{
				SMFXRunTimeEffectParams params;
				params.pos = GetEntity()->GetWorldPos();
				params.soundSemantic = eSoundSemantic_Player_Foley;
				if (m_health <= healthThrLow && oldHealth > healthThrLow)
				{
					IAIObject* pAI = GetEntity() ? GetEntity()->GetAI() : 0;
					if (pAI)
					{
						pAI->Event(AIEVENT_LOWHEALTH, 0);
					}

					/*TMFXEffectId id = pMaterialEffects->GetEffectIdByName("player_fx", "player_damage_2");
					TMFXEffectId id2 = pMaterialEffects->GetEffectIdByName("player_fx", "player_damage_1");
					pMaterialEffects->StopEffect(id);
					pMaterialEffects->StopEffect(id2);
					pMaterialEffects->ExecuteEffect(id, params);*/
				}
				/*else if(m_health <= healthThrHi && oldHealth > healthThrHi)
				{
					TMFXEffectId id = pMaterialEffects->GetEffectIdByName("player_fx", "player_damage_1");
					TMFXEffectId id2 = pMaterialEffects->GetEffectIdByName("player_fx", "player_damage_2");
					pMaterialEffects->StopEffect(id);
					pMaterialEffects->StopEffect(id2);
					pMaterialEffects->ExecuteEffect(id, params);
				}*/
			}
			SendMusicLogicEvent(eMUSICLOGICEVENT_PLAYER_WOUNDED);
		}
	}

	GetGameObject()->ChangedNetworkState(ASPECT_HEALTH);
}

void CPlayer::SerializeXML(XmlNodeRef& node, bool bLoading)
{
}

void CPlayer::SetAuthority(bool auth)
{
}

//------------------------------------------------------------------------
void CPlayer::Freeze(bool freeze)
{
	//CryLogAlways("%s::Freeze(%s) was: %s", GetEntity()->GetName(), freeze?"true":"false", m_stats.isFrozen?"true":"false");

	if (m_stats.isFrozen.Value() == freeze && !gEnv->pSystem->IsSerializingFile())
		return;

	SActorStats* pStats = GetActorStats();
	if (pStats)
		pStats->isFrozen = freeze;

	ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
	if (!pCharacter)
	{
		CryLogWarning("CPlayer::Freeze: no character instance");
		return;
	}

	if (freeze)
	{
		if (m_pAnimatedCharacter)
		{
			m_pAnimatedCharacter->GetAnimationGraphState()->Pause(freeze, eAGP_Freezing);
			UpdateAnimGraph(m_pAnimatedCharacter->GetAnimationGraphState());
		}

		SetFrozenAmount(1.f);

		if (GetEntity()->GetAI() && GetGameObject()->GetChannelId() == 0)
			GetEntity()->GetAI()->Event(AIEVENT_DISABLE, 0);

		IPhysicalEntity* pPhysicalEntity = GetEntity()->GetPhysics();
		assert(pPhysicalEntity);
		if (!pPhysicalEntity)
		{
			CryLogWarning("CPlayer::Freeze: no physical entity");
			return;
		}

		pe_status_dynamics dyn;
		if (pPhysicalEntity->GetStatus(&dyn) == 0)
			dyn.mass = 1.0f; // TODO: Should this be zero, or something?

		ISkeletonAnim* pSkeletonAnim = pCharacter->GetISkeletonAnim();
		ISkeletonPose* pSkeletonPose = pCharacter->GetISkeletonPose();
		pSkeletonPose->DestroyCharacterPhysics();

		bool zeroMass = m_stats.isOnLadder.Value() || (m_linkStats.GetLinkedVehicle() != 0);

		SEntityPhysicalizeParams params;
		params.nSlot = 0;
		params.mass = zeroMass ? 0.0f : dyn.mass;
		params.type = PE_RIGID;
		GetEntity()->Physicalize(params);

		pPhysicalEntity = GetEntity()->GetPhysics();

		//pSkeletonPose->BuildPhysicalEntity(pPhysicalEntity, params.mass, -1, 1);

		pe_params_flags flags;
		flags.flagsOR = pef_log_collisions;
		pPhysicalEntity->SetParams(&flags);

		if (m_stats.isOnLadder.Value())
		{
			pe_simulation_params sp;
			sp.gravity = {};
			sp.gravityFreefall = {};

			pPhysicalEntity->SetParams(&sp);
		}

		pe_action_awake awake;
		awake.bAwake = 1;

		pPhysicalEntity->Action(&awake);

		if (pPhysicalEntity)
		{
			pe_action_move actionMove;
			actionMove.dir = Vec3(0, 0, 0);
			pPhysicalEntity->Action(&actionMove);
		}

		// stop all layers
		for (int i = 0; i < 16; i++)
		{
			pSkeletonAnim->SetLayerUpdateMultiplier(i, 0);
			pSkeletonAnim->StopAnimationInLayer(i, 0.0f);
		}
		pCharacter->EnableStartAnimation(false);

		// frozen guys shouldn't blink
		pCharacter->EnableProceduralFacialAnimation(false);

		if (IsClient() || GetSpectatorTargetType() != SpectatorTargetType::NONE) //CryMP: Spec support
		{
			SAFE_SOUNDMOODS_FUNC(AddSoundMood(SOUNDMOOD_ENTER_FREEZE));
		}
	}
	else
	{
		SetFrozenAmount(0.f);

		if (GetEntity()->GetAI() && GetGameObject()->GetChannelId() == 0)
			GetEntity()->GetAI()->Event(AIEVENT_ENABLE, 0);

		// restart all layers
		for (int i = 0; i < 16; i++)
			pCharacter->GetISkeletonAnim()->SetLayerUpdateMultiplier(i, 1.0f);

		pCharacter->EnableStartAnimation(true);

		// start blinking again
		pCharacter->EnableProceduralFacialAnimation(true);

		if (IsClient() || GetSpectatorTargetType() != SpectatorTargetType::NONE) //CryMP: Spec support
		{
			SAFE_SOUNDMOODS_FUNC(AddSoundMood(SOUNDMOOD_LEAVE_FREEZE));
		}

		if (m_pAnimatedCharacter)
		{
			m_pAnimatedCharacter->GetAnimationGraphState()->Pause(freeze, eAGP_Freezing);
			UpdateAnimGraph(m_pAnimatedCharacter->GetAnimationGraphState());
		}
	}

	if (IVehicle* pVehicle = GetLinkedVehicle())
	{
		IVehicleSeat* pSeat = pVehicle->GetSeatForPassenger(GetEntityId());
		if (pSeat)
		{
			if (!freeze)
				pSeat->ForceAnimGraphInputs();

			if (pSeat->IsDriver())
			{
				SVehicleMovementEventParams params;
				params.fValue = freeze ? 1.0f : 0.0f;
				pVehicle->GetMovement()->OnEvent(IVehicleMovement::eVME_Freeze, params);
			}
		}
	}

	m_params.vLimitDir.zero();

	if (IsPlayer())
	{
		if (freeze)
			m_params.vLimitDir = m_viewQuat.GetColumn1();
		else if (CItem* pCurrentItem = static_cast<CItem*>(GetCurrentItem()))
		{
			if (pCurrentItem->IsMounted())
				pCurrentItem->ApplyViewLimit(GetEntityId(), true);
		}
	}

	if (m_pAnimatedCharacter)
	{
		SAnimatedCharacterParams params = m_pAnimatedCharacter->GetParams();

		if (freeze)
			params.flags &= ~eACF_EnableMovementProcessing;
		else
			params.flags |= eACF_EnableMovementProcessing;

		m_pAnimatedCharacter->SetParams(params);
	}

	if (!freeze)
	{
		if (m_stats.isExitingLadder && IsClient())
		{
			RequestLeaveLadder(eLAT_ReachedEnd);
		}
		else if (m_stats.isOnLadder.Value())
		{
			// HAX: this will make sure the input changes are noticed by the animation graph,
			// and the animations will be re-started...
			UpdateLadderAnimation(eLS_Exit, eLDIR_Stationary);
			m_pAnimatedCharacter->GetAnimationGraphState()->Update();
			UpdateLadderAnimation(eLS_Climb, eLDIR_Up);
		}
	}

	m_stats.followCharacterHead = (freeze ? 2 : 0);
}

float CPlayer::GetMassFactor() const
{
	//code regarding currentItem only
	EntityId itemId = GetInventory()->GetCurrentItem();
	if (itemId)
	{
		float mass = 0;
		if (CWeapon* weap = GetWeapon(itemId))
			mass = weap->GetParams().mass;
		else if (CItem* item = GetItem(itemId))
			mass = item->GetParams().mass;
		float massFactor = 1.0f - (mass / (m_params.maxGrabMass * GetActorStrength() * 1.75f));
		if (m_stats.inZeroG)
			massFactor += (1.0f - massFactor) * 0.5f;
		return massFactor;
	}
	return 1.0f;
}

bool	CPlayer::IsFiringProne() const
{
	if (!IsPlayer())
		return false;

	if (m_stance != STANCE_PRONE)
		return false;

	EntityId itemId = GetInventory()->GetCurrentItem();
	if (itemId)
	{
		if (CWeapon* weap = GetWeapon(itemId))
			return weap->IsFiring();
	}

	return false;
}

float CPlayer::GetFrozenAmount(bool stages/*=false*/) const
{
	if (stages && IsPlayer())
	{
		float steps = g_pGameCVars->cl_frozenSteps;

		// return the next step value
		return m_frozenAmount > 0 ? min(((int)(m_frozenAmount * steps)) + 1.f, steps) * 1.f / steps : 0;
	}

	return m_frozenAmount;
}

void CPlayer::SetAngles(const Ang3& angles)
{
	Matrix33 rot(Matrix33::CreateRotationXYZ(angles));
	CMovementRequest mr;
	mr.SetLookTarget(GetEntity()->GetWorldPos() + 20.0f * rot.GetColumn(1));
	m_pMovementController->RequestMovement(mr);
}

Ang3 CPlayer::GetAngles()
{
	if (IsClient() && GetLinkedVehicle())
		return Ang3(m_clientViewMatrix);

	return Ang3(m_viewQuatFinal.GetNormalized());
}

void CPlayer::AddAngularImpulse(const Ang3& angular, float deceleration, float duration)
{
	m_stats.angularImpulse = angular;
	m_stats.angularImpulseDeceleration = deceleration;
	m_stats.angularImpulseTimeMax = m_stats.angularImpulseTime = duration;
}

void CPlayer::SelectNextItem(int direction, bool keepHistory, const char* category)
{
	if (m_health && m_stats.animationControlled || ShouldSwim() || /*m_bSprinting || */m_stats.inFreefall.Value())
		return;

	COffHand* pOffHand = static_cast<COffHand*>(GetWeaponByClass(CItem::sOffHandClass));
	if (pOffHand && pOffHand->IsSelected())
	{
		//Grenade throw can be interrupted by switching weapons
		if ((pOffHand->GetOffHandState() == eOHS_HOLDING_GRENADE) && !category)
		{
			pOffHand->SetOffHandState(eOHS_INIT_STATE);
			pOffHand->SetResetTimer(0.25f); //Just in case...
			pOffHand->RequireUpdate(eIUS_General);
		}
		else
			return;
	}

	EntityId oldItemId = GetCurrentItemId();

	CActor::SelectNextItem(direction, keepHistory, category);

	if (GetCurrentItemId() && oldItemId != GetCurrentItemId())
		m_bSprinting = false; // force the weapon disabling code to be

	GetGameObject()->ChangedNetworkState(ASPECT_CURRENT_ITEM);
}

void CPlayer::HolsterItem(bool holster)
{
	CActor::HolsterItem(holster);

	GetGameObject()->ChangedNetworkState(ASPECT_CURRENT_ITEM);
}

void CPlayer::SelectLastItem(bool keepHistory, bool forceNext /* = false */)
{
	CActor::SelectLastItem(keepHistory, forceNext);

	GetGameObject()->ChangedNetworkState(ASPECT_CURRENT_ITEM);
}

void CPlayer::SelectItemByName(const char* name, bool keepHistory)
{
	CActor::SelectItemByName(name, keepHistory);

	GetGameObject()->ChangedNetworkState(ASPECT_CURRENT_ITEM);
}

void CPlayer::SelectItem(EntityId itemId, bool keepHistory)
{
	CActor::SelectItem(itemId, keepHistory);

	GetGameObject()->ChangedNetworkState(ASPECT_CURRENT_ITEM);
}

bool CPlayer::SetAspectProfile(EEntityAspects aspect, uint8 profile)
{
	uint8 currentphys = GetGameObject()->GetAspectProfile(eEA_Physics);
	if (aspect == eEA_Physics)
	{
		if (profile == eAP_Alive && currentphys == eAP_Sleep)
		{
			m_stats.isStandingUp = true;
			m_stats.isRagDoll = false;
		}

		//CryMP: Fix for spectator body interfering players
		if (gEnv->bMultiplayer)
		{
			if (!IsClient() && gEnv->bClient && !gEnv->bServer)
			{
				if (profile == eAP_Spectator)
				{
					GetEntity()->Hide(true);
					//CryLogAlways("netplayer goes spectating, hiding.");
				}
				else
				{
					GetEntity()->Hide(false);
					//CryLogAlways("netplayer goes into play, un-hiding.");
				}
			}
		}
	}

	bool res = CActor::SetAspectProfile(aspect, profile);

	if (aspect == eEA_Physics)
	{
		// transition frozen->linked: need to relink so animgraph and collider modes get updated
		if (profile == eAP_Linked && currentphys == eAP_Frozen)
			if (m_linkStats.linkID)
				LinkToVehicle(m_linkStats.linkID);
	}

	return res;
}

namespace
{
	// =========================================================================
	// Cached AutoTurret / AutoTurretAA hazard zones for AI avoidance
	// =========================================================================
	struct STurretHazard
	{
		Vec3 pos;
		int teamId;
		float avoidRadius;
	};

	std::vector<STurretHazard> g_turretHazards;
	std::string g_turretCacheLevel;
	float g_turretCacheTime = -100.0f;

	void RefreshTurretHazards(CGameRules* pGameRules, float now)
	{
		if (!gEnv->pEntitySystem || !gEnv->pGame || !gEnv->pGame->GetIGameFramework() || !pGameRules)
			return;

		const char* levelName = gEnv->pGame->GetIGameFramework()->GetLevelName();
		const std::string curLevel = levelName ? levelName : "";
		if (curLevel != g_turretCacheLevel)
		{
			g_turretCacheLevel = curLevel;
			g_turretHazards.clear();
			g_turretCacheTime = -100.0f;
		}

		if (now >= g_turretCacheTime && (now - g_turretCacheTime) < 1.0f)
			return;
		g_turretCacheTime = now;
		g_turretHazards.clear();

		IEntityClass* pTurretClass = gEnv->pEntitySystem->GetClassRegistry()->FindClass("AutoTurret");
		IEntityClass* pAAClass = gEnv->pEntitySystem->GetClassRegistry()->FindClass("AutoTurretAA");
		if (!pTurretClass && !pAAClass)
			return;

		IItemSystem* pItemSystem = gEnv->pGame->GetIGameFramework()->GetIItemSystem();
		IEntityItPtr pIt = gEnv->pEntitySystem->GetEntityIterator();
		while (IEntity* pEnt = pIt->Next())
		{
			IEntityClass* pCls = pEnt->GetClass();
			if (!pCls || (pCls != pTurretClass && pCls != pAAClass))
				continue;
			if (pEnt->IsHidden())
				continue;

			const EntityId eid = pEnt->GetId();
			const int team = pGameRules->GetTeam(eid);
			if (team <= 0)
				continue;

			if (pItemSystem)
			{
				if (IItem* pItem = pItemSystem->GetItem(eid))
				{
					if (static_cast<CItem*>(pItem)->IsDestroyed())
						continue;
				}
			}

			float radius = (pCls == pTurretClass) ? 55.0f : 42.0f;
			if (IScriptTable* pST = pEnt->GetScriptTable())
			{
				SmartScriptTable props;
				SmartScriptTable turretProps;
				if (pST->GetValue("Properties", props) && props->GetValue("GunTurret", turretProps))
				{
					float r = 0.0f;
					if (pCls == pTurretClass && turretProps->GetValue("MGRange", r) && r > 5.0f)
						radius = clamp_tpl(r + 8.0f, 35.0f, 80.0f);
					else if (pCls == pAAClass && turretProps->GetValue("RocketRange", r) && r > 5.0f)
						radius = clamp_tpl(r + 6.0f, 35.0f, 80.0f);
				}
			}

			g_turretHazards.push_back({ pEnt->GetWorldPos(), team, radius });
		}
	}

	float GetEnemyTurretPenalty(const Vec3& pos, int myTeam)
	{
		if (myTeam <= 0 || g_turretHazards.empty())
			return 0.0f;

		float penalty = 0.0f;
		for (const STurretHazard& th : g_turretHazards)
		{
			if (th.teamId == myTeam)
				continue;
			const float dx = pos.x - th.pos.x;
			const float dy = pos.y - th.pos.y;
			const float distSq = dx * dx + dy * dy;
			const float rSq = th.avoidRadius * th.avoidRadius;
			if (distSq < rSq)
			{
				const float innerSq = rSq * 0.42f;
				penalty += (distSq < innerSq) ? 65.0f : 28.0f;
			}
		}
		return penalty;
	}

	bool IsPointGuardedByEnemyTurret(const Vec3& pos, int myTeam)
	{
		if (myTeam <= 0)
			return false;
		for (const STurretHazard& th : g_turretHazards)
		{
			if (th.teamId == myTeam)
				continue;
			const float dx = pos.x - th.pos.x;
			const float dy = pos.y - th.pos.y;
			if (dx * dx + dy * dy < th.avoidRadius * th.avoidRadius)
				return true;
		}
		return false;
	}

	Vec3 ApplyTurretAvoidance(const Vec3& myPos, const Vec3& moveDir, int myTeam)
	{
		if (myTeam <= 0 || g_turretHazards.empty())
			return moveDir;

		Vec3 outDir = moveDir;
		Vec3 fleeVec(0.0f, 0.0f, 0.0f);
		bool insideHazard = false;

		for (const STurretHazard& th : g_turretHazards)
		{
			if (th.teamId == myTeam)
				continue;
			Vec3 away = myPos - th.pos;
			away.z = 0.0f;
			const float dist = away.GetLength();
			if (dist < 0.05f)
				away.Set(1.0f, 0.0f, 0.0f);
			else
				away /= dist;

			if (dist < th.avoidRadius)
			{
				// Actively push away from enemy turret kill zone
				const float urgency = 1.0f + (th.avoidRadius - dist) / th.avoidRadius;
				fleeVec += away * urgency;
				insideHazard = true;
			}
			else if (dist < th.avoidRadius + 10.0f && outDir.len2() > 0.01f)
			{
				// Just outside perimeter: prevent steering inward toward the turret
				const float toward = outDir.Dot(-away);
				if (toward > 0.0f)
					outDir += away * (toward + 0.15f);
			}
		}

		if (insideHazard && fleeVec.len2() > 0.01f)
		{
			fleeVec.Normalize();
			// Blend lightly with intended direction so bot skirts around instead of stopping
			if (outDir.len2() > 0.01f)
				outDir = (fleeVec * 1.6f + outDir * 0.4f).GetNormalizedSafe(fleeVec);
			else
				outDir = fleeVec;
		}
		else if (outDir.len2() > 0.01f)
		{
			outDir.Normalize();
		}

		return outDir;
	}

	// =========================================================================
	// Cached road sector AABBs (eERType_RoadObject_NEW) and reconstructed
	// tunnel road floor triangles from `roundtunnel` brushes (eERType_Brush)
	// =========================================================================
	struct SRoadBox
	{
		float minX, minY, maxX, maxY;
	};

	struct STunnelTri
	{
		float ax, ay, bx, by, cx, cy;
		float minX, minY, maxX, maxY;
		float minZ, maxZ;
	};

	struct STunnelBrush
	{
		float minX, minY, maxX, maxY;
		float minZ, maxZ;
		std::vector<STunnelTri> floorTris;
	};

	std::vector<SRoadBox> g_roadBoxes;
	std::vector<STunnelBrush> g_tunnelBrushes;
	std::vector<STunnelBrush> g_bridgeBrushes;
	std::string g_roadCacheLevel;

	bool ContainsCaseInsensitive(const char* haystack, const char* needle)
	{
		if (!haystack || !needle || !needle[0])
			return false;
		for (const char* h = haystack; *h; ++h)
		{
			const char* hp = h;
			const char* np = needle;
			while (*hp && *np)
			{
				char hc = (*hp >= 'A' && *hp <= 'Z') ? static_cast<char>(*hp + 32) : *hp;
				char nc = (*np >= 'A' && *np <= 'Z') ? static_cast<char>(*np + 32) : *np;
				if (hc != nc)
					break;
				++hp;
				++np;
			}
			if (!*np)
				return true;
		}
		return false;
	}

	void AddTunnelTri(STunnelBrush& tb, const Vec3& w0, const Vec3& w1, const Vec3& w2)
	{
		STunnelTri tri;
		tri.ax = w0.x; tri.ay = w0.y;
		tri.bx = w1.x; tri.by = w1.y;
		tri.cx = w2.x; tri.cy = w2.y;
		tri.minX = min(w0.x, min(w1.x, w2.x));
		tri.minY = min(w0.y, min(w1.y, w2.y));
		tri.maxX = max(w0.x, max(w1.x, w2.x));
		tri.maxY = max(w0.y, max(w1.y, w2.y));
		tri.minZ = min(w0.z, min(w1.z, w2.z));
		tri.maxZ = max(w0.z, max(w1.z, w2.z));

		if (tb.floorTris.empty())
		{
			tb.minX = tri.minX; tb.minY = tri.minY;
			tb.maxX = tri.maxX; tb.maxY = tri.maxY;
			tb.minZ = tri.minZ; tb.maxZ = tri.maxZ;
		}
		else
		{
			tb.minX = min(tb.minX, tri.minX); tb.minY = min(tb.minY, tri.minY);
			tb.maxX = max(tb.maxX, tri.maxX); tb.maxY = max(tb.maxY, tri.maxY);
			tb.minZ = min(tb.minZ, tri.minZ); tb.maxZ = max(tb.maxZ, tri.maxZ);
		}
		tb.floorTris.push_back(tri);
	}

	float PointToSegDistSq2D(float px, float py, float ax, float ay, float bx, float by)
	{
		const float abx = bx - ax;
		const float aby = by - ay;
		const float lenSq = abx * abx + aby * aby;
		if (lenSq < 1e-6f)
		{
			const float dx = px - ax;
			const float dy = py - ay;
			return dx * dx + dy * dy;
		}
		const float t = clamp_tpl(((px - ax) * abx + (py - ay) * aby) / lenSq, 0.0f, 1.0f);
		const float cx = ax + abx * t;
		const float cy = ay + aby * t;
		const float dx = px - cx;
		const float dy = py - cy;
		return dx * dx + dy * dy;
	}

	float PointToTriDistSq2D(float px, float py, const STunnelTri& tri)
	{
		const float d1 = (px - tri.bx) * (tri.ay - tri.by) - (tri.ax - tri.bx) * (py - tri.by);
		const float d2 = (px - tri.cx) * (tri.by - tri.cy) - (tri.bx - tri.cx) * (py - tri.cy);
		const float d3 = (px - tri.ax) * (tri.cy - tri.ay) - (tri.cx - tri.ax) * (py - tri.ay);
		const bool hasNeg = (d1 < 0.0f) || (d2 < 0.0f) || (d3 < 0.0f);
		const bool hasPos = (d1 > 0.0f) || (d2 > 0.0f) || (d3 > 0.0f);
		if (!(hasNeg && hasPos))
			return 0.0f;

		const float e1 = PointToSegDistSq2D(px, py, tri.ax, tri.ay, tri.bx, tri.by);
		const float e2 = PointToSegDistSq2D(px, py, tri.bx, tri.by, tri.cx, tri.cy);
		const float e3 = PointToSegDistSq2D(px, py, tri.cx, tri.cy, tri.ax, tri.ay);
		return min(e1, min(e2, e3));
	}

	void ExtractRoadBrushFloor(IRenderNode* pNode, STunnelBrush& outBrush, bool isBridge)
	{
		outBrush.floorTris.clear();
		if (!pNode)
			return;

		Matrix34 mat;
		mat.SetIdentity();
		IStatObj* pStatObj = pNode->GetEntityStatObj(0, 0, &mat);
		if (!pStatObj)
			return;

		const AABB wsBB = pNode->GetBBox();
		if (wsBB.IsReset())
			return;
		// Tunnels: keep lower 45% to exclude roof. Bridges: keep full vertical span (deck may sit at top/middle above trusses).
		const float floorCutoffZ = wsBB.min.z + (wsBB.max.z - wsBB.min.z) * 0.45f;
		const float minCrossLen = isBridge ? 0.5f : 0.2f; // area >= 0.25 m^2 for bridges (filters thin trusses), 0.1 m^2 for tunnels

		// Primary: extract exact drivable floor/deck triangles from physics mesh (works for straight, curved & sloped geometry)
		phys_geometry* pPhysGeom = pStatObj->GetPhysGeom(0);
		if (pPhysGeom && pPhysGeom->pGeom && pPhysGeom->pGeom->GetType() == GEOM_TRIMESH)
		{
			const mesh_data* pMesh = static_cast<const mesh_data*>(pPhysGeom->pGeom->GetData());
			if (pMesh && pMesh->pVertices && pMesh->pIndices && pMesh->nTris > 0)
			{
				for (int pass = 0; pass < 2 && outBrush.floorTris.empty(); ++pass)
				{
					const bool allowFlipped = (pass == 1);
					for (int t = 0; t < pMesh->nTris; ++t)
					{
						const int i0 = pMesh->pIndices[t * 3 + 0];
						const int i1 = pMesh->pIndices[t * 3 + 1];
						const int i2 = pMesh->pIndices[t * 3 + 2];
						if (i0 < 0 || i1 < 0 || i2 < 0 || i0 >= pMesh->nVertices || i1 >= pMesh->nVertices || i2 >= pMesh->nVertices)
							continue;

						const Vec3 w0 = mat.TransformPoint(pMesh->pVertices[i0]);
						const Vec3 w1 = mat.TransformPoint(pMesh->pVertices[i1]);
						const Vec3 w2 = mat.TransformPoint(pMesh->pVertices[i2]);

						if (!isBridge)
						{
							const float triCenterZ = (w0.z + w1.z + w2.z) * (1.0f / 3.0f);
							if (triCenterZ > floorCutoffZ)
								continue;
						}

						const Vec3 cross = (w1 - w0).Cross(w2 - w0);
						const float len = cross.GetLength();
						if (len < minCrossLen)
							continue;

						const float nz = cross.z / len;
						if (allowFlipped ? (fabsf(nz) > 0.65f) : (nz > 0.65f))
						{
							AddTunnelTri(outBrush, w0, w1, w2);
						}
					}
				}
			}
		}

		// Fallback: reconstruct oriented floor/deck quad from local AABB + world matrix (pos, rotation, scale)
		if (outBrush.floorTris.empty())
		{
			const Vec3 bMin = pStatObj->GetBoxMin();
			const Vec3 bMax = pStatObj->GetBoxMax();
			const float extX = fabsf(bMax.x - bMin.x);
			const float extY = fabsf(bMax.y - bMin.y);
			const float floorZ = bMin.z + (bMax.z - bMin.z) * (isBridge ? 0.85f : 0.15f);

			// Trim the narrow width axis slightly so bots stay centered between walls/railings
			const float cx = (bMin.x + bMax.x) * 0.5f;
			const float cy = (bMin.y + bMax.y) * 0.5f;
			const float hx = (extX >= extY) ? (extX * 0.5f) : (extX * 0.35f);
			const float hy = (extY > extX) ? (extY * 0.5f) : (extY * 0.35f);

			const Vec3 c0 = mat.TransformPoint(Vec3(cx - hx, cy - hy, floorZ));
			const Vec3 c1 = mat.TransformPoint(Vec3(cx + hx, cy - hy, floorZ));
			const Vec3 c2 = mat.TransformPoint(Vec3(cx + hx, cy + hy, floorZ));
			const Vec3 c3 = mat.TransformPoint(Vec3(cx - hx, cy + hy, floorZ));
			AddTunnelTri(outBrush, c0, c1, c2);
			AddTunnelTri(outBrush, c0, c2, c3);
		}
	}

	bool HasRoadNetwork()
	{
		return !g_roadBoxes.empty() || !g_tunnelBrushes.empty() || !g_bridgeBrushes.empty();
	}

	void RefreshRoadCache()
	{
		if (!gEnv->p3DEngine || !gEnv->pGame || !gEnv->pGame->GetIGameFramework())
			return;

		const char* levelName = gEnv->pGame->GetIGameFramework()->GetLevelName();
		const std::string curLevel = levelName ? levelName : "";
		if (curLevel == g_roadCacheLevel && !curLevel.empty())
			return;

		g_roadCacheLevel = curLevel;
		g_roadBoxes.clear();
		g_tunnelBrushes.clear();
		g_bridgeBrushes.clear();

		// 1. Standard terrain-projected road sectors
		const uint32 roadCount = gEnv->p3DEngine->GetObjectsByType(eERType_RoadObject_NEW, nullptr);
		if (roadCount > 0)
		{
			std::vector<IRenderNode*> nodes(roadCount, nullptr);
			gEnv->p3DEngine->GetObjectsByType(eERType_RoadObject_NEW, nodes.data());

			g_roadBoxes.reserve(roadCount);
			for (IRenderNode* pNode : nodes)
			{
				if (!pNode)
					continue;
				const AABB bb = pNode->GetBBox();
				if (bb.IsReset())
					continue;
				g_roadBoxes.push_back({ bb.min.x, bb.min.y, bb.max.x, bb.max.y });
			}
		}

		// 2. Reconstruct tunnel floors (`roundtunnel` below terrain) and bridge decks (`bridge` >= 1.5m above terrain)
		size_t totalTunnelTris = 0;
		size_t totalBridgeTris = 0;
		const uint32 brushCount = gEnv->p3DEngine->GetObjectsByType(eERType_Brush, nullptr);
		if (brushCount > 0)
		{
			std::vector<IRenderNode*> brushes(brushCount, nullptr);
			gEnv->p3DEngine->GetObjectsByType(eERType_Brush, brushes.data());

			for (IRenderNode* pNode : brushes)
			{
				if (!pNode)
					continue;
				Matrix34 mat;
				IStatObj* pStatObj = pNode->GetEntityStatObj(0, 0, &mat);
				const char* pName = pNode->GetName();
				const char* pPath = pStatObj ? pStatObj->GetFilePath() : nullptr;
				const char* pGeo = pStatObj ? pStatObj->GetGeoName() : nullptr;

				const bool matchTunnel = ContainsCaseInsensitive(pName, "roundtunnel") ||
					ContainsCaseInsensitive(pPath, "roundtunnel") ||
					ContainsCaseInsensitive(pGeo, "roundtunnel");
				const bool matchBridge = !matchTunnel && (
					ContainsCaseInsensitive(pName, "bridge") ||
					ContainsCaseInsensitive(pPath, "bridge") ||
					ContainsCaseInsensitive(pGeo, "bridge"));
				if (!matchTunnel && !matchBridge)
					continue;

				const AABB wsBB = pNode->GetBBox();
				if (wsBB.IsReset())
					continue;
				const Vec3 bbCenter = wsBB.GetCenter();
				const float terrainZ = gEnv->p3DEngine->GetTerrainElevation(bbCenter.x, bbCenter.y);

				if (matchTunnel && bbCenter.z < terrainZ)
				{
					STunnelBrush tb;
					ExtractRoadBrushFloor(pNode, tb, false);
					if (!tb.floorTris.empty())
					{
						totalTunnelTris += tb.floorTris.size();
						g_tunnelBrushes.push_back(std::move(tb));
					}
				}
				else if (matchBridge && bbCenter.z >= terrainZ + 1.5f)
				{
					STunnelBrush bb;
					ExtractRoadBrushFloor(pNode, bb, true);
					if (!bb.floorTris.empty())
					{
						totalBridgeTris += bb.floorTris.size();
						g_bridgeBrushes.push_back(std::move(bb));
					}
				}
			}
		}

		CryLogAlways("$3[CryMP] AI road cache (%s): %u road sectors, %u roundtunnel brushes (%u tris), %u bridge brushes (%u tris).",
			curLevel.c_str(),
			static_cast<unsigned int>(g_roadBoxes.size()),
			static_cast<unsigned int>(g_tunnelBrushes.size()),
			static_cast<unsigned int>(totalTunnelTris),
			static_cast<unsigned int>(g_bridgeBrushes.size()),
			static_cast<unsigned int>(totalBridgeTris));
	}

	bool IsPointOnBrushList(const std::vector<STunnelBrush>& list, float x, float y, float z, bool checkZ, float margin)
	{
		const float marginSq = margin * margin;
		for (const STunnelBrush& tb : list)
		{
			if (x < tb.minX - margin || x > tb.maxX + margin ||
				y < tb.minY - margin || y > tb.maxY + margin)
				continue;
			if (checkZ && (z < tb.minZ - 2.5f || z > tb.maxZ + 4.0f))
				continue;

			for (const STunnelTri& tri : tb.floorTris)
			{
				if (x < tri.minX - margin || x > tri.maxX + margin ||
					y < tri.minY - margin || y > tri.maxY + margin)
					continue;
				if (checkZ && (z < tri.minZ - 2.5f || z > tri.maxZ + 4.0f))
					continue;
				if (PointToTriDistSq2D(x, y, tri) <= marginSq)
					return true;
			}
		}
		return false;
	}

	bool IsPointOnRoadAt(float x, float y, float z, float roadMargin, float brushMargin)
	{
		for (const SRoadBox& rb : g_roadBoxes)
		{
			if (x >= rb.minX - roadMargin && x <= rb.maxX + roadMargin &&
				y >= rb.minY - roadMargin && y <= rb.maxY + roadMargin)
				return true;
		}
		if (!g_tunnelBrushes.empty() && IsPointOnBrushList(g_tunnelBrushes, x, y, z, true, brushMargin))
			return true;
		if (!g_bridgeBrushes.empty() && IsPointOnBrushList(g_bridgeBrushes, x, y, z, true, brushMargin))
			return true;
		return false;
	}

	bool IsPointOnRoad(float x, float y, float margin)
	{
		for (const SRoadBox& rb : g_roadBoxes)
		{
			if (x >= rb.minX - margin && x <= rb.maxX + margin &&
				y >= rb.minY - margin && y <= rb.maxY + margin)
				return true;
		}
		const float bm = min(margin, 2.0f);
		if (!g_tunnelBrushes.empty() && IsPointOnBrushList(g_tunnelBrushes, x, y, 0.0f, false, bm))
			return true;
		if (!g_bridgeBrushes.empty() && IsPointOnBrushList(g_bridgeBrushes, x, y, 0.0f, false, bm))
			return true;
		return false;
	}

	// Tunnel detection: bot/vehicle is underneath terrain height (with small jitter tolerance)
	bool IsPosInTunnel(const Vec3& pos)
	{
		if (!gEnv->p3DEngine)
			return false;
		const float terrainZ = gEnv->p3DEngine->GetTerrainElevation(pos.x, pos.y);
		return (pos.z < terrainZ - 0.5f);
	}

	// Probes physical ground/tunnel-floor/bridge height straight down near refZ (handles terrain holes & tunnels)
	bool SamplePhysicalFloorZ(float x, float y, float refZ, IPhysicalEntity* pSkip, float& outZ)
	{
		if (!gEnv->pPhysicalWorld)
			return false;
		const unsigned int objFlags = ent_static | ent_rigid | ent_sleeping_rigid | ent_terrain;
		const int rayFlags = (geom_colltype_player << rwi_colltype_bit) | rwi_stop_at_pierceable | rwi_ignore_noncolliding;
		IPhysicalEntity** ppSkip = pSkip ? &pSkip : nullptr;
		const int nSkip = pSkip ? 1 : 0;

		ray_hit hit;
		const Vec3 start(x, y, refZ + 2.5f);
		const Vec3 dir(0.0f, 0.0f, -6.0f);
		if (gEnv->pPhysicalWorld->RayWorldIntersection(start, dir, objFlags, rayFlags, &hit, 1, ppSkip, nSkip) != 0)
		{
			outZ = hit.pt.z;
			return true;
		}
		return false;
	}

	bool IsEdgeClear(const Vec3& fromPos, const Vec3& toPos, float halfWidth, float maxUpSlope, float maxDropSlope, IPhysicalEntity* pSkip, Vec3* pOutHitNormal = nullptr, float* pOutHitDist = nullptr)
	{
		if (pOutHitNormal)
			pOutHitNormal->zero();
		if (pOutHitDist)
			*pOutHitDist = 1e30f;

		Vec3 delta = toPos - fromPos;
		delta.z = 0.0f;
		const float edgeLen = delta.GetLength();
		if (edgeLen < 0.05f)
			return true;

		const Vec3 dir = delta / edgeLen;
		const Vec3 side(-dir.y, dir.x, 0.0f);

		float z0 = fromPos.z;
		float z1 = toPos.z;
		const bool inTunnel = IsPosInTunnel(fromPos);
		const bool toOnRoad = IsPointOnRoad(toPos.x, toPos.y, 2.5f);
		const Vec3 midPt = (fromPos + toPos) * 0.5f;
		const bool midOnRoad = IsPointOnRoad(midPt.x, midPt.y, 2.5f);

		float physZ0 = 0.0f, physZ1 = 0.0f;
		const bool hasPhys0 = SamplePhysicalFloorZ(fromPos.x, fromPos.y, fromPos.z, pSkip, physZ0);
		const bool hasPhys1 = SamplePhysicalFloorZ(toPos.x, toPos.y, hasPhys0 ? physZ0 : fromPos.z, pSkip, physZ1);

		if (inTunnel || (toOnRoad && hasPhys1))
		{
			// Inside tunnels or over bridges, always trust the physical road/floor surface instead of terrain height/roof
			z0 = hasPhys0 ? physZ0 : fromPos.z;
			z1 = hasPhys1 ? physZ1 : z0;
			const float surfSlope = (z1 - z0) / edgeLen;
			if (surfSlope > maxUpSlope || surfSlope < -maxDropSlope)
				return false;
		}
		else if (I3DEngine* pEngine = gEnv->p3DEngine)
		{
			const float hFrom = pEngine->GetTerrainElevation(fromPos.x, fromPos.y);
			const float hTo = pEngine->GetTerrainElevation(toPos.x, toPos.y);
			const float hMid = pEngine->GetTerrainElevation(midPt.x, midPt.y);

			// If physical floor differs from terrain (tunnel/bridge/indoor floor), prefer the physical floor
			const bool usePhysSurface = (hasPhys0 && hasPhys1 && (fabsf(hFrom - physZ0) > 2.5f || fabsf(hTo - physZ1) > 2.5f));
			if (usePhysSurface)
			{
				z0 = physZ0;
				z1 = physZ1;
				const float surfSlope = (z1 - z0) / edgeLen;
				if (surfSlope > maxUpSlope || surfSlope < -maxDropSlope)
					return false;
			}
			else
			{
				if (!midOnRoad && !toOnRoad)
				{
					const float waterTo = pEngine->GetWaterLevel(&toPos);
					const float waterMid = pEngine->GetWaterLevel(&midPt);
					if (hTo < waterTo - 0.65f || hMid < waterMid - 0.65f)
						return false;
				}

				const float upSlope1 = (hMid - hFrom) / (edgeLen * 0.5f);
				const float upSlope2 = (hTo - hMid) / (edgeLen * 0.5f);
				const float upSlopeFull = (hTo - hFrom) / edgeLen;
				if (upSlope1 > maxUpSlope || upSlope2 > maxUpSlope || upSlopeFull > maxUpSlope)
					return false;
				if (upSlope1 < -maxDropSlope || upSlope2 < -maxDropSlope || upSlopeFull < -maxDropSlope)
					return false;

				z0 = max(fromPos.z, hFrom);
				z1 = max(toPos.z, hTo);
			}
		}
		const unsigned int objFlags = ent_static | ent_rigid | ent_sleeping_rigid | ent_terrain;
		// Match CryEngine 2 player movement collision flags (ignores foliage/triggers/ray-only proxies)
		const int rayFlags = (geom_colltype_player << rwi_colltype_bit) | rwi_stop_at_pierceable | rwi_ignore_noncolliding;
		IPhysicalEntity** ppSkip = pSkip ? &pSkip : nullptr;
		const int nSkip = pSkip ? 1 : 0;

		ray_hit hit;
		auto rayBlocked = [&](const Vec3& a, const Vec3& b) -> bool
		{
			if (gEnv->pPhysicalWorld->RayWorldIntersection(a, b - a, objFlags, rayFlags, &hit, 1, ppSkip, nSkip) != 0)
			{
				if (pOutHitNormal)
				{
					Vec3 n(hit.n.x, hit.n.y, 0.0f);
					if (n.len2() > 0.001f)
						n.Normalize();
					*pOutHitNormal = n;
				}
				if (pOutHitDist)
					*pOutHitDist = hit.dist;
				return true;
			}
			return false;
		};

		// Low shin height (catches low concrete barriers, curbs, fallen obstacles)
		if (rayBlocked(Vec3(fromPos.x, fromPos.y, z0 + 0.35f), Vec3(toPos.x, toPos.y, z1 + 0.35f)))
			return false;

		// Knee height (catches fences, crates, barriers, rocks)
		if (rayBlocked(Vec3(fromPos.x, fromPos.y, z0 + 0.65f), Vec3(toPos.x, toPos.y, z1 + 0.65f)))
			return false;

		// Waist/chest height (catches walls, brushes, buildings, parked vehicles)
		if (rayBlocked(Vec3(fromPos.x, fromPos.y, z0 + 1.15f), Vec3(toPos.x, toPos.y, z1 + 1.15f)))
			return false;

		// Head height (catches low overhangs/door lintels)
		if (rayBlocked(Vec3(fromPos.x, fromPos.y, z0 + 1.65f), Vec3(toPos.x, toPos.y, z1 + 1.65f)))
			return false;

		// Shoulder-width sweeps at waist height so bots don't clip brush corners
		if (halfWidth > 0.05f)
		{
			const Vec3 off = side * halfWidth;
			if (rayBlocked(Vec3(fromPos.x + off.x, fromPos.y + off.y, z0 + 1.05f), Vec3(toPos.x + off.x, toPos.y + off.y, z1 + 1.05f)))
				return false;
			if (rayBlocked(Vec3(fromPos.x - off.x, fromPos.y - off.y, z0 + 1.05f), Vec3(toPos.x - off.x, toPos.y - off.y, z1 + 1.05f)))
				return false;
		}

		return true;
	}

	bool IsDirectionWalkable(const Vec3& fromPos, const Vec3& dir, float probeDist, float halfWidth, float maxUpSlope, float maxDropSlope, IPhysicalEntity* pSkip)
	{
		return IsEdgeClear(fromPos, fromPos + dir * probeDist, halfWidth, maxUpSlope, maxDropSlope, pSkip);
	}

	// Pick the clearest open escape direction around 360 deg (biasing toward preferredDir, and strictly preferring roads in tunnels)
	Vec3 FindClearestEscapeDir(const Vec3& fromPos, const Vec3& preferredDir, float maxUpSlope, float maxDropSlope, float preferSign, IPhysicalEntity* pSkip)
	{
		Vec3 bestDir(-preferredDir.y * preferSign, preferredDir.x * preferSign, 0.0f);
		if (bestDir.len2() < 0.01f)
			bestDir.Set(1.0f, 0.0f, 0.0f);
		float bestScore = -1e30f;

		const bool inTunnel = IsPosInTunnel(fromPos) && HasRoadNetwork();
		const float tunnelRoadMargin = 4.5f;
		const float tunnelBrushMargin = 1.5f;

		const int kDirs = 12;
		const float kStep = 6.2831853f / static_cast<float>(kDirs);
		for (int i = 0; i < kDirs; ++i)
		{
			const float ang = static_cast<float>(i) * kStep;
			const Vec3 d(cosf(ang), sinf(ang), 0.0f);
			float hitDist = 8.0f;
			Vec3 hitN(0.0f, 0.0f, 0.0f);
			const Vec3 endPt = fromPos + d * 8.0f;
			const bool clear = IsEdgeClear(fromPos, endPt, 0.35f, maxUpSlope, maxDropSlope, pSkip, &hitN, &hitDist);
			const float distVal = clear ? 8.0f : min(hitDist, 8.0f);
			const float align = (preferredDir.len2() > 0.01f) ? d.Dot(preferredDir) : 0.0f;
			float score = distVal + align * 1.2f;
			if (inTunnel)
			{
				const Vec3 midPt = fromPos + d * 4.0f;
				if (IsPointOnRoadAt(endPt.x, endPt.y, fromPos.z, tunnelRoadMargin, tunnelBrushMargin) &&
					IsPointOnRoadAt(midPt.x, midPt.y, fromPos.z, tunnelRoadMargin, tunnelBrushMargin))
					score += 12.0f;
				else if (IsPointOnRoadAt(midPt.x, midPt.y, fromPos.z, tunnelRoadMargin, tunnelBrushMargin))
					score += 6.0f;
			}
			if (score > bestScore)
			{
				bestScore = score;
				bestDir = d;
			}
		}

		return bestDir.GetNormalizedSafe(Vec3(1.0f, 0.0f, 0.0f));
	}

	Vec3 SteerAroundObstaclesAndSlopes(const Vec3& fromPos, const Vec3& desiredDir, float probeDist, float halfWidth, float maxUpSlope, float maxDropSlope, float preferSign, IPhysicalEntity* pSkip, bool* pbBlocked, Vec3* pOutWallNormal = nullptr)
	{
		if (pbBlocked)
			*pbBlocked = false;
		if (pOutWallNormal)
			pOutWallNormal->zero();

		if (desiredDir.len2() < 0.01f)
			return desiredDir;

		const bool inTunnel = IsPosInTunnel(fromPos) && HasRoadNetwork();
		const float roadMargin = 4.5f;
		const float tunnelMargin = 1.5f;
		auto onRoadIfTunnel = [&](const Vec3& dir, float dist) -> bool
		{
			if (!inTunnel)
				return true;
			const Vec3 pt = fromPos + dir * dist;
			return IsPointOnRoadAt(pt.x, pt.y, fromPos.z, roadMargin, tunnelMargin);
		};

		Vec3 hitNormal(0.0f, 0.0f, 0.0f);
		float hitDist = probeDist;
		if (onRoadIfTunnel(desiredDir, probeDist) &&
			IsEdgeClear(fromPos, fromPos + desiredDir * probeDist, halfWidth, maxUpSlope, maxDropSlope, pSkip, &hitNormal, &hitDist))
			return desiredDir;

		if (pbBlocked)
			*pbBlocked = true;
		if (pOutWallNormal)
			*pOutWallNormal = hitNormal;

		// If we hit a wall with a valid normal, prefer sliding parallel along the wall (staying on road inside tunnels)
		if (hitNormal.len2() > 0.01f)
		{
			const Vec3 t1(-hitNormal.y, hitNormal.x, 0.0f);
			const Vec3 t2(hitNormal.y, -hitNormal.x, 0.0f);
			const bool preferT1 = (t1.Dot(desiredDir) * preferSign >= t2.Dot(desiredDir) * preferSign);
			const Vec3 firstT = ((preferT1 ? t1 : t2) + hitNormal * 0.35f).GetNormalizedSafe(hitNormal);
			const Vec3 secondT = ((preferT1 ? t2 : t1) + hitNormal * 0.35f).GetNormalizedSafe(hitNormal);

			if (onRoadIfTunnel(firstT, 2.4f) && IsDirectionWalkable(fromPos, firstT, 2.4f, halfWidth * 0.8f, maxUpSlope, maxDropSlope, pSkip))
				return firstT;
			if (onRoadIfTunnel(secondT, 2.4f) && IsDirectionWalkable(fromPos, secondT, 2.4f, halfWidth * 0.8f, maxUpSlope, maxDropSlope, pSkip))
				return secondT;
			if (IsDirectionWalkable(fromPos, firstT, 2.4f, halfWidth * 0.8f, maxUpSlope, maxDropSlope, pSkip))
				return firstT;
			if (IsDirectionWalkable(fromPos, secondT, 2.4f, halfWidth * 0.8f, maxUpSlope, maxDropSlope, pSkip))
				return secondT;
			if (IsDirectionWalkable(fromPos, firstT, 1.4f, 0.2f, maxUpSlope, maxDropSlope, pSkip))
				return firstT;
			if (IsDirectionWalkable(fromPos, secondT, 1.4f, 0.2f, maxUpSlope, maxDropSlope, pSkip))
				return secondT;
		}

		// Fan out across wider angles (prefer on-road directions when inside a tunnel)
		static const float kAnglesRad[] = { 0.52f, 1.05f, 1.57f, 2.09f, 2.62f }; // 30, 60, 90, 120, 150 deg
		const float passDists[2] = { probeDist, 1.5f };
		for (int roadPass = inTunnel ? 0 : 1; roadPass < 2; ++roadPass)
		{
			const bool requireRoad = (roadPass == 0);
			for (int p = 0; p < 2; ++p)
			{
				const float passDist = passDists[p];
				const float passHalfW = (passDist < 2.0f) ? 0.2f : (halfWidth * 0.85f);
				for (float ang : kAnglesRad)
				{
					const float s = sinf(ang);
					const float c = cosf(ang);
					const Vec3 d1(desiredDir.x * c - desiredDir.y * s * preferSign, desiredDir.x * s * preferSign + desiredDir.y * c, 0.0f);
					const Vec3 d2(desiredDir.x * c + desiredDir.y * s * preferSign, -desiredDir.x * s * preferSign + desiredDir.y * c, 0.0f);

					if ((!requireRoad || onRoadIfTunnel(d1, passDist)) && IsDirectionWalkable(fromPos, d1, passDist, passHalfW, maxUpSlope, maxDropSlope, pSkip))
						return d1;
					if ((!requireRoad || onRoadIfTunnel(d2, passDist)) && IsDirectionWalkable(fromPos, d2, passDist, passHalfW, maxUpSlope, maxDropSlope, pSkip))
						return d2;
				}
			}
		}

		// Truly boxed in: escape along the clearest ray around 360 deg (away from wall normal if known)
		const Vec3 bias = (hitNormal.len2() > 0.01f) ? hitNormal : Vec3(-desiredDir.y * preferSign, desiredDir.x * preferSign, 0.0f);
		return FindClearestEscapeDir(fromPos, bias, maxUpSlope, maxDropSlope, preferSign, pSkip);
	}

	float GetAIMaxUpSlope()
	{
		const float angleDeg = g_pGameCVars ? clamp_tpl(g_pGameCVars->mp_aiMaxSteepAngle, 1.0f, 85.0f) : 20.0f;
		return tanf(DEG2RAD(angleDeg));
	}

	// Fast receding-horizon 2D A* pathfinder using live terrain slope + player-colliding wall checks
	// + enemy turret avoidance + speed-weighted road network (normal paths = speed 1, roads = roadSpeed)
	void BuildLocalAIPath(const Vec3& startPos, const Vec3& goalPos, int myTeam, float roadSpeed, bool isVehicle, IPhysicalEntity* pSkip, std::vector<Vec3>& outPath)
	{
		outPath.clear();
		RefreshRoadCache();

		Vec3 toGoal = goalPos - startPos;
		toGoal.z = 0.0f;
		const float goalDist = toGoal.GetLength();

		const float effectiveRoadSpeed = max(roadSpeed, 0.1f);
		const float maxPathSpeed = max(1.0f, effectiveRoadSpeed);
		const bool inTunnel = IsPosInTunnel(startPos);
		const bool restrictToRoads = inTunnel && HasRoadNetwork();
		const float roadMargin = isVehicle ? (inTunnel ? 5.5f : 4.0f) : (inTunnel ? 4.5f : 3.0f);
		const float tunnelMargin = isVehicle ? 1.0f : 1.5f;
		const bool useRoads = HasRoadNetwork() && (restrictToRoads || fabsf(effectiveRoadSpeed - 1.0f) > 0.01f);
		const bool startOnRoad = restrictToRoads && IsPointOnRoadAt(startPos.x, startPos.y, startPos.z, roadMargin, tunnelMargin);
		const float cellSize = isVehicle ? 6.0f : ((inTunnel || goalDist > 50.0f) ? 5.0f : 3.5f);
		const float halfWidth = isVehicle ? 1.5f : 0.45f;
		const float aiMaxUpSlope = GetAIMaxUpSlope();
		const float maxUpSlope = isVehicle ? min(aiMaxUpSlope, 0.40f) : aiMaxUpSlope;
		const float maxDropSlope = isVehicle ? 0.55f : 0.95f;
		const int kRadius = 22;
		const int kDim = kRadius * 2 + 1;
		const int kTotal = kDim * kDim;
		const int kMaxExpansions = inTunnel ? 800 : ((useRoads || isVehicle) ? 650 : 480);

		if (goalDist < cellSize)
		{
			outPath.push_back(goalPos);
			return;
		}

		// Clamp goal to grid window (receding horizon)
		int gx = static_cast<int>(floorf(toGoal.x / cellSize + 0.5f)) + kRadius;
		int gy = static_cast<int>(floorf(toGoal.y / cellSize + 0.5f)) + kRadius;
		if (gx < 1 || gx >= kDim - 1 || gy < 1 || gy >= kDim - 1)
		{
			const float maxCoord = static_cast<float>(kRadius - 1);
			const float invMax = maxCoord / max(fabsf(toGoal.x / cellSize), fabsf(toGoal.y / cellSize));
			gx = clamp_tpl(static_cast<int>(floorf((toGoal.x / cellSize) * invMax + 0.5f)) + kRadius, 1, kDim - 2);
			gy = clamp_tpl(static_cast<int>(floorf((toGoal.y / cellSize) * invMax + 0.5f)) + kRadius, 1, kDim - 2);
		}

		auto cellIndex = [&](int x, int y) -> int { return y * kDim + x; };
		auto cellWorldPos = [&](int x, int y, float refZ) -> Vec3
		{
			const float wx = startPos.x + (x - kRadius) * cellSize;
			const float wy = startPos.y + (y - kRadius) * cellSize;
			float wz = refZ;
			float physZ = 0.0f;
			if ((inTunnel || IsPointOnRoad(wx, wy, roadMargin)) && SamplePhysicalFloorZ(wx, wy, refZ, pSkip, physZ))
			{
				wz = physZ;
			}
			else if (!inTunnel && gEnv->p3DEngine)
			{
				const float tz = gEnv->p3DEngine->GetTerrainElevation(wx, wy);
				if (fabsf(tz - refZ) < 6.0f)
					wz = tz;
			}
			return Vec3(wx, wy, wz);
		};
		auto heuristic = [&](int x, int y) -> float
		{
			const float dx = static_cast<float>(gx - x);
			const float dy = static_cast<float>(gy - y);
			const float h = sqrtf(dx * dx + dy * dy);
			return useRoads ? (h / maxPathSpeed) : h;
		};

		std::vector<float> gScore(kTotal, 1e30f);
		std::vector<float> fScore(kTotal, 1e30f);
		std::vector<float> cellZ(kTotal, startPos.z);
		std::vector<int> parent(kTotal, -1);
		std::vector<uint8> state(kTotal, 0); // 0=unseen, 1=open, 2=closed
		std::vector<int> openList;
		openList.reserve(kMaxExpansions + 32);

		const int startIdx = cellIndex(kRadius, kRadius);
		const int goalIdx = cellIndex(gx, gy);
		gScore[startIdx] = 0.0f;
		fScore[startIdx] = heuristic(kRadius, kRadius);
		cellZ[startIdx] = startPos.z;
		state[startIdx] = 1;
		openList.push_back(startIdx);

		int bestIdx = startIdx;
		float bestH = fScore[startIdx];
		int expansions = 0;

		static const int dx8[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
		static const int dy8[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
		static const float cost8[8] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.414f, 1.414f, 1.414f, 1.414f };

		while (!openList.empty() && expansions < kMaxExpansions)
		{
			// Pop open node with lowest fScore
			size_t bestOpenPos = 0;
			float bestF = fScore[openList[0]];
			for (size_t i = 1; i < openList.size(); ++i)
			{
				const float fi = fScore[openList[i]];
				if (fi < bestF)
				{
					bestF = fi;
					bestOpenPos = i;
				}
			}
			const int curIdx = openList[bestOpenPos];
			openList[bestOpenPos] = openList.back();
			openList.pop_back();

			if (curIdx == goalIdx)
			{
				bestIdx = curIdx;
				break;
			}

			state[curIdx] = 2;
			++expansions;

			const int cx = curIdx % kDim;
			const int cy = curIdx / kDim;
			const float curH = heuristic(cx, cy);
			if (curH < bestH)
			{
				bestH = curH;
				bestIdx = curIdx;
			}

			const Vec3 curPos = (curIdx == startIdx) ? startPos : Vec3(startPos.x + (cx - kRadius) * cellSize, startPos.y + (cy - kRadius) * cellSize, cellZ[curIdx]);

			for (int k = 0; k < 8; ++k)
			{
				const int nx = cx + dx8[k];
				const int ny = cy + dy8[k];
				if (nx < 0 || nx >= kDim || ny < 0 || ny >= kDim)
					continue;
				const int nIdx = cellIndex(nx, ny);
				if (state[nIdx] == 2)
					continue;

				const Vec3 nextPos = cellWorldPos(nx, ny, curPos.z);
				const bool nextOnRoad = IsPointOnRoadAt(nextPos.x, nextPos.y, nextPos.z, roadMargin, tunnelMargin);

				// Inside a tunnel, stick 100% to the road network (including reconstructed roundtunnel brush floors)
				if (restrictToRoads && startOnRoad && !nextOnRoad)
					continue;

				float baseCost = cost8[k];
				if (restrictToRoads && !startOnRoad && !nextOnRoad)
				{
					// Drifted slightly off-road inside a tunnel: strongly bias snapping back onto the road
					baseCost *= 6.0f;
				}
				else if (useRoads && nextOnRoad)
				{
					baseCost /= effectiveRoadSpeed;
				}
				const float turretPenalty = GetEnemyTurretPenalty(nextPos, myTeam);
				const float stepCost = baseCost + turretPenalty;
				const float tentativeG = gScore[curIdx] + stepCost;
				if (tentativeG >= gScore[nIdx])
					continue;

				// Allow a narrower shoulder clearance on the start node so a bot/vehicle pressed against a wall can still plan away
				const float edgeHalfW = (curIdx == startIdx) ? (isVehicle ? 0.6f : 0.15f) : halfWidth;
				if (!IsEdgeClear(curPos, nextPos, edgeHalfW, maxUpSlope, maxDropSlope, pSkip))
					continue;

				// Prevent diagonal corner-cutting through walls/brushes (and off-road inside tunnels)
				if (k >= 4)
				{
					const Vec3 adj1 = cellWorldPos(cx + dx8[k], cy, curPos.z);
					const Vec3 adj2 = cellWorldPos(cx, cy + dy8[k], curPos.z);
					if (restrictToRoads && startOnRoad &&
						(!IsPointOnRoadAt(adj1.x, adj1.y, adj1.z, roadMargin, tunnelMargin) ||
						 !IsPointOnRoadAt(adj2.x, adj2.y, adj2.z, roadMargin, tunnelMargin)))
						continue;
					if (!IsEdgeClear(curPos, adj1, edgeHalfW, maxUpSlope, maxDropSlope, pSkip) ||
						!IsEdgeClear(curPos, adj2, edgeHalfW, maxUpSlope, maxDropSlope, pSkip))
						continue;
				}

				parent[nIdx] = curIdx;
				cellZ[nIdx] = nextPos.z;
				gScore[nIdx] = tentativeG;
				fScore[nIdx] = tentativeG + heuristic(nx, ny);
				if (state[nIdx] == 0)
				{
					state[nIdx] = 1;
					openList.push_back(nIdx);
				}
			}
		}

		// Reconstruct path (from start -> bestIdx), skipping start cell itself
		int trace = bestIdx;
		while (trace != -1 && trace != startIdx)
		{
			const int tx = trace % kDim;
			const int ty = trace / kDim;
			outPath.push_back(Vec3(startPos.x + (tx - kRadius) * cellSize, startPos.y + (ty - kRadius) * cellSize, cellZ[trace]));
			trace = parent[trace];
		}

		// Reverse in-place
		for (size_t i = 0, j = outPath.size(); i < j; ++i)
		{
			--j;
			if (i < j)
			{
				Vec3 tmp = outPath[i];
				outPath[i] = outPath[j];
				outPath[j] = tmp;
			}
		}
	}
}

void CPlayer::SetAIControl(const Vec3& moveDir, const Vec3& lookPos, const Vec3& aimPos, const Vec3& firePos, bool hasFireTarget, bool wantFire, bool wantSprint, bool wantJump)
{
	m_aiMoveDir = moveDir;
	m_aiLookPos = lookPos;
	m_aiAimPos = aimPos;
	m_aiFirePos = firePos;
	m_aiHasFireTarget = hasFireTarget;
	m_aiWantFire = wantFire;
	m_aiWantSprint = wantSprint;
	if (wantJump)
		m_aiWantJump = true;
	m_aiControlActive = true;
}

void CPlayer::ClearAIControl()
{
	m_aiMoveDir.zero();
	m_aiHasFireTarget = false;
	m_aiWantFire = false;
	m_aiWantSprint = false;
	m_aiWantJump = false;
	m_aiControlActive = false;
}

void CPlayer::FindAIPath(const Vec3& goalPos, int myTeam, float roadSpeed, bool isVehicle, std::vector<Vec3>& outPath)
{
	const float nowTime = gEnv->pTimer ? gEnv->pTimer->GetFrameStartTime().GetSeconds() : 0.0f;
	if (g_pGame && g_pGame->GetGameRules())
		RefreshTurretHazards(g_pGame->GetGameRules(), nowTime);

	Vec3 startPos = GetEntity()->GetWorldPos();
	IPhysicalEntity* pSkip = GetEntity()->GetPhysics();
	if (IVehicle* pVeh = GetLinkedVehicle())
	{
		startPos = pVeh->GetEntity()->GetWorldPos();
		if (IPhysicalEntity* pVehPhys = pVeh->GetEntity()->GetPhysics())
			pSkip = pVehPhys;
	}

	BuildLocalAIPath(startPos, goalPos, myTeam, roadSpeed, isVehicle, pSkip, outPath);
}

Vec3 CPlayer::SteerAI(const Vec3& desiredDir, float preferSign, float probeDist, bool& outBlocked, Vec3& outWallNormal)
{
	IPhysicalEntity* pSkip = GetEntity()->GetPhysics();
	Vec3 startPos = GetEntity()->GetWorldPos();
	float halfWidth = 0.45f;
	float maxUpSlope = GetAIMaxUpSlope();
	float maxDropSlope = 0.95f;
	if (IVehicle* pVeh = GetLinkedVehicle())
	{
		startPos = pVeh->GetEntity()->GetWorldPos();
		if (IPhysicalEntity* pVehPhys = pVeh->GetEntity()->GetPhysics())
			pSkip = pVehPhys;
		halfWidth = 1.5f;
		maxUpSlope = min(maxUpSlope, 0.40f);
		maxDropSlope = 0.55f;
	}
	return SteerAroundObstaclesAndSlopes(
		startPos, desiredDir, probeDist, halfWidth, maxUpSlope, maxDropSlope,
		preferSign, pSkip, &outBlocked, &outWallNormal);
}

Vec3 CPlayer::FindAIEscapeDir(const Vec3& preferredDir, float preferSign)
{
	IPhysicalEntity* pSkip = GetEntity()->GetPhysics();
	Vec3 startPos = GetEntity()->GetWorldPos();
	if (IVehicle* pVeh = GetLinkedVehicle())
	{
		startPos = pVeh->GetEntity()->GetWorldPos();
		if (IPhysicalEntity* pVehPhys = pVeh->GetEntity()->GetPhysics())
			pSkip = pVehPhys;
	}
	return FindClearestEscapeDir(
		startPos, preferredDir, GetAIMaxUpSlope(), 0.95f, preferSign, pSkip);
}

void CPlayer::SetAIAllowVehicles(bool allow)
{
	m_aiAllowVehicles = allow;
	if (!allow)
	{
		m_aiDriving = false;
		m_aiDriveSpeed = 0.0f;
		m_aiDriveWantExit = true;
	}
}

bool CPlayer::EnterAIVehicle(EntityId vehicleId, bool driverOnly)
{
	if (!gEnv->bServer || !m_aiAllowVehicles || GetHealth() <= 0 || m_stats.isRagDoll || GetLinkedVehicle())
		return false;

	IVehicleSystem* pVehSys = (g_pGame && g_pGame->GetIGameFramework()) ? g_pGame->GetIGameFramework()->GetIVehicleSystem() : nullptr;
	IVehicle* pVehicle = pVehSys ? pVehSys->GetVehicle(vehicleId) : nullptr;
	if (!pVehicle || pVehicle->IsDestroyed() || pVehicle->IsFlipped())
		return false;

	IVehicleMovement* pMove = pVehicle->GetMovement();
	if (!pMove)
		return false;

	const IVehicleMovement::EVehicleMovementType moveType = pMove->GetMovementType();
	if (moveType != IVehicleMovement::eVMT_Land && moveType != IVehicleMovement::eVMT_Amphibious)
		return false;

	// Never enter a vehicle locked to another owner (e.g. PowerStruggle bought/locked vehicle)
	const EntityId ownerId = pVehicle->GetOwnerId();
	if (ownerId != 0 && ownerId != GetEntityId())
		return false;

	// Never enter a vehicle that belongs to another team
	if (CGameRules* pGR = g_pGame->GetGameRules())
	{
		const int myTeam = pGR->GetTeam(GetEntityId());
		const int vehTeam = pGR->GetTeam(vehicleId);
		if (vehTeam != 0 && vehTeam != myTeam)
			return false;
	}

	const unsigned int seatCount = pVehicle->GetSeatCount();
	IVehicleSeat* pTargetSeat = nullptr;

	// Prefer an unlocked, unoccupied driver seat first
	for (unsigned int i = 1; i <= seatCount; ++i)
	{
		IVehicleSeat* pSeat = pVehicle->GetSeatById(TVehicleSeatId(i));
		if (pSeat && pSeat->IsDriver() && !pSeat->IsLocked() && pSeat->GetPassenger() == 0)
		{
			pTargetSeat = pSeat;
			break;
		}
	}

	// Optionally fall back to an open passenger/gunner seat when joining a friendly driver
	if (!pTargetSeat && !driverOnly)
	{
		for (unsigned int i = 1; i <= seatCount; ++i)
		{
			IVehicleSeat* pSeat = pVehicle->GetSeatById(TVehicleSeatId(i));
			if (pSeat && !pSeat->IsDriver() && !pSeat->IsLocked() && pSeat->GetPassenger() == 0)
			{
				pTargetSeat = pSeat;
				break;
			}
		}
	}

	if (!pTargetSeat)
		return false;

	m_aiDriveWantExit = false;
	m_aiDriving = false;
	m_aiDriveSpeed = 0.0f;
	const bool entered = pTargetSeat->Enter(GetEntityId(), false);
	if (entered && pTargetSeat->IsDriver() && !pMove->IsPowered())
	{
		pMove->StartEngine(GetEntityId());
	}
	return entered;
}

bool CPlayer::ExitAIVehicle(bool force)
{
	m_aiDriving = false;
	m_aiDriveSpeed = 0.0f;
	m_aiDriveWantExit = false;

	IVehicle* pVehicle = GetLinkedVehicle();
	if (!pVehicle)
		return false;

	IVehicleSeat* pSeat = pVehicle->GetSeatForPassenger(GetEntityId());
	if (!pSeat)
		return false;

	const bool wasDriver = pSeat->IsDriver();
	if (wasDriver)
		ReleaseAIVehicleControl(pVehicle, GetEntityId());

	bool exited = pSeat->Exit(false, force);
	if (!exited && !force)
		exited = pSeat->Exit(false, true);

	if (exited && wasDriver)
		ReleaseAIVehicleControl(pVehicle, GetEntityId());

	return exited;
}

void CPlayer::SetAIDriveControl(const Vec3& targetPos, float desiredSpeed, bool wantExit)
{
	m_aiDriveTarget = targetPos;
	m_aiDriveSpeed = desiredSpeed;
	m_aiDriveWantExit = wantExit;
	m_aiDriving = !wantExit;
}

bool CPlayer::GetAIVehicleInfo(EntityId vehicleId, bool& outIsLand, bool& outIsDestroyed, bool& outIsFlipped, bool& outIsLocked, int& outTeamId, EntityId& outDriverId, bool& outHasFreeDriverSeat, bool& outHasFreePassengerSeat, float& outSpeed) const
{
	IVehicleSystem* pVehSys = (g_pGame && g_pGame->GetIGameFramework()) ? g_pGame->GetIGameFramework()->GetIVehicleSystem() : nullptr;
	IVehicle* pVehicle = pVehSys ? pVehSys->GetVehicle(vehicleId) : nullptr;
	if (!pVehicle)
		return false;

	IVehicleMovement* pMove = pVehicle->GetMovement();
	outIsLand = pMove && (pMove->GetMovementType() == IVehicleMovement::eVMT_Land || pMove->GetMovementType() == IVehicleMovement::eVMT_Amphibious);
	outIsDestroyed = pVehicle->IsDestroyed();
	outIsFlipped = pVehicle->IsFlipped();
	const EntityId ownerId = pVehicle->GetOwnerId();
	outIsLocked = (ownerId != 0 && ownerId != GetEntityId());
	outTeamId = 0;
	if (CGameRules* pGR = g_pGame->GetGameRules())
		outTeamId = pGR->GetTeam(vehicleId);
	outSpeed = pVehicle->GetStatus().speed;
	outDriverId = 0;
	outHasFreeDriverSeat = false;
	outHasFreePassengerSeat = false;

	if (IActor* pDriver = pVehicle->GetDriver())
		outDriverId = pDriver->GetEntityId();

	const unsigned int seatCount = pVehicle->GetSeatCount();
	for (unsigned int i = 1; i <= seatCount; ++i)
	{
		IVehicleSeat* pSeat = pVehicle->GetSeatById(TVehicleSeatId(i));
		if (!pSeat || pSeat->IsLocked() || pSeat->GetPassenger() != 0)
			continue;
		if (pSeat->IsDriver())
			outHasFreeDriverSeat = true;
		else
			outHasFreePassengerSeat = true;
	}

	return true;
}

Vec3 CPlayer::ApplyAITurretAvoidance(const Vec3& moveDir, int myTeam)
{
	const float nowTime = gEnv->pTimer ? gEnv->pTimer->GetFrameStartTime().GetSeconds() : 0.0f;
	if (g_pGame && g_pGame->GetGameRules())
		RefreshTurretHazards(g_pGame->GetGameRules(), nowTime);
	return ApplyTurretAvoidance(GetEntity()->GetWorldPos(), moveDir, myTeam);
}

bool CPlayer::IsPointGuardedByEnemyTurret(const Vec3& pos, int myTeam)
{
	const float nowTime = gEnv->pTimer ? gEnv->pTimer->GetFrameStartTime().GetSeconds() : 0.0f;
	if (g_pGame && g_pGame->GetGameRules())
		RefreshTurretHazards(g_pGame->GetGameRules(), nowTime);
	return ::IsPointGuardedByEnemyTurret(pos, myTeam);
}

bool CPlayer::CheckAILineOfSight(const Vec3& targetPos, float maxDist, EntityId ignoreTargetId)
{
	const Vec3 eyePos = GetEntity()->GetWorldPos() + Vec3(0.0f, 0.0f, 1.5f);
	const Vec3 rayDir = targetPos - eyePos;
	const float rayLen = rayDir.GetLength();
	if (rayLen > maxDist)
		return false;
	if (rayLen < 0.1f)
		return true;

	IPhysicalEntity* pSkip[2];
	int nSkip = 0;
	if (IPhysicalEntity* pMyPhys = GetEntity()->GetPhysics())
		pSkip[nSkip++] = pMyPhys;
	if (ignoreTargetId != 0)
	{
		if (IEntity* pOtherEnt = gEnv->pEntitySystem->GetEntity(ignoreTargetId))
		{
			if (IPhysicalEntity* pOtherPhys = pOtherEnt->GetPhysics())
				pSkip[nSkip++] = pOtherPhys;
		}
	}

	ray_hit hit;
	const int hits = gEnv->pPhysicalWorld->RayWorldIntersection(
		eyePos, rayDir,
		ent_static | ent_terrain | ent_rigid | ent_sleeping_rigid,
		rwi_stop_at_pierceable | rwi_colltype_any,
		&hit, 1, pSkip, nSkip);

	return (hits == 0 || hit.dist >= rayLen - 1.0f);
}

void CPlayer::UpdateServerAI(float frameTime)
{
	IItem* pCurItem = GetCurrentItem();
	IWeapon* pWeapon = pCurItem ? pCurItem->GetIWeapon() : nullptr;

	// Handle AI inside a vehicle (drive if allowed & driver seat, otherwise exit when disabled/destroyed/requested)
	if (IVehicle* pLinkedVeh = GetLinkedVehicle())
	{
		if (m_aiFiring && pWeapon)
			pWeapon->StopFire();
		m_aiFiring = false;
		m_bSprinting = false;
		m_actions &= ~ACTION_SPRINT;

		IVehicleSeat* pSeat = pLinkedVeh->GetSeatForPassenger(GetEntityId());
		if (!m_aiAllowVehicles || GetHealth() <= 0 || m_stats.isRagDoll || m_stats.isFrozen.Value()
			|| pLinkedVeh->IsDestroyed() || pLinkedVeh->IsFlipped() || m_aiDriveWantExit)
		{
			m_aiDriving = false;
			m_aiDriveSpeed = 0.0f;
			m_aiDriveWantExit = false;
			const bool wasDriver = pSeat && pSeat->IsDriver();
			if (wasDriver)
				ReleaseAIVehicleControl(pLinkedVeh, GetEntityId());
			if (pSeat)
				pSeat->Exit(false, true);
			if (wasDriver)
				ReleaseAIVehicleControl(pLinkedVeh, GetEntityId());
			return;
		}

		if (pSeat && pSeat->IsDriver() && m_aiDriving)
		{
			if (IVehicleMovement* pMove = pLinkedVeh->GetMovement())
			{
				if (!pMove->IsPowered())
					pMove->StartEngine(GetEntityId());

				CMovementRequest mr;
				mr.SetMoveTarget(m_aiDriveTarget);
				mr.SetDesiredSpeed(m_aiDriveSpeed);
				pMove->RequestMovement(mr);
			}
		}
		return;
	}

	if (GetHealth() <= 0 || m_stats.isRagDoll || m_stats.isFrozen.Value())
	{
		if (m_aiFiring && pWeapon)
			pWeapon->StopFire();
		m_aiFiring = false;
		m_bSprinting = false;
		m_actions &= ~ACTION_SPRINT;
		return;
	}

	IEntityClass* pGruntClass = gEnv->pEntitySystem->GetClassRegistry()->FindClass("Grunt");
	if (!pGruntClass || GetEntity()->GetClass() != pGruntClass || !m_pMovementController)
		return;

	// Ensure Grunt selects a weapon if one is in its inventory
	if (!pCurItem)
	{
		if (IInventory* pInv = GetInventory())
		{
			if (pInv->GetCount() > 0)
			{
				SelectNextItem(1, false, nullptr);
				pCurItem = GetCurrentItem();
				pWeapon = pCurItem ? pCurItem->GetIWeapon() : nullptr;
			}
		}
	}

	if (!m_aiControlActive)
	{
		if (m_aiFiring && pWeapon)
			pWeapon->StopFire();
		m_aiFiring = false;
		m_bSprinting = false;
		m_actions &= ~ACTION_SPRINT;
		return;
	}

	// Execute desired movement / look / aim / fire state pushed from Lua (BAI.lua)
	CMovementRequest mr;
	Vec3 localMove = m_baseQuat.GetInverted().GetNormalized() * m_aiMoveDir;
	localMove.z = 0.0f;
	if (localMove.len2() > 1.0f)
		localMove.Normalize();

	mr.AddDeltaMovement(localMove);
	mr.SetAllowStrafing(true);
	mr.SetStance(STANCE_STAND);
	mr.SetPseudoSpeed(localMove.len2() > 0.01f ? 1.0f : 0.0f);
	mr.SetLookTarget(m_aiLookPos);
	mr.SetAimTarget(m_aiAimPos);
	mr.SetBodyTarget(m_aiLookPos);
	if (m_aiHasFireTarget)
		mr.SetFireTarget(m_aiFirePos);
	else
		mr.ClearFireTarget();
	if (m_aiWantJump)
	{
		mr.SetJump();
		m_aiWantJump = false;
	}

	m_pMovementController->RequestMovement(mr);

	m_bSprinting = m_aiWantSprint;
	if (m_aiWantSprint)
		m_actions |= ACTION_SPRINT;
	else
		m_actions &= ~ACTION_SPRINT;

	// Weapon reload & trigger execution
	bool shouldFire = false;
	if (m_aiWantFire && pWeapon)
	{
		IFireMode* pFM = pWeapon->GetFireMode(pWeapon->GetCurrentFireMode());
		if (pFM)
		{
			if (pFM->IsReloading())
				shouldFire = false;
			else if (pWeapon->GetAmmoCount(pFM->GetAmmoType()) == 0)
			{
				shouldFire = false;
				pWeapon->Reload(false);
			}
			else
				shouldFire = true;
		}
	}

	if (shouldFire && !m_aiFiring)
	{
		if (pWeapon && pWeapon->CanFire())
		{
			pWeapon->StartFire();
			m_aiFiring = true;
		}
	}
	else if (!shouldFire && m_aiFiring)
	{
		if (pWeapon)
			pWeapon->StopFire();
		m_aiFiring = false;
	}
}

void CPlayer::BuildAISerializedInput(SSerializedPlayerInput& input)
{
	input.stance = static_cast<uint8>(GetStance());
	input.sprint = m_bSprinting || ((m_actions & ACTION_SPRINT) != 0);
	input.leanl = (m_actions & ACTION_LEANLEFT) != 0;
	input.leanr = (m_actions & ACTION_LEANRIGHT) != 0;

	input.deltaMovement.zero();
	input.lookDirection = m_baseQuat.GetColumn1();
	input.bodyDirection = input.lookDirection;

	if (m_pMovementController)
	{
		SMovementState moveState;
		m_pMovementController->GetMovementState(moveState);

		if (moveState.aimDirection.len2() > 0.001f)
			input.lookDirection = moveState.aimDirection.GetNormalized();
		else if (moveState.eyeDirection.len2() > 0.001f)
			input.lookDirection = moveState.eyeDirection.GetNormalized();

		if (moveState.bodyDirection.len2() > 0.001f)
			input.bodyDirection = moveState.bodyDirection.GetNormalized();
	}

	if (IPhysicalEntity* pPhysEnt = GetEntity()->GetPhysics())
	{
		pe_status_living psl;
		if (pPhysEnt->GetStatus(&psl))
		{
			const float maxSpeed = max(g_pGameCVars->mp_netSerializeMaxSpeed, 1.0f);
			Vec3 relVel = psl.vel - psl.velGround;
			relVel.z = 0.0f;
			const float speed = relVel.GetLength();
			if (speed > 0.05f)
			{
				const float normLen = min(speed / maxSpeed, 1.0f);
				input.deltaMovement = (relVel / speed) * normLen;
			}
		}
	}
}

bool CPlayer::NetSerialize(TSerialize ser, EEntityAspects aspect, uint8 profile, int flags)
{
	if (!CActor::NetSerialize(ser, aspect, profile, flags))
		return false;

	if (aspect == ASPECT_HEALTH)
	{
		ser.Value("health", m_health, 'hlth');
		if (!IsPlayer() && g_pGameCVars->mp_ai >= 1)
		{
			ser.Value("aiHealth", m_health);
			ser.Value("aiMaxHealth", m_maxHealth);
		}
		bool isFrozen = m_stats.isFrozen.Value();
		ser.Value("frozen", isFrozen, 'bool');
		ser.Value("frozenAmount", m_frozenAmount, 'frzn');
	}

	if (aspect == ASPECT_CURRENT_ITEM)
	{
		bool bReading = ser.IsReading();
		EntityId currentItemId = 0;

		if (!bReading)
		{
			currentItemId = NetGetCurrentItem();
		}

		bool isCurrentItemValid = currentItemId ? true : false;

		ser.Value("hasWeapon", isCurrentItemValid, 'bool');
		ser.Value("currentItemId", currentItemId, 'eid');

		if (bReading)
		{
			//CryMP: Supports net-synched holstered items
			NetSetCurrentItem(currentItemId, isCurrentItemValid);

			if (isCurrentItemValid && NetGetCurrentItem() == 0) // fix the case where this guy's weapon might not have been bound on this client yet
			{
				ser.FlagPartialRead();
			}
		}
	}

	if (m_pNanoSuit)													// nanosuit needs to be serialized before input
		m_pNanoSuit->Serialize(ser, aspect);	// because jumping/punching/sprinting energy consumption will vary with suit settings

	if (aspect == IPlayerInput::INPUT_ASPECT)
	{
		SSerializedPlayerInput serializedInput;
		if (ser.IsWriting())
		{
			if (m_pPlayerInput)
				m_pPlayerInput->GetState(serializedInput);
			else if (gEnv->bServer && gEnv->bMultiplayer && !IsPlayer() && g_pGameCVars->mp_ai >= 1)
				BuildAISerializedInput(serializedInput);
		}

		//CryMP: improved serialization accuracy for clients with CryMP mod (AI sync is gated by mp_ai >= 1)
		if (g_pGameCVars->mp_crymp >= 1)
			serializedInput.Serialize_CryMP(ser);
		else
			serializedInput.Serialize_Default(ser);

		if (m_pPlayerInput && ser.IsReading())
		{
			m_pPlayerInput->SetState(serializedInput);
		}

		ser.Value("VehicleViewRotation", m_vehicleViewDir, 'dir0');
	}
	return true;
}

void CPlayer::FullSerialize(TSerialize ser)
{
	CActor::FullSerialize(ser);

	m_pMovementController->Serialize(ser);

	if (ser.IsReading())
		ResetScreenFX();

	ser.BeginGroup("BasicProperties");
	//ser.EnumValue("stance", this, &CPlayer::GetStance, &CPlayer::SetStance, STANCE_NULL, STANCE_LAST);
	// skip matrices... not supported
	ser.Value("velocity", m_velocity);
	// skip animation to play for now
	// skip currAnimW
	ser.Value("eyeOffset", m_eyeOffset);
	ser.Value("bobOffset", m_bobOffset);
	ser.Value("FPWeaponLastDirVec", m_FPWeaponLastDirVec);
	ser.Value("FPWeaponOffset", m_FPWeaponOffset);
	ser.Value("FPWeaponAngleOffset", m_FPWeaponAngleOffset);
	ser.Value("viewAnglesOffset", m_viewAnglesOffset);
	ser.Value("angleOffset", m_angleOffset);
	ser.Value("modelOffset", m_modelOffset);
	ser.Value("headAngles", m_headAngles);
	ser.Value("viewRoll", m_viewRoll);
	ser.Value("upVector", m_upVector);
	ser.Value("hasHUD", m_bHasHUD);
	ser.Value("viewQuat", m_viewQuat);
	ser.Value("viewQuatFinal", m_viewQuatFinal);
	ser.Value("baseQuat", m_baseQuat);
	ser.Value("weaponOffset", m_weaponOffset);
	ser.Value("frozenAmount", m_frozenAmount);
	if (IsClient())
	{
		ser.Value("ragDollHead", m_bRagDollHead);
		ser.Value("ConcentrationSoundMood", m_bConcentration);
		ser.Value("ConcentrationSoundMoodTimer", m_fConcentrationTimer);
	}
	ser.EndGroup();

	//serializing stats
	m_stats.Serialize(ser, ~uint32(0));
	//nanosuit

	bool haveNanoSuit = (m_pNanoSuit) ? true : false;
	ser.Value("haveNanoSuit", haveNanoSuit);
	if (haveNanoSuit)
	{
		if (!m_pNanoSuit)
			m_pNanoSuit = new CNanoSuit();

		if (ser.IsReading())
			m_pNanoSuit->Reset(this);
		m_pNanoSuit->Serialize(ser, ~uint32(0));
	}

	//input-action
	bool hasInput = (m_pPlayerInput != nullptr);
	bool hadInput = hasInput;
	ser.Value("PlayerInputExists", hasInput);
	if (hasInput)
	{
		if (ser.IsReading() && !m_pPlayerInput)
		{
			m_pPlayerInput = std::make_unique<CPlayerInput>(this);
		}

		static_cast<CPlayerInput*>(m_pPlayerInput.get())->SerializeSaveGame(ser);
	}
	else if (hadInput && ser.IsReading())
	{
		m_pPlayerInput = nullptr;
	}

	ser.Value("mountedWeapon", m_stats.mountedWeaponID);
	if (m_stats.mountedWeaponID && this == g_pGame->GetIGameFramework()->GetClientActor()) //re-mounting is done in the item
	{
		if (g_pGame->GetHUD())
			g_pGame->GetHUD()->GetCrosshair()->SetUsability(1); //doesn't update after loading
	}

	ser.Value("parachuteEnabled", m_parachuteEnabled);

	// perform post-reading fixups
	if (ser.IsReading())
	{
		// fixup matrices here

		//correct serialize the parachute
		int8 freefall(m_stats.inFreefall.Value());
		m_stats.inFreefall = -1;
		ChangeParachuteState(freefall);
	}

	if (IsClient())
	{
		// Staging params
		if (ser.IsWriting())
		{
			m_stagingParams.Serialize(ser);
		}
		else
		{
			SStagingParams stagingParams;
			stagingParams.Serialize(ser);
			if (stagingParams.bActive || stagingParams.bActive != m_stagingParams.bActive)
				StagePlayer(stagingParams.bActive, &stagingParams);
		}
	}
}

void CPlayer::PostSerialize()
{
	CActor::PostSerialize();
	m_drownEffectDelay = 0.0f;

	StopLoopingSounds();
	m_bVoiceSoundPlaying = false;

	if (GetLinkedVehicle())
	{
		CFists* pFists = static_cast<CFists*>(GetItemByClass(CItem::sFistsClass));
		if (pFists && pFists->IsSelected())
			pFists->Select(false);
	}

	if (IsClient())
	{
		if (m_pVehicleClient)
			m_pVehicleClient->Reset();
		SupressViewBlending();
		m_merciTimeStarted = false;
		m_merciHealthUpdated = true;

		if (m_stats.grabbedHeavyEntity) //fix special case when saved while throwing & looking down
		{
			COffHand* pOffHand = static_cast<COffHand*>(GetWeaponByClass(CItem::sOffHandClass));
			if (pOffHand && pOffHand->GetHeldEntityId() == 0)
				m_stats.grabbedHeavyEntity = 0;
		}
	}
}

void SPlayerStats::Serialize(TSerialize ser, unsigned aspects)
{
	assert(ser.GetSerializationTarget() != eST_Network);
	ser.BeginGroup("PlayerStats");

	if (ser.GetSerializationTarget() != eST_Network)
	{
		//when reading, reset the structure first.
		if (ser.IsReading())
			*this = SPlayerStats();

		ser.Value("inAir", inAir);
		ser.Value("onGround", onGround);
		inFreefall.Serialize(ser, "inFreefall");
		if (ser.IsReading())
			inFreefallLast = !inFreefall.Value();
		ser.Value("landed", landed);
		ser.Value("jumped", jumped);
		ser.Value("inMovement", inMovement);
		ser.Value("inRest", inRest);
		ser.Value("inWater", inWaterTimer);
		ser.Value("waterLevel", relativeWaterLevel);
		ser.Value("flatSpeed", speedFlat);
		ser.Value("gravity", gravity);
		//ser.Value("mass", mass);		//serialized in Actor::SerializeProfile already ...
		ser.Value("bobCycle", bobCycle);
		ser.Value("leanAmount", leanAmount);
		ser.Value("shakeAmount", shakeAmount);
		ser.Value("physCamOffset", physCamOffset);
		ser.Value("fallSpeed", fallSpeed);
		ser.Value("isFiring", isFiring);
		ser.Value("isRagDoll", isRagDoll);
		ser.Value("isWalkingOnWater", isWalkingOnWater);
		followCharacterHead.Serialize(ser, "followCharacterHead");
		firstPersonBody.Serialize(ser, "firstPersonBody");
		ser.Value("velocity", velocity);
		ser.Value("velocityUnconstrained", velocityUnconstrained);
		ser.Value("wasStuck", wasStuck);
		ser.Value("wasFlying", wasFlying);
		ser.Value("stuckTimeout", stuckTimeout);

		ser.Value("upVector", upVector);
		ser.Value("groundNormal", groundNormal);
		ser.Value("FPWeaponPos", FPWeaponPos);
		ser.Value("FPWeaponAngles", FPWeaponAngles);
		ser.Value("FPSecWeaponPos", FPSecWeaponPos);
		ser.Value("FPSecWeaponAngles", FPSecWeaponAngles);
		ser.Value("isThirdPerson", isThirdPerson);
		isFrozen.Serialize(ser, "isFrozen"); //this is already serialized by the gamerules ..
		isHidden.Serialize(ser, "isHidden");

		//FIXME:serialize cheats or not?
		//int godMode(g_pGameCVars->g_godMode);
		//ser.Value("godMode", godMode);
		//g_pGameCVars->g_godMode = godMode;
		//ser.Value("flyMode", flyMode);
		//

		//ser.Value("thrusterSprint", thrusterSprint);

		isOnLadder.Serialize(ser, "isOnLadder");
		ser.Value("exitingLadder", isExitingLadder);
		ser.Value("ladderTop", ladderTop);
		ser.Value("ladderBottom", ladderBottom);
		ser.Value("ladderOrientation", ladderOrientation);
		ser.Value("ladderUpDir", ladderUpDir);
		ser.Value("playerRotation", playerRotation);

		ser.Value("forceCrouchTime", forceCrouchTime);

		ser.Value("grabbedHeavyObject", grabbedHeavyEntity);

	}

	ser.EndGroup();
}

bool CPlayer::CreateCodeEvent(SmartScriptTable& rTable)
{
	const char* event = NULL;
	rTable->GetValue("event", event);

	if (event && !strcmp(event, "ladder"))
	{
		m_stats.ladderTop.zero();
		m_stats.ladderBottom.zero();

		rTable->GetValue("ladderTop", m_stats.ladderTop);
		rTable->GetValue("ladderBottom", m_stats.ladderBottom);

		m_stats.isOnLadder = (m_stats.ladderTop.len2() > 0.01f && m_stats.ladderBottom.len2() > 0.01f);

		if (m_pAnimatedCharacter)
		{
			if (m_stats.isOnLadder.Value())
				m_pAnimatedCharacter->RequestPhysicalColliderMode(eColliderMode_Disabled, eColliderModeLayer_Game, "Player::CreateCodeEvent");
			else
				m_pAnimatedCharacter->RequestPhysicalColliderMode(eColliderMode_Undefined, eColliderModeLayer_Game, "Player::CreateCodeEvent");
		}
		return true;
	}
	else if (event && !strcmp(event, "addSuitEnergy") && m_pNanoSuit)
	{
		float amount(0.0f);
		rTable->GetValue("amount", amount);

		m_pNanoSuit->SetSuitEnergy(m_pNanoSuit->GetSuitEnergy() + amount);

		return true;
	}
	/* kirill - needed for debugging AI aiming/accuracy
		else if (event && !strcmp(event,"aiHitDebug"))
		{
			if(!IsPlayer())
				return true;
			ScriptHandle id;
			id.n = 0;
			rTable->GetValue("shooterId",id);
			IEntity *pEntity((id.n)?gEnv->pEntitySystem->GetEntity(id.n):NULL);
			if(pEntity && pEntity->GetAI())
			{
				IAIObject *pAIObj(pEntity->GetAI());
					if(pAIObj->GetProxy())
						++(pAIObj->GetProxy()->DebugValue());
			}
			return true;
		}
	*/
	else
		return CActor::CreateCodeEvent(rTable);
}

void CPlayer::SetExtension(const char* extension)
{
	if (extension == nullptr || strcmp(extension, "ignore") != 0)
	{
		if (extension && extension[0])
		{
			strncpy(m_params.animationAppendix, extension, 32);
			m_params.animationAppendix[32 - 1] = '\0';
		}
		else
		{
			strcpy(m_params.animationAppendix, "nw");
		}

		m_pAnimatedCharacter->GetAnimationGraphState()->SetInput(m_inputItem, m_params.animationAppendix);
	}
}

void CPlayer::SetInput(const char* action, bool looping)
{
	if (looping)
	{
		m_pAnimatedCharacter->GetAnimationGraphState()->SetInput("Action", action);
	}
	else
	{
		m_pAnimatedCharacter->GetAnimationGraphState()->SetInput("Signal", action);
	}
}

void CPlayer::PlayAction(const char* action, const char* extension, bool looping)
{
	if (!m_pAnimatedCharacter)
	{
		return;
	}

	bool skipAction = false;
	const ObjectHoldType holdType = GetHeldObjectType();

	if (holdType != ObjectHoldType::None)
	{
		return;
	}
	else if (strcmp(action, "use_lockpick") && !strcmp(extension, "lockpick")) //CryMP: A bit hacky, but use lockpick pose only when actually using it
	{
		extension = "claymore";
	}

	if (extension == NULL || strcmp(extension, "ignore") != 0)
	{
		if (extension && extension[0])
		{
			strncpy(m_params.animationAppendix, extension, 32);
			m_params.animationAppendix[32 - 1] = '\0';
		}
		else
		{
			strcpy(m_params.animationAppendix, "nw");
		}

		m_pAnimatedCharacter->GetAnimationGraphState()->SetInput(m_inputItem, m_params.animationAppendix);
	}

	if (skipAction)
	{
		return;
	}

	if (looping)
	{
		m_pAnimatedCharacter->GetAnimationGraphState()->SetInput("Action", action);
	}
	else
	{
		m_pAnimatedCharacter->GetAnimationGraphState()->SetInput("Signal", action);
	}
}

void CPlayer::AnimationControlled(bool activate)
{
	if (m_stats.animationControlled != activate)
	{
		m_stats.animationControlled = activate;
		m_stats.followCharacterHead = activate ? 1 : 0;

		HolsterItem(activate);

		/*
		//before the sequence starts, remove any local offset of the player model.
		if (activate)
		{
			if (m_forceWorldTM.GetTranslation().len2()<0.01f)
				m_forceWorldTM = pEnt->GetWorldTM();

			pEnt->SetWorldTM(m_forceWorldTM * Matrix34::CreateTranslationMat(-GetEntity()->GetSlotLocalTM(0,false).GetTranslation()));
		}
		//move the player at the exact position animation brought him during the sequence.
		else
		{
			Vec3 localPos(GetStanceInfo(m_stance)->modelOffset);

			int bip01ID = GetBoneID(BONE_BIP01);
			if (bip01ID>-1)
			{
				Vec3 bipPos = pEnt->GetCharacter(0)->GetISkeleton()->GetAbsJPositionByID(bip01ID);
				bipPos.z = 0;
				localPos -= bipPos;
			}

			pEnt->SetWorldTM(pEnt->GetSlotWorldTM(0) * Matrix34::CreateTranslationMat(-localPos));

			m_forceWorldTM.SetIdentity();
		}*/
	}
}

void CPlayer::HandleEvent(const SGameObjectEvent& event)
{
	/*else if (!_stricmp(event.event, "CameraFollowHead"))
	{
		m_stats.followCharacterHead = 1;
	}
	else if (!_stricmp(event.event, "NormalCamera"))
	{
		m_stats.followCharacterHead = 0;
	}
	else*/
	if (event.event == eCGE_AnimateHands)
	{
		CreateScriptEvent("AnimateHands", 0, (const char*)event.param);
	}
	else if (event.event == eCGE_PreFreeze)
	{
		if (event.param)
			GetGameObject()->SetAspectProfile(eEA_Physics, eAP_Frozen);
	}
	else if (event.event == eCGE_PostFreeze)
	{
		if (event.param)
		{
			if (gEnv->pAISystem)
				gEnv->pAISystem->ModifySmartObjectStates(GetEntity(), "Frozen");
		}
		else
		{
			if (gEnv->bServer && GetHealth() > 0)
			{
				if (!m_linkStats.linkID)
					GetGameObject()->SetAspectProfile(eEA_Physics, eAP_Alive);
				else
					GetGameObject()->SetAspectProfile(eEA_Physics, eAP_Linked);
			}
		}

		if (GetCurrentItemId(false))
		{
			g_pGame->GetGameRules()->FreezeEntity(GetCurrentItemId(false), event.param != 0, true);
			CItem* pOffHand = static_cast<CItem*>(GetWeaponByClass(CItem::sOffHandClass));
			if (pOffHand && pOffHand->IsSelected())
				g_pGame->GetGameRules()->FreezeEntity(pOffHand->GetEntityId(), event.param != 0, true);
		}

		if (m_pNanoSuit)
		{
			if (event.param && m_pNanoSuit->GetMode() == NANOMODE_CLOAK)
				m_pNanoSuit->SetCloak(false, true);
			else if (!event.param && m_pNanoSuit->GetMode() == NANOMODE_CLOAK)
			{
				if (m_pNanoSuit->GetSuitEnergy() > 0.0f)
					m_pNanoSuit->SetCloak(true, false);
			}
			m_pNanoSuit->Activate(event.param == 0);
		}

		if (event.param == 0)
		{
			if (m_stats.inFreefall.Value() > 0)
				UpdateFreefallAnimationInputs(true);
		}
	}
	else if (event.event == eCGE_PreShatter)
	{
		// see also CPlayer::HandleEvent
		if (gEnv->bServer)
			GetGameObject()->SetAspectProfile(eEA_Physics, eAP_NotPhysicalized);

		m_stats.isHidden = true;
		m_stats.isShattered = true;

		SetHealth(0);
		GetEntity()->SetSlotFlags(0, GetEntity()->GetSlotFlags(0) & (~ENTITY_SLOT_RENDER));
	}
	else if (event.event == eCGE_OpenParachute)
	{
		m_openParachuteTimer = 1.0f;
		m_openingParachute = true;
	}
	else
	{
		CActor::HandleEvent(event);
		if (event.event == eGFE_BecomeLocalPlayer)
		{
			SetActorModel();
			InitActorAttachments();
			if (m_pNanoSuit)
			{
				m_pNanoSuit->SelectSuitMaterial();
			}
			if (!gEnv->bMultiplayer) //CryMP not necessary for mp
				Physicalize();
		}
	}
}

void CPlayer::UpdateGrab(float frameTime)
{
	CActor::UpdateGrab(frameTime);
}

float CPlayer::GetActorStrength() const
{
	float strength = 1.0f;
	if (m_pNanoSuit)
		strength += (m_pNanoSuit->GetSlotValue(NANOSLOT_STRENGTH) * 0.01f) * g_pGameCVars->cl_strengthscale;
	return strength;
}

void CPlayer::ProcessBonesRotation(ICharacterInstance* pCharacter, float frameTime)
{
	if (m_stats.isFrozen.Value() || m_stats.isRagDoll || !pCharacter)
		return;

	CWeapon* pWeapon = GetCurrentWeapon(true);
	if (pWeapon && pWeapon->IsMounted())
	{
		//CryMP: Fetch the IK pos data at the ideal time
		pWeapon->OnPreProcessBonesRotation(this, frameTime);
	}
	else
	{
		if (gEnv->bClient && !m_linkStats.GetLinked())
		{
			UpdateParachuteIK();
			UpdateHeldObjectIK();

			if (m_reachState != ReachState::Idle && m_reachAmount > 0.0001f)
			{
				ApplyReachToSpine(pCharacter, GetReachDesiredPitch(), m_reachAmount);
			}
		}
	}

	CActor::ProcessBonesRotation(pCharacter, frameTime);
}

bool CPlayer::SetGrabTarget(EntityId targetId)
{
	if (!gEnv->bClient)
		return false;

	m_reachNotified = false;

	if (targetId == 0)
	{
		m_grabTargetId = 0;
		m_reachState = ReachState::Idle;
		return false;
	}

	IEntity* pEnt = gEnv->pEntitySystem->GetEntity(targetId);
	if (!pEnt)
	{
		m_grabTargetId = 0;
		m_reachState = ReachState::Idle;
		return false;
	}

	m_grabTargetId = targetId;
	m_reachState = ReachState::Reaching;

	return true;
}

bool CPlayer::StartThrowPrep()
{
	if (!gEnv->bClient)
		return false;

	m_grabTargetId = 0;
	m_reachState = ReachState::ThrowPrep;
	m_reachNotified = false;
	return true;
}

void CPlayer::CommitThrow()
{
	if (!gEnv->bClient)
		return;

	if (m_reachState == ReachState::ThrowPrep)
	{
		m_reachState = ReachState::Throwing; 
		m_reachNotified = false;
	}
}

void CPlayer::CancelThrowPrep()
{
	if (m_reachState == ReachState::ThrowPrep)
	{
		m_reachState = ReachState::Returning;
		m_reachNotified = false;
	}
}

void CPlayer::CancelGrabTarget()
{
	m_grabTargetId = 0;
	m_reachState = ReachState::Returning; 
}

float CPlayer::GetReachDesiredPitch() const
{
	const float fwdDeg = DEG2RAD(25.0f);
	const float backDeg = DEG2RAD(10.0f);
	float desiredPitch = fwdDeg;
	switch (m_reachState)
	{
	case ReachState::Reaching:   desiredPitch = fwdDeg;   break;
	case ReachState::ThrowPrep:  desiredPitch = -backDeg;  break;
	case ReachState::Throwing:   desiredPitch = -backDeg;  break;
	case ReachState::Returning:  desiredPitch = fwdDeg;   break;
	default: break;
	}
	return desiredPitch;
}

void CPlayer::UpdateReachBend(float frameTime)
{
	if (m_reachState == ReachState::Idle && m_reachAmount <= 0.001f)
		return;

	const float inSpeed = 4.0f;
	const float outSpeed = 2.0f;

	const float desiredPitch = GetReachDesiredPitch();

	float targetAmount = 0.0f;
	float speed = outSpeed;

	if (m_reachState == ReachState::Reaching || m_reachState == ReachState::ThrowPrep)
	{
		targetAmount = 1.0f;
		speed = inSpeed;
	}
	else if (m_reachState == ReachState::Throwing || m_reachState == ReachState::Returning)
	{
		targetAmount = 0.0f;
		speed = outSpeed;
	}

	const bool holdAtPeak = (m_reachState == ReachState::ThrowPrep && m_reachNotified);

	if (!holdAtPeak)
	{
		const float delta = targetAmount - m_reachAmount;
		const float step = speed * frameTime;
		m_reachAmount += std::clamp(delta, -step, step);
		m_reachAmount = std::clamp(m_reachAmount, 0.0f, 1.0f);
	}
	else
	{
		m_reachAmount = 1.0f;
	}

	// notifications + state transitions stay here
	if (!m_reachNotified && m_reachAmount >= 0.999f)
	{
		m_reachNotified = true;

		if (COffHand* pOffHand = static_cast<COffHand*>(GetItemByClass(CItem::sOffHandClass)))
		{
			pOffHand->OnThirdPersonBendReady(m_grabTargetId, m_reachState == ReachState::Reaching);
		}

		if (m_reachState == ReachState::Reaching)
		{
			m_reachState = ReachState::Returning;
		}
	}

	if ((m_reachState == ReachState::Throwing || m_reachState == ReachState::Returning) &&
		m_reachAmount <= 0.0001f)
	{
		m_reachState = ReachState::Idle;
		m_grabTargetId = 0;
		m_reachNotified = false;
	}
}

void CPlayer::ApplyReachToSpine(ICharacterInstance* pCharacter, float bendAngle, float amount)
{
	if (!pCharacter) return;

	ISkeletonPose* pPose = pCharacter->GetISkeletonPose();
	if (!pPose) return;

	const int spineIds[4] = {
		GetBoneID(BONE_SPINE),
		GetBoneID(BONE_SPINE2),
		GetBoneID(BONE_SPINE3),
		GetBoneID(BONE_HEAD)
	};
	const float w[4] = { 1.0f, 0.35f, 0.2f, 0.05f };

	const float a = bendAngle * std::clamp(amount, 0.0f, 1.0f);
	const Vec3 axis = Vec3(0.0f, -0.5f, 1.0f).GetNormalized();

	for (int i = 0; i < 4; ++i)
	{
		const int j = spineIds[i];
		if (j < 0)
			continue;

		QuatT q = pPose->GetRelJointByID(j);
		q.q *= Quat::CreateRotationAA(a * w[i], axis);
		pPose->SetPostProcessQuat(j, q);
	}
}

void CPlayer::ProcessIKLegs(ICharacterInstance* pCharacter, float frameTime)
{
	CryLogAlways("CPlayer::ProcessIKLegs called");
}

void CPlayer::ChangeParachuteState(int8 newState)
{
	bool changed(m_stats.inFreefall.Value() != newState);
	if (changed)
	{
		switch (newState)
		{
		case 0:
		{
			//add some view kickback on landing
			if (m_stats.inFreefall.Value() > 0)
				AddAngularImpulse(Ang3(-0.5f, RANDOM() * 0.5f, RANDOM() * 0.35f), 0.0f, 0.5f);

			if (IsClient())
			{
				if (CHUD* pHUD = g_pGame->GetHUD())
				{
					if (pHUD->GetVehicleInterface()->GetHUDType() == CHUDVehicleInterface::EHUD_PARACHUTE)
						pHUD->OnExitVehicle(this);
				}
			}
		}
		break;

		case 2:
		{
			DeployParachute(true, true);

			if (!IsThirdPerson())
			{
				AddAngularImpulse(Ang3(1.35f, RANDOM() * 0.5f, RANDOM() * 0.5f), 0.0f, 1.5f);
			}

			if (IPhysicalEntity* pPE = GetEntity()->GetPhysics())
			{
				pe_action_impulse actionImp;
				actionImp.impulse = Vec3(0, 0, 9.81f) * m_stats.mass;
				actionImp.iApplyTime = 0;
				pPE->Action(&actionImp);
			}

			//CryMP: Start parachute runsound
			if (!m_sounds[ESound_ParachuteRun])
			{
				PlaySound(ESound_ParachuteRun, true);
			}

			//if (IsClient())
				//SAFE_HUD_FUNC(OnEnterVehicle(this,"Parachute","Open",m_stats.isThirdPerson));
		}
		break;

		case 1:
			if (IsClient() && m_parachuteEnabled)
				SAFE_HUD_FUNC(OnEnterVehicle(this, "Parachute", "Closed", m_stats.isThirdPerson));
			break;

		case 3://This is opening the parachute
			if (IsClient())
				SAFE_HUD_FUNC(OnEnterVehicle(this, "Parachute", "Open", m_stats.isThirdPerson));
			break;
		}

		const bool parachuteActive = (m_stats.inFreefall.Value() >= 2);

		m_stats.inFreefall = newState;

		UpdateFreefallAnimationInputs(false, parachuteActive);
	}
}

void CPlayer::DeployParachute(bool deploy, bool sound)
{
	ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
	if (!pCharacter)
		return;

	IAttachmentManager* pIAttachmentManager = pCharacter->GetIAttachmentManager();
	if (!pIAttachmentManager)
		return;

	if (deploy)
	{
		IAttachment* pIAttachment = pIAttachmentManager->GetInterfaceByName(m_parachuteAttachmentName.data());
		if (!pIAttachment)
		{
			pIAttachment = pIAttachmentManager->CreateAttachment(m_parachuteAttachmentName.data(), CA_BONE, "Bip01 Spine");

			if (pIAttachment)
			{
				CCHRAttachment* pCharacterAttachment = new CCHRAttachment();

				pCharacterAttachment->m_pCharInstance = gEnv->pCharacterManager->CreateInstance("Objects/Vehicles/Parachute/parachute_opening.chr");

				pIAttachment->ProjectAttachment();
				pIAttachment->AlignBoneAttachment(1);
				pIAttachment->AddBinding(pCharacterAttachment);
				//CryLogAlways("Creating parachute attachment.");

				QuatT lm = pIAttachment->GetAttRelativeDefault();
				lm.t = Vec3(-1.08f, 0.0f, 0.0f);

				Vec3 fwdDir = GetEntity()->GetWorldTM().TransformVector(Vec3(0, 1, 0));
				Quat rot = Quat::CreateRotationVDir(fwdDir);

				// worldspace -> bonespace
				Quat rotCharInv = Quat(GetEntity()->GetSlotWorldTM(0)).GetInverted();
				Quat rotBoneInv = pCharacter->GetISkeletonPose()->GetAbsJointByID(pIAttachment->GetBoneID()).q.GetInverted();
				rot = rotBoneInv * rotCharInv * rot;
				lm.q = rot;

				pIAttachment->SetAttRelativeDefault(lm);
			}
		}

		if (pIAttachment)
		{
			pIAttachment->HideAttachment(0);
			m_ParachuteOpen = true;
			m_fParachuteMorph = 0.6f;
		}

		if (sound)
		{
			PlaySound(ESound_ParachuteStart);
		}
	}
	else
	{
		if (m_sounds[ESound_ParachuteRun])
		{
			//Stop sound
			PlaySound(ESound_ParachuteRun, false);
		}

		IAttachment* pIAttachment = pIAttachmentManager->GetInterfaceByName(m_parachuteAttachmentName.data());
		if (pIAttachment && !pIAttachment->IsAttachmentHidden())
		{
			m_ParachuteOpen = false;

			pIAttachment->HideAttachment(1);
			if (sound)
			{
				PlaySound(ESound_ParachuteStop);
			}
		}
	}
}

void CPlayer::UpdateFreefallAnimationInputs(bool force/* =false */, bool parachuteActive/* =false */)
{
 	if (force)
	{
		SetAnimationInput("Action", "idle");
		GetAnimationGraphState()->Update();
	}

	if (m_stats.inFreefall.Value() == 1)
	{
		SetAnimationInput("Action", "freefall");
	}
	else if ((m_stats.inFreefall.Value() == 3) || (m_stats.inFreefall.Value() == 2)) //3 means opening, 2 already opened
	{
			SetAnimationInput("Action", "parachute");
	}
	else if (m_stats.inFreefall.Value() == 0)
	{
		if (parachuteActive)
		{
			//Stop parachute animation
			ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
			ISkeletonAnim* pSkeletonAnim = pCharacter ? pCharacter->GetISkeletonAnim() : nullptr;
			if (pSkeletonAnim)
			{
				pSkeletonAnim->StopAnimationInLayer(0, .1f);
			}
		}

		SetAnimationInput("Action", "idle");
	}
}


void CPlayer::Landed(float fallSpeed)
{
	if (IEntity* pEntity = GetLinkedEntity())
		return;

	static const int objTypes = ent_all;
	static const unsigned int flags = rwi_stop_at_pierceable | rwi_colltype_any;
	ray_hit hit;
	Vec3 down = Vec3(0, 0, -1.0f);
	IPhysicalEntity* phys = GetEntity()->GetPhysics();
	IMaterialEffects* mfx = gEnv->pGame->GetIGameFramework()->GetIMaterialEffects();
	int matID = mfx->GetDefaultSurfaceIndex();
	int col = gEnv->pPhysicalWorld->RayWorldIntersection(GetEntity()->GetWorldPos(), (down * 5.0f), objTypes, flags, &hit, 1, phys);
	if (col)
	{
		matID = hit.surface_idx;
	}

	TMFXEffectId effectId = mfx->GetEffectId("bodyfall", matID);
	if (effectId != InvalidEffectId)
	{
		SMFXRunTimeEffectParams params;
		Vec3 direction = Vec3(0, 0, 0);
		if (IMovementController* pMV = GetMovementController())
		{
			SMovementState state;
			pMV->GetMovementState(state);
			direction = state.aimDirection;
		}
		params.pos = GetEntity()->GetWorldPos() + direction;
		params.soundSemantic = eSoundSemantic_Player_Foley;
		float landFallParamVal = (fallSpeed > 7.5f) ? 0.75f : 0.25f;
		if (m_pNanoSuit && m_pNanoSuit->GetMode() == NANOMODE_DEFENSE)
			landFallParamVal = 0.0f;
		params.AddSoundParam("landfall", landFallParamVal);
		const float speedParamVal = min(fabsf((m_stats.velocity.z / 10.0f)), 1.0f);
		params.AddSoundParam("speed", speedParamVal);

		mfx->ExecuteEffect(effectId, params);
	}

	if (m_stats.inZeroG && GravityBootsOn() && m_pNanoSuit)
	{
		m_pNanoSuit->PlaySound(ESound_GBootsLanded, min(fabsf((m_stats.velocity.z / 10.0f)), 1.0f));
		if (IsClient())
			if (gEnv->pInput) gEnv->pInput->ForceFeedbackEvent(SFFOutputEvent(eDI_XI, eFF_Rumble_Basic, 0.1f, 0.2f, 1.0f * clamp_tpl(fallSpeed * 0.1f, 0.0f, 1.0f)));
	}
	else if (IsClient())
	{
		if (fallSpeed > 7.0f)
			PlaySound(ESound_Fall_Drop);
		if (gEnv->pInput)
			gEnv->pInput->ForceFeedbackEvent(SFFOutputEvent(eDI_XI, eFF_Rumble_Basic, 0.09f + (fallSpeed * 0.01f), 0.5f, 0.9f * clamp_tpl(fallSpeed * 0.2f, 0.1f, 1.0f)));
	}
}

//------------------------------------------------------------------------
bool CPlayer::IsCloaked() const
{
	if (CNanoSuit* pSuit = GetNanoSuit())
	{
		if (pSuit->GetMode() == NANOMODE_CLOAK)
		{
			return true;
		}
	}

	return false;
}

//------------------------------------------------------------------------
// animation-based footsteps sound playback
void CPlayer::UpdateFootSteps(float frameTime)
{
	if (GetLinkedEntity())
		return;

	//CryMP optimization
	if (GetGameObject()->IsProbablyVisible() == false || GetGameObject()->IsProbablyDistant())
		return;

	SActorStats* pStats = GetActorStats();

	if (!pStats || (!pStats->onGround && !pStats->inZeroG))
		return;

	ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0);
	ISkeletonAnim* pSkeletonAnim = NULL;
	ISkeletonPose* pSkeletonPose = NULL;
	if (pCharacter)
	{
		pSkeletonAnim = pCharacter->GetISkeletonAnim();
		pSkeletonPose = pCharacter->GetISkeletonPose();
	}
	else
		return;

	uint32 numAnimsLayer0 = pSkeletonAnim->GetNumAnimsInFIFO(0);
	if (!numAnimsLayer0)
		return;

	IAnimationSet* pIAnimationSet = pCharacter->GetIAnimationSet();
	CAnimation& animation = pSkeletonAnim->GetAnimFromFIFO(0, 0);
	float normalizedtime = animation.m_fAnimTime; //0.0f=left leg on ground, 0.5f=right leg on ground, 1.0f=left leg on ground

	//which foot is next ?
	EBonesID footID = BONE_FOOT_L;
	if (normalizedtime > 0.0f && normalizedtime <= 0.5f)
		footID = BONE_FOOT_R;

	if (footID == m_currentFootID)	//don't play the same sound twice ...
		return;

	float relativeSpeed = pSkeletonAnim->GetCurrentVelocity().GetLength() / 7.0f; //hardcoded :-( 7m/s max speed

	if (relativeSpeed > 0.03f)	//if fast enough => play sound
	{
		int boneID = GetBoneID(m_currentFootID);

		//CryLogAlways("%f", relativeSpeed);

		// setup sound params
		SMFXRunTimeEffectParams params;
		params.angle = GetEntity()->GetWorldAngles().z + g_PI / 2.0f;
		if (boneID == -1)	//no feet found
			params.pos = GetEntity()->GetWorldPos();
		else	//set foot position
		{
			params.pos = params.decalPos = GetEntity()->GetSlotWorldTM(0) * pSkeletonPose->GetAbsJointByID(GetBoneID(m_currentFootID, 0)).t;
		}
		params.AddSoundParam("speed", relativeSpeed);
		params.soundSemantic = eSoundSemantic_Physics_Footstep;

		if (m_stats.relativeWaterLevel < 0.0f)
			CreateScriptEvent("splash", 0);

		bool playFirstPerson = (IsFpSpectatorTarget() || (IsClient() && !IsThirdPerson())); //CryMP Fp Spec

		params.playSoundFP = playFirstPerson;

		bool inWater = false;

		//create effects
		EStance stance = GetStance();
		IMaterialEffects* pMaterialEffects = gEnv->pGame->GetIGameFramework()->GetIMaterialEffects();
		TMFXEffectId effectId = InvalidEffectId;
		float feetWaterLevel = gEnv->p3DEngine->GetWaterLevel(&params.pos);
		if (feetWaterLevel != WATER_LEVEL_UNKNOWN && feetWaterLevel > params.pos.z)
		{
			effectId = pMaterialEffects->GetEffectIdByName("footsteps", "water");
			inWater = true;
		}
		else
		{
			effectId = pMaterialEffects->GetEffectId("footstep", pStats->groundMaterialIdx);
		}

		TMFXEffectId gearEffectId = InvalidEffectId;

		float gearEffectPossibility = relativeSpeed * 1.3f;
		if (stance == STANCE_CROUCH || stance == STANCE_PRONE)
		{
			gearEffectPossibility *= 10.0f;
			if (stance == STANCE_PRONE)
				gearEffectPossibility *= 0.5f;
		}
		if (cry_frand() < gearEffectPossibility)
			gearEffectId = pMaterialEffects->GetEffectIdByName("footsteps", "gear");

		TMFXEffectId gearSearchEffectId = InvalidEffectId;
		if (GetStance() == STANCE_STEALTH && cry_frand() < 0.3f)
		{
			if (IAIObject* pAI = GetEntity()->GetAI())
				if (pAI->GetProxy() && pAI->GetProxy()->GetAlertnessState() > 0)
					gearSearchEffectId = pMaterialEffects->GetEffectIdByName("footsteps", "gear_search");
		}

		Vec3 proxyOffset;
		Matrix34 tm = GetEntity()->GetWorldTM();
		tm.Invert();
		params.soundProxyOffset = tm.TransformVector(params.pos - GetEntity()->GetWorldPos());

		//play effects
		pMaterialEffects->ExecuteEffect(effectId, params);
		if (gearEffectId != InvalidEffectId)
			pMaterialEffects->ExecuteEffect(gearEffectId, params);
		if (gearSearchEffectId != InvalidEffectId)
			pMaterialEffects->ExecuteEffect(gearSearchEffectId, params);

		//switch foot
		m_currentFootID = footID;

		if (!gEnv->bMultiplayer && gEnv->pAISystem)
		{
			float pseudoSpeed = 0.0f;
			if (m_stats.velocity.GetLengthSquared() > sqr(0.01f))
				pseudoSpeed = CalculatePseudoSpeed(m_stats.bSprinting);

			//handle AI sound recognition *************************************************
			float footstepRadius = 20.0f;
			float proneMult = 0.2f;
			float crouchMult = 0.5f;
			float movingMult = 2.5f;

			IMaterialManager* mm = gEnv->p3DEngine->GetMaterialManager();
			ISurfaceType* surface = mm->GetSurfaceTypeManager()->GetSurfaceType(pStats->groundMaterialIdx);
			if (surface)
			{
				const ISurfaceType::SSurfaceTypeAIParams* aiParams = surface->GetAIParams();
				if (aiParams)
				{
					footstepRadius = aiParams->fFootStepRadius;
					crouchMult = aiParams->crouchMult;
					proneMult = aiParams->proneMult;
					movingMult = aiParams->movingMult;
				}
			}

			if (stance == STANCE_CROUCH)
				footstepRadius *= crouchMult;
			else if (stance == STANCE_PRONE)
				footstepRadius *= proneMult;
			else if (relativeSpeed > 0.1f)
			{
				// Scale foot steps based on speed, pseudo speed is in range [1.0..3.0].
				float u = clamp(pseudoSpeed - 1.0f, 0.0f, 2.0f) / 2.0f;
				footstepRadius *= 1.0f + (movingMult - 1.0f) * u;
			}

			// Handle nano-suit sound dampening
			float soundDamp = 1.0f;
			if (CNanoSuit* pSuit = GetNanoSuit())
				soundDamp = pSuit->GetCloak()->GetSoundDamp();

			footstepRadius *= soundDamp;

			if (GetEntity()->GetAI())
				gEnv->pAISystem->SoundEvent(GetEntity()->GetWorldPos(), footstepRadius, AISE_MOVEMENT, GetEntity()->GetAI());
			else
				gEnv->pAISystem->SoundEvent(GetEntity()->GetWorldPos(), footstepRadius, AISE_MOVEMENT, NULL);
		}
	}
}

void CPlayer::ActivateNanosuit(bool active)
{
	if (active)
	{
		if (!m_pNanoSuit)	//created on first activation
			m_pNanoSuit = new CNanoSuit();

		m_pNanoSuit->Reset(this);
		m_pNanoSuit->Activate(true);
	}
	else if (m_pNanoSuit)
	{
		m_pNanoSuit->Activate(false);
	}
}

void CPlayer::SetSpectatorTargetType(SpectatorTargetType type)
{
	m_stats.spectatorTargetType = type;
	//CryMP: Client visual fix: TP target changes do not necessarily call CheckViewChange
	if (CItem* pItem = static_cast<CItem*>(GetCurrentItem()))
	{
		pItem->UpdateFPAnimationUpdates();
	}
	if (type == SpectatorTargetType::NONE)
	{
		SAFE_SOUNDMOODS_FUNC(DisableAllSoundMoods());
	}
}

IActor* CPlayer::GetSpectatorTargetActor()
{
	const EntityId sTargetId = GetSpectatorTarget();
	if (sTargetId && GetPhysicsProfile() == eAP_Spectator)
	{
		return m_pGameFramework->GetIActorSystem()->GetActor(sTargetId);
	}
	return nullptr;
}

void CPlayer::SetFlyMode(uint8 flyMode)
{
	if (m_stats.spectatorMode)
		return;

	m_stats.flyMode = flyMode;

	if (m_stats.flyMode > 2)
		m_stats.flyMode = 0;

	if (m_pAnimatedCharacter)
		m_pAnimatedCharacter->RequestPhysicalColliderMode((m_stats.flyMode == 2) ? eColliderMode_Disabled : eColliderMode_Undefined, eColliderModeLayer_Game, "Player::SetFlyMode");
}

void CPlayer::SetSpectatorMode(uint8 mode, EntityId targetId)
{
	//CryMP: Crash fix
	if (targetId == GetEntityId()) //never allow to spectate yourself, causes CryPhysics crash
	{
		CryLogAlways("$3[CryMP] Blocked attempt to crash your client - Playing on this server is not secure!");
		SAFE_HUD_FUNC(TextMessage("Blocked attempt to crash your client - Playing on this server is not secure!"));
		return;
	}

	const EntityId oldSpectatorTarget = m_stats.spectatorTarget;
	uint8 oldSpectatorMode = m_stats.spectatorMode;
	bool server = gEnv->bServer;
	if (server)
		m_stats.spectatorHealth = -1;	// set this in all cases to trigger a send if necessary

	//CryMP: This should be correct?
	IPlayerInput* pPlayerInput = GetPlayerInput();
	if (pPlayerInput)
	{
		pPlayerInput->Reset();
	}

	if (mode && !m_stats.spectatorMode)
	{
		if (IVehicle* pVehicle = GetLinkedVehicle())
		{
			if (IVehicleSeat* pSeat = pVehicle->GetSeatForPassenger(GetEntityId()))
				pSeat->Exit(false);
		}

		Revive(ReasonForRevive::START_SPECTATING);

		if (server)
		{
			GetGameObject()->SetAspectProfile(eEA_Physics, eAP_Spectator);
			GetGameObject()->InvokeRMI(CActor::ClSetSpectatorMode(), CActor::SetSpectatorModeParams(mode, targetId), eRMI_ToAllClients | eRMI_NoLocalCalls);
		}

		Draw(false);

		SetSpectatorTarget(targetId);
		m_stats.spectatorMode = mode;
		m_stats.inAir = 0.0f;
		m_stats.onGround = 0.0f;

		// spectators should be dead
		m_health = -1;
		GetGameObject()->ChangedNetworkState(ASPECT_HEALTH);

		if (mode == CActor::eASM_Follow)
			MoveToSpectatorTargetPosition();
	}
	else if (!mode && m_stats.spectatorMode)
	{
		if (server)
		{
			GetGameObject()->SetAspectProfile(eEA_Physics, eAP_Alive);
			GetGameObject()->InvokeRMI(CActor::ClSetSpectatorMode(), CActor::SetSpectatorModeParams(mode, targetId), eRMI_ToAllClients | eRMI_NoLocalCalls);
		}

		Draw(true);

		SetSpectatorTarget(0);
		m_stats.spectatorMode = mode;
		m_stats.inAir = 0.0f;
		m_stats.onGround = 0.0f;
	}
	else if (oldSpectatorMode != mode || m_stats.spectatorTarget != targetId)
	{
		SetSpectatorTarget(targetId);
		m_stats.spectatorMode = mode;

		CPlayer *pTarget = CPlayer::FromIActor(m_pGameFramework->GetIActorSystem()->GetActor(targetId));
		if (pTarget)
		{
			pTarget->m_PlayerView.Reset(); //CryMP reset this just in case
		}

		if (server)
		{
			//SetHealth(GetMaxHealth());
			GetGameObject()->InvokeRMI(CActor::ClSetSpectatorMode(), CActor::SetSpectatorModeParams(mode, targetId), eRMI_ToClientChannel | eRMI_NoLocalCalls, GetChannelId());
		}

		if (mode == CActor::eASM_Follow)
			MoveToSpectatorTargetPosition();

	}

	if (IsClient())
	{
		SAFE_HUD_FUNC(SetSpectatorMode(mode, oldSpectatorTarget, m_stats.spectatorTarget));

		UpdateSpectator(oldSpectatorTarget, m_stats.spectatorTarget);

		if (mode)
		{
			//CryMP Reset Screen FX, when changing spectator modes

			ResetScreenFX();
		}
	}
}

void CPlayer::UpdateSpectator(EntityId oldTargetId, EntityId newTargetId)
{
	if (!IsClient())
		return;

	if (oldTargetId)
	{
		//Leaving spectator target
		CPlayer* pOldTarget = CPlayer::FromIActor(m_pGameFramework->GetIActorSystem()->GetActor(oldTargetId));
		if (pOldTarget)
		{
			if (pOldTarget->IsFpSpectatorTarget())
			{
				pOldTarget->EnableFpSpectatorTarget(false);
			}

			pOldTarget->SetSpectatorTargetType(SpectatorTargetType::NONE);
		}
	}

	//if (!IsFpSpectator())
	//	return;
	bool foundNew = false;

	if (newTargetId)
	{
		CPlayer* pNewTarget = CPlayer::FromIActor(m_pGameFramework->GetIActorSystem()->GetActor(newTargetId));
		if (pNewTarget)
		{
			CPlayerInput* pPlayerInput = static_cast<CPlayerInput*>(GetPlayerInput());
			const bool keepFpSpec = pPlayerInput ? pPlayerInput->ShouldKeepFpSpectator() : false;
			if (keepFpSpec)
			{
				pNewTarget->EnableFpSpectatorTarget(true);
				foundNew = true;
			}
			else
			{
				pNewTarget->SetSpectatorTargetType(SpectatorTargetType::THIRD_PERSON);
			}
		}
	}

	//Haven't found a new target, turn of FP spec mode untill we find a new target
	if (!foundNew)
	{
		SetFpSpectator(false);
	}
}

void CPlayer::SetSpectatorHealth(int health)
{
	m_stats.spectatorHealth = health;

	CPlayer* pTarget = CPlayer::FromIActor(GetSpectatorTargetActor());
	if (pTarget)
	{
		pTarget->OnHealthChanged(health);
	}
}

void CPlayer::MoveToSpectatorTargetPosition()
{
	if (!IsClient())
		return;

	// called when our target entity moves.
	IEntity* pTarget = gEnv->pEntitySystem->GetEntity(m_stats.spectatorTarget);
	if (!pTarget)
		return;

	if (g_pGameCVars->g_spectate_FixedOrientation)
	{
		Matrix34 tm = pTarget->GetWorldTM();
		tm.AddTranslation(Vec3(0, 0, 2));
		GetEntity()->SetWorldTM(tm);
	}
	else
	{
		// only copy position of target, not orientation
		Matrix34 ownTm = GetEntity()->GetWorldTM();
		Vec3 trans = pTarget->GetWorldTM().GetTranslation();
		trans += Vec3(0, 0, 2);
		ownTm.SetTranslation(trans);
		GetEntity()->SetWorldTM(ownTm);
	}
}

void CPlayer::Stabilize(bool stabilize)
{
	m_bStabilize = stabilize;
	if (!stabilize && m_pNanoSuit)
		m_pNanoSuit->PlaySound(ESound_ZeroGThruster, 1.0f, true);
}

bool CPlayer::UseItem(EntityId itemId)
{
	const bool bOK = CActor::UseItem(itemId);
	if (bOK)
	{
		CALL_PLAYER_EVENT_LISTENERS(OnItemUsed(this, itemId));
	}
	return bOK;
}

bool CPlayer::PickUpItem(EntityId itemId, bool sound)
{
	const bool bOK = CActor::PickUpItem(itemId, sound);
	if (bOK)
	{
		CALL_PLAYER_EVENT_LISTENERS(OnItemPickedUp(this, itemId));
	}
	return bOK;
}

bool CPlayer::DropItem(EntityId itemId, float impulseScale, bool selectNext, bool byDeath)
{
	const bool bOK = CActor::DropItem(itemId, impulseScale, selectNext, byDeath);
	if (bOK)
	{
		CALL_PLAYER_EVENT_LISTENERS(OnItemDropped(this, itemId));
	}
	return bOK;
}

void CPlayer::UpdateUnfreezeInput(const Ang3& deltaRotation, const Vec3& deltaMovement, float mult)
{
	// unfreeze with mouse shaking and movement keys
	float deltaRot = (abs(deltaRotation.x) + abs(deltaRotation.z)) * mult;
	float deltaMov = abs(deltaMovement.x) + abs(deltaMovement.y);

	static float color[] = { 1,1,1,1 };

	if (g_pGameCVars->cl_debugFreezeShake)
	{
		gEnv->pRenderer->Draw2dLabel(100, 50, 1.5, color, false, "frozenAmount: %f (actual: %f)", GetFrozenAmount(true), m_frozenAmount);
		gEnv->pRenderer->Draw2dLabel(100, 80, 1.5, color, false, "deltaRotation: %f (freeze mult: %f)", deltaRot, mult);
		gEnv->pRenderer->Draw2dLabel(100, 110, 1.5, color, false, "deltaMovement: %f", deltaMov);
	}

	float freezeDelta = deltaRot * g_pGameCVars->cl_frozenMouseMult + deltaMov * g_pGameCVars->cl_frozenKeyMult;

	if (freezeDelta > 0)
	{
		if (CNanoSuit* pSuit = GetNanoSuit())
		{
			if (pSuit && pSuit->IsActive())
			{
				// add suit strength
				float strength = pSuit->GetSlotValue(NANOSLOT_STRENGTH);
				strength = max(-0.75f, (strength - 50) / 50.f) * freezeDelta;
				freezeDelta += strength;

				if (g_pGameCVars->cl_debugFreezeShake)
				{
					gEnv->pRenderer->Draw2dLabel(100, 140, 1.5, color, false, "freezeDelta: %f (suit mod: %f)", freezeDelta, strength);
				}
			}
		}

		if (IsClient())
			GetGameObject()->InvokeRMI(SvRequestUnfreeze(), UnfreezeParams(freezeDelta), eRMI_ToServer);

		float prevAmt = GetFrozenAmount(true);
		m_frozenAmount -= freezeDelta;
		float newAmt = GetFrozenAmount(true);
		if (freezeDelta > g_pGameCVars->cl_frozenSoundDelta || newAmt != prevAmt)
			CreateScriptEvent("unfreeze_shake", newAmt != prevAmt ? freezeDelta : 0);
	}
}

void CPlayer::SpawnParticleEffect(const char* effectName, const Vec3& pos, const Vec3& dir)
{
	IParticleEffect* pEffect = gEnv->p3DEngine->FindParticleEffect(effectName, "CPlayer::SpawnParticleEffect");
	if (pEffect == NULL)
		return;

	pEffect->Spawn(true, IParticleEffect::ParticleLoc(pos, dir, 1.0f));
}

void CPlayer::PlaySound(EPlayerSounds sound, bool play, bool param /*= false*/, const char* paramName /*=nullptr*/, float paramValue /*=0.0f*/)
{
	if (!gEnv->pSoundSystem)
		return;

	bool repeating = false;
	bool playForAll = false;
	uint32 nFlags = 0;

	ESoundSemantic soundSemantic = eSoundSemantic_Player_Foley;

	const char* soundName = NULL;
	switch (sound)
	{
	case ESound_Run:
		soundName = "sounds/physics:player_foley:run_feedback";
		soundSemantic = eSoundSemantic_Player_Foley_Voice;
		repeating = true;
		break;
	case ESound_StopRun:
		soundName = "sounds/physics:player_foley:catch_breath_feedback";
		soundSemantic = eSoundSemantic_Player_Foley_Voice;
		break;
	case ESound_Jump:
		soundName = "Sounds/physics:player_foley:jump_feedback";
		soundSemantic = eSoundSemantic_Player_Foley_Voice;
		if (IsClient() && gEnv->pInput && play)
			gEnv->pInput->ForceFeedbackEvent(SFFOutputEvent(eDI_XI, eFF_Rumble_Basic, 0.05f, 0.05f, 0.1f));
		break;
	case ESound_Fall_Drop:
		soundName = "Sounds/physics:player_foley:bodyfall_feedback";
		soundSemantic = eSoundSemantic_Player_Foley_Voice;
		if (IsClient() && gEnv->pInput && play)
			gEnv->pInput->ForceFeedbackEvent(SFFOutputEvent(eDI_XI, eFF_Rumble_Basic, 0.2f, 0.3f, 0.2f));
		break;
	case ESound_Melee:
		soundName = "Sounds/physics:player_foley:melee_feedback";
		soundSemantic = eSoundSemantic_Player_Foley_Voice;
		if (IsClient() && gEnv->pInput && play)
			gEnv->pInput->ForceFeedbackEvent(SFFOutputEvent(eDI_XI, eFF_Rumble_Basic, 0.15f, 0.6f, 0.2f));
		break;
	case ESound_Fear:
		soundName = "Sounds/physics:player_foley:alien_feedback";
		repeating = true;
		break;
	case ESound_Choking:
		soundName = "Languages/dialog/ai_korean01/choking_01.wav";
		repeating = true;
		break;
	case ESound_Hit_Wall:
		soundName = "Sounds/physics:player_foley:body_hits_wall";
		repeating = false;
		param = true;
		break;
	case ESound_UnderwaterBreathing:
		soundName = "sounds/physics:player_foley:underwater_feedback";
		soundSemantic = eSoundSemantic_Player_Foley_Voice;
		repeating = true; // fake that it's looping only here in game code, so that we keep a handle to stop it early when drowning.
		break;
	case ESound_Underwater:
		soundName = "sounds/environment:amb_natural:ambience_underwater";
		repeating = true;
		break;
	case ESound_Drowning:
		soundName = "sounds/physics:player_foley:drown_feedback";
		soundSemantic = eSoundSemantic_Player_Foley_Voice;
		repeating = false;
		break;
	case ESound_DiveIn:
		soundName = "Sounds/physics:player_foley:dive_in";
		repeating = false;
		break;
	case ESound_DiveOut:
		soundName = "Sounds/physics:player_foley:dive_out";
		repeating = false;
		break;

	case ESound_Thrusters:
		soundName = "sounds/interface:suit:thrusters_1p";
		if (!IsThirdPerson())
			nFlags |= FLAG_SOUND_RELATIVE;
		repeating = true;
		break;
	case ESound_ThrustersDash:
		//soundName = "sounds/interface:suit:suit_deep_freeze";
		soundName = "sounds/interface:suit:thrusters_boost_activate";
		if (!IsThirdPerson())
			nFlags |= FLAG_SOUND_RELATIVE;
		repeating = true;
		break;
	case ESound_ThrustersDash02:
		soundName = "sounds/interface:suit:suit_speed_activate";
		if (!IsThirdPerson())
			nFlags |= FLAG_SOUND_RELATIVE;
		repeating = false;
		break;
	case ESound_ThrustersDashFail:
		soundName = "sounds/interface:hud:key_error";
		if (!IsThirdPerson())
			nFlags |= FLAG_SOUND_RELATIVE;
		repeating = false;
		break;
	case ESound_ThrustersDashRecharged:
		//soundName = "sounds/interface:suit:suit_gravity_boots_deactivate";
		soundName = "sounds/interface:suit:thrusters_boost_recharge";
		if (!IsThirdPerson())
			nFlags |= FLAG_SOUND_RELATIVE;
		repeating = false;
		break;
	case ESound_ThrustersDashRecharged02:
		soundName = "sounds/interface:suit:suit_speed_stop";
		soundSemantic = eSoundSemantic_Player_Foley_Voice;
		if (!IsThirdPerson())
			nFlags |= FLAG_SOUND_RELATIVE;
		repeating = false;
		break;
	case ESound_TacBulletFeedBack:
		soundName = "sounds/physics:bullet_impact:tac_bullet_impact";
		soundSemantic = eSoundSemantic_Player_Foley;
		if (!IsThirdPerson())
			nFlags |= FLAG_SOUND_RELATIVE;
		repeating = false;
		break;
	case ESound_ParachuteStart:
		soundName = "sounds/vehicles:us_parachute:start";
		soundSemantic = eSoundSemantic_Vehicle;
		nFlags |= FLAG_SOUND_RELATIVE;
		repeating = false;
		break;
	case ESound_ParachuteRun:
		soundName = "sounds/vehicles:us_parachute:run";
		soundSemantic = eSoundSemantic_Vehicle;
		nFlags |= FLAG_SOUND_RELATIVE;
		repeating = true;
		break;
	case ESound_ParachuteStop:
		soundName = "sounds/vehicles:us_parachute:stop";
		soundSemantic = eSoundSemantic_Vehicle;
		nFlags |= FLAG_SOUND_RELATIVE;
		repeating = false;
		break;
	case ESound_ProneOn:
		soundName = "sounds/physics:player_foley:prone_on";
		if (!IsThirdPerson())
			nFlags |= FLAG_SOUND_RELATIVE;
		repeating = false;
		break;
	case ESound_ProneOff:
		soundName = "sounds/physics:player_foley:prone_off";
		if (!IsThirdPerson())
			nFlags |= FLAG_SOUND_RELATIVE;
		repeating = false;
		break;
	case ESound_CrouchOn:
		soundName = "sounds/physics:player_foley:crouch_on";
		if (!IsThirdPerson())
			nFlags |= FLAG_SOUND_RELATIVE;
		repeating = false;
		break;
	case ESound_CrouchOff:
		soundName = "sounds/physics:player_foley:crouch_off";
		if (!IsThirdPerson())
			nFlags |= FLAG_SOUND_RELATIVE;
		repeating = false;
		break;
	default:
		break;
	}

	if (!soundName)
		return;

	if (!playForAll) 
	{
		if (!IsClient() && !IsFpSpectatorTarget()) //currently this is only supposed to be heared by the client (not 3D, not MP)
		{
			return;
		}
	}

	if (play)
	{
		// don't play voice-type foley sounds
		if (soundSemantic == eSoundSemantic_Player_Foley_Voice && m_bVoiceSoundPlaying)
			return;

		ISound* pSound = nullptr;
		if (repeating && m_sounds[sound])
		{
			pSound = gEnv->pSoundSystem->GetSound(m_sounds[sound]);
			if (pSound)
			{
				if (pSound->IsPlaying())
				{
					if (param)
					{
						pSound->SetParam(paramName, paramValue);
					}
					return;
				}
			}
		}

		if (!pSound)
			pSound = gEnv->pSoundSystem->CreateSound(soundName, nFlags);

		if (pSound)
		{
			pSound->SetSemantic(soundSemantic);

			if (repeating)
			{
				m_sounds[sound] = pSound->GetId();
			}

			IEntitySoundProxy* pSoundProxy = (IEntitySoundProxy*)GetEntity()->CreateProxy(ENTITY_PROXY_SOUND);
			if (param)
			{
				pSound->SetParam(paramName, paramValue);
			}
			if (pSoundProxy)
			{
				pSoundProxy->PlaySound(pSound);
			}
		}
	}
	else if (repeating && m_sounds[sound])
	{
		ISound* pSound = gEnv->pSoundSystem->GetSound(m_sounds[sound]);
		if (pSound)
		{
			pSound->Stop();
		}
		m_sounds[sound] = 0;
	}
}

//===========================LADDERS======================

// NB this will store the details of the usable ladder in m_stats
bool CPlayer::IsLadderUsable()
{
	IPhysicalEntity* pPhysicalEntity;

	const ray_hit* pRay = GetGameObject()->GetWorldQuery()->GetLookAtPoint(2.0f);

	//Check collision with a ladder
	if (pRay)
		pPhysicalEntity = pRay->pCollider;
	else
		return false;

	//Check the Material (first time)
	if (!CPlayer::s_ladderMaterial)
	{
		ISurfaceType* ladderSurface = gEnv->p3DEngine->GetMaterialManager()->GetSurfaceTypeManager()->GetSurfaceTypeByName("mat_ladder");
		if (ladderSurface)
		{
			CPlayer::s_ladderMaterial = ladderSurface->GetId();
		}
	}

	//Is it a ladder?
	if (pPhysicalEntity && static_cast<unsigned int>(pRay->surface_idx) == CPlayer::s_ladderMaterial)
	{
		IStatObj* staticLadder = NULL;
		Matrix34 worldTM;
		Matrix34 partLocalTM;

		//Get Static object from physical entity
		pe_params_part ppart;
		ppart.partid = pRay->partid;
		ppart.pMtx3x4 = &partLocalTM;
		if (pPhysicalEntity->GetParams(&ppart))
		{
			if (ppart.pPhysGeom && ppart.pPhysGeom->pGeom)
			{
				void* ptr = ppart.pPhysGeom->pGeom->GetForeignData(0);

				pe_status_pos ppos;
				ppos.pMtx3x4 = &worldTM;
				if (pPhysicalEntity->GetStatus(&ppos) != 0)
				{
					worldTM = worldTM * partLocalTM;
					staticLadder = (IStatObj*)ptr;
				}
			}
		}

		if (!staticLadder)
			return false;

		//Check OffHand
		if (COffHand* pOffHand = static_cast<COffHand*>(GetItemByClass(CItem::sOffHandClass)))
			if (pOffHand->GetOffHandState() != eOHS_INIT_STATE)
				return false;

		Vec3 ladderOrientation = worldTM.GetColumn1().normalize();
		Vec3 ladderUp = worldTM.GetColumn2().normalize();

		//Is ladder vertical?
		if (ladderUp.z < 0.85f)
		{
			return false;
		}

		AABB box = staticLadder->GetAABB();
		Vec3 center = worldTM.GetTranslation() + 0.5f * ladderOrientation;

		m_stats.ladderTop = center + (ladderUp * (box.max.z - box.min.z));
		m_stats.ladderBottom = center;
		m_stats.ladderOrientation = ladderOrientation;
		m_stats.ladderUpDir = ladderUp;

		//Test angle between player and ladder
		IMovementController* pMC = GetMovementController();
		if (pMC)
		{
			SMovementState info;
			pMC->GetMovementState(info);

			//Predict if the player try to enter the top of the ladder from the opposite side
			float zDistance = m_stats.ladderTop.z - pRay->pt.z;
			if (zDistance < 1.0f && ladderOrientation.Dot(-info.eyeDirection) < 0.0f)
			{
				return true;
			}
			// 			else if(ladderOrientation.Dot(-info.eyeDirection)<0.5f)
			// 			{
			// 				return false;
			// 			}
		}
		return true;
	}
	else
	{
		return false;
	}
}

void CPlayer::RequestGrabOnLadder(ELadderActionType reason)
{
	if (gEnv->bServer)
	{
		GrabOnLadder(reason);
	}
	else
	{
		//CryMP prevent any spoofs caused by bugs etc..
		if (IsClient())
		{
			GetGameObject()->InvokeRMI(SvRequestGrabOnLadder(), LadderParams(m_stats.ladderTop, m_stats.ladderBottom, m_stats.ladderOrientation, reason), eRMI_ToServer);
		}
	}
}

void CPlayer::GrabOnLadder(ELadderActionType reason)
{
	HolsterItem(true);

	m_stats.isOnLadder = true;
	m_stats.isExitingLadder = false;
	m_stats.ladderAction = reason;

	if (m_pAnimatedCharacter)
		m_pAnimatedCharacter->RequestPhysicalColliderMode(eColliderMode_PushesPlayersOnly, eColliderModeLayer_Game, "Player::GrabOnLadder");

	// SNH: moved this from IsLadderUsable
	if (IsClient() || gEnv->bServer)
	{
		IMovementController* pMC = GetMovementController();
		if (pMC)
		{
			const ray_hit* pRay = GetGameObject()->GetWorldQuery()->GetLookAtPoint(2.0f);
			SMovementState info;
			pMC->GetMovementState(info);

			//Predict if the player try to enter the top of the ladder from the opposite side
			if (pRay)
			{
				float zDistance = m_stats.ladderTop.z - pRay->pt.z;
				if (zDistance < 1.0f && m_stats.ladderOrientation.Dot(-info.eyeDirection) < 0.0f)
				{
					//Move the player in front of the ladder
					Matrix34 entryPos = GetEntity()->GetWorldTM();
					entryPos.SetTranslation(m_stats.ladderTop - (m_stats.ladderUpDir * 2.5f));
					GetEntity()->SetWorldTM(entryPos);

					//Player orientation
					GetEntity()->SetRotation(Quat(Matrix33::CreateOrientation(-m_stats.ladderOrientation, m_stats.ladderUpDir, g_PI)));
					m_stats.playerRotation = GetEntity()->GetRotation();

				}
				else
				{
					//Move the player in front of the ladder
					Matrix34 entryPos = GetEntity()->GetWorldTM();
					entryPos.SetTranslation(Vec3(m_stats.ladderBottom.x, m_stats.ladderBottom.y, min(max(entryPos.GetTranslation().z, m_stats.ladderBottom.z), m_stats.ladderTop.z - 2.4f)));
					GetEntity()->SetWorldTM(entryPos);

					//Player orientation
					GetEntity()->SetRotation(Quat(Matrix33::CreateOrientation(-m_stats.ladderOrientation, m_stats.ladderUpDir, g_PI)));
					m_stats.playerRotation = GetEntity()->GetRotation();

				}
			}
		}
	}

	if (gEnv->bServer)
		GetGameObject()->InvokeRMI(ClGrabOnLadder(), LadderParams(m_stats.ladderTop, m_stats.ladderBottom, m_stats.ladderOrientation, reason), eRMI_ToRemoteClients);

	if (g_pGame->GetHUD())
	{
		if (IItem* pFists = GetItemByClass(CItem::sFistsClass))
			g_pGame->GetHUD()->SetFireMode(pFists, NULL);
	}
}

void CPlayer::RequestLeaveLadder(ELadderActionType reason)
{
	if (gEnv->bServer)
	{
		LeaveLadder(reason);
	}
	else
	{
		//CryMP prevent any spoofs caused by bugs etc..
		if (IsClient())
		{
			GetGameObject()->InvokeRMI(SvRequestLeaveLadder(), LadderParams(m_stats.ladderTop, m_stats.ladderBottom, m_stats.ladderOrientation, reason), eRMI_ToServer);
		}
	}
}

void CPlayer::LeaveLadder(ELadderActionType reason)
{
	//If playing animation controlled exit, not leave until anim finishes
	if (m_stats.isExitingLadder && reason != eLAT_ReachedEnd && reason != eLAT_Die)
		return;

	if (reason == eLAT_ExitTop)
	{
		m_stats.isExitingLadder = true;
		UpdateLadderAnimation(CPlayer::eLS_ExitTop, eLDIR_Up);
	}
	else
	{
		m_stats.isExitingLadder = false;
		m_stats.isOnLadder = false;
		m_stats.ladderAction = reason;

		if (m_pAnimatedCharacter)
			m_pAnimatedCharacter->RequestPhysicalColliderMode(eColliderMode_Undefined, eColliderModeLayer_Game, "Player::LeaveLadder");

		HolsterItem(false);

		// SNH: moved this here from CPlayerMovement::ProcessExitLadder
		{
			Matrix34 finalPlayerPos = GetEntity()->GetWorldTM();

			Vec3 rightDir = m_stats.ladderUpDir.Cross(m_stats.ladderOrientation);
			rightDir.Normalize();

			switch (reason)
			{
				// top (was 0)
			case eLAT_ReachedEnd:
				break;

			case eLAT_StrafeRight:
				finalPlayerPos.AddTranslation(rightDir * 0.3f);
				break;

			case eLAT_StrafeLeft:
				finalPlayerPos.AddTranslation(-rightDir * 0.3f);
				break;

			case eLAT_Jump:
				finalPlayerPos.AddTranslation(m_stats.ladderOrientation * 0.3f);
				break;
			}
			if (reason != eLAT_ReachedEnd)
				GetEntity()->SetWorldTM(finalPlayerPos);
		}
		UpdateLadderAnimation(CPlayer::eLS_Exit, CPlayer::eLDIR_Stationary);
	}

	if (gEnv->bServer)
		GetGameObject()->InvokeRMI(ClLeaveLadder(), LadderParams(m_stats.ladderTop, m_stats.ladderBottom, m_stats.ladderOrientation, reason), eRMI_ToAllClients);

}


//------------------------------------------------------------------------
IMPLEMENT_RMI(CPlayer, SvRequestGrabOnLadder)
{
	if (IsLadderUsable() && m_stats.ladderTop.IsEquivalent(params.topPos) && m_stats.ladderBottom.IsEquivalent(params.bottomPos))
	{
		GrabOnLadder(static_cast<ELadderActionType>(params.reason));
	}
	return true;
}

//------------------------------------------------------------------------
IMPLEMENT_RMI(CPlayer, SvRequestLeaveLadder)
{
	if (m_stats.isOnLadder.Value())
	{
		if (m_stats.ladderTop.IsEquivalent(params.topPos) && m_stats.ladderBottom.IsEquivalent(params.bottomPos))
		{
			LeaveLadder(static_cast<ELadderActionType>(params.reason));
		}
	}

	return true;
}

//------------------------------------------------------------------------
IMPLEMENT_RMI(CPlayer, ClGrabOnLadder)
{
	// other players should always be attached to the ladder they are told to
	if (!IsClient())
	{
		m_stats.ladderTop = params.topPos;
		m_stats.ladderBottom = params.bottomPos;
		m_stats.ladderOrientation = params.ladderOrientation;
		m_stats.ladderUpDir = Vec3(0, 0, 1);
	}

	//CryMP: Ladder Glitch fix? 
	//Following check is skipped if IsClient(), so other clients might see you on the ladder
	//while you aren't. Making it look like you're teleporting between original and ladder position.
	//Doing the check on client before sending SvRequestGrabOnLadder should be enough
	//if (!IsClient() || (IsLadderUsable() && m_stats.ladderTop.IsEquivalent(params.topPos) && m_stats.ladderBottom.IsEquivalent(params.bottomPos)))
	{
		GrabOnLadder(static_cast<ELadderActionType>(params.reason));
	}
	return true;
}

//------------------------------------------------------------------------
IMPLEMENT_RMI(CPlayer, ClLeaveLadder)
{
	// probably not worth checking the positions here - just get off the ladder whatever.
	if (m_stats.isOnLadder.Value())
	{
		LeaveLadder(static_cast<ELadderActionType>(params.reason));
	}
	return true;
}

//-----------------------------------------------------------------------
bool CPlayer::UpdateLadderAnimation(ELadderState eLS, ELadderDirection eLDIR, float time /*=0.0f*/)
{
	switch (eLS)
	{
	case eLS_ExitTop:
		m_pAnimatedCharacter->GetAnimationGraphState()->SetInput("Signal", "exit_ladder_top");
		[[fallthrough]];

	case eLS_Exit:
		m_pAnimatedCharacter->GetAnimationGraphState()->SetInput("Action", "idle");
		break;

	case eLS_Climb:
		m_pAnimatedCharacter->GetAnimationGraphState()->SetInput("Action", "climbLadderUp");
		break;

	default:
		break;
	}
	//Manual animation Update

	if (eLS == eLS_Climb)
	{
		if (ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0))
		{
			ISkeletonAnim* pSkeletonAnim = pCharacter->GetISkeletonAnim();
			assert(pSkeletonAnim);

			if (uint32 numAnimsLayer = pSkeletonAnim->GetNumAnimsInFIFO(0))
			{
				CAnimation& animation = pSkeletonAnim->GetAnimFromFIFO(0, 0);
				if (animation.m_AnimParams.m_nFlags & CA_MANUAL_UPDATE)
				{
					pSkeletonAnim->ManualSeekAnimationInFIFO(0, 0, time, eLDIR == eLDIR_Up);
					return true;
				}
			}
		}
	}

	return false;
}

//-----------------------------------------------------------------------
void CPlayer::GetMemoryStatistics(ICrySizer* s)
{
	s->Add(*this);
	CActor::GetActorMemoryStatistics(s);
	if (m_pNanoSuit)
		m_pNanoSuit->GetMemoryStatistics(s);
	if (m_pPlayerInput)
		m_pPlayerInput->GetMemoryStatistics(s);
	s->AddContainer(m_clientPostEffects);

	if (m_pDebugHistoryManager)
		m_pDebugHistoryManager->GetMemoryStatistics(s);
}


void CPlayer::Debug()
{
	bool debug = (g_pGameCVars->pl_debug_movement != 0);

	const char* filter = g_pGameCVars->pl_debug_filter->GetString();
	const char* name = GetEntity()->GetName();
	if ((strcmp(filter, "0") != 0) && (strcmp(filter, name) != 0))
		debug = false;

	if (!debug)
	{
		if (m_pDebugHistoryManager != NULL)
			m_pDebugHistoryManager->Clear();
		return;
	}

	if (m_pDebugHistoryManager == NULL)
		m_pDebugHistoryManager = g_pGame->GetIGameFramework()->CreateDebugHistoryManager();

	bool showReqVelo = true;
	m_pDebugHistoryManager->LayoutHelper("ReqVelo", NULL, showReqVelo, -20, 20, 0, 5, 0.0f, 0.0f);
	m_pDebugHistoryManager->LayoutHelper("ReqVeloX", NULL, showReqVelo, -20, 20, -5, 5, 1.0f, 0.0f);
	m_pDebugHistoryManager->LayoutHelper("ReqVeloY", NULL, showReqVelo, -20, 20, -5, 5, 2.0f, 0.0f);
	m_pDebugHistoryManager->LayoutHelper("ReqVeloZ", NULL, showReqVelo, -20, 20, -5, 5, 3.0f, 0.0f);
	m_pDebugHistoryManager->LayoutHelper("ReqRotZ", NULL, showReqVelo, -360, 360, -5, 5, 4.0f, 0.0f);

	m_pDebugHistoryManager->LayoutHelper("PhysVelo", NULL, showReqVelo, -20, 20, 0, 5, 0.0f, 1.0f);
	m_pDebugHistoryManager->LayoutHelper("PhysVeloX", NULL, showReqVelo, -20, 20, -5, 5, 1.0f, 1.0f);
	m_pDebugHistoryManager->LayoutHelper("PhysVeloY", NULL, showReqVelo, -20, 20, -5, 5, 2.0f, 1.0f);
	m_pDebugHistoryManager->LayoutHelper("PhysVeloZ", NULL, showReqVelo, -20, 20, -5, 5, 3.0f, 1.0f);

	m_pDebugHistoryManager->LayoutHelper("PhysVeloUn", NULL, showReqVelo, -20, 20, 0, 5, 0.0f, 2.0f);
	m_pDebugHistoryManager->LayoutHelper("PhysVeloUnX", NULL, showReqVelo, -20, 20, -5, 5, 1.0f, 2.0f);
	m_pDebugHistoryManager->LayoutHelper("PhysVeloUnY", NULL, showReqVelo, -20, 20, -5, 5, 2.0f, 2.0f);
	m_pDebugHistoryManager->LayoutHelper("PhysVeloUnZ", NULL, showReqVelo, -20, 20, -5, 5, 3.0f, 2.0f);

	/*
		m_pDebugHistoryManager->LayoutHelper("InputMoveX", NULL, showReqVelo, -1, 1, -1, 1, 0.0f, 1.0f);
		m_pDebugHistoryManager->LayoutHelper("InputMoveY", NULL, showReqVelo, -1, 1, -1, 1, 1.0f, 1.0f);
	/**/

	/*
		bool showVelo = true;
		m_pDebugHistoryManager->LayoutHelper("Velo", NULL, showVelo, -20, 20, 0, 8, 0.0f, 0.0f);
		m_pDebugHistoryManager->LayoutHelper("VeloX", NULL, showVelo, -20, 20, -5, 5, 1.0f, 0.0f);
		m_pDebugHistoryManager->LayoutHelper("VeloY", NULL, showVelo, -20, 20, -5, 5, 2.0f, 0.0f);
		m_pDebugHistoryManager->LayoutHelper("VeloZ", NULL, showVelo, -20, 20, -5, 5, 3.0f, 0.0f);
	/**/

	/*
		m_pDebugHistoryManager->LayoutHelper("Axx", NULL, showVelo, -20, 20, -1, 1, 0.0f, 1.0f);
		m_pDebugHistoryManager->LayoutHelper("AxxX", NULL, showVelo, -20, 20, -1, 1, 1.0f, 1.0f);
		m_pDebugHistoryManager->LayoutHelper("AxxY", NULL, showVelo, -20, 20, -1, 1, 2.0f, 1.0f);
		m_pDebugHistoryManager->LayoutHelper("AxxZ", NULL, showVelo, -20, 20, -1, 1, 3.0f, 1.0f);
	/**/

	//m_pDebugHistoryManager->LayoutHelper("ModelOffsetX", NULL, true, 0, 1, -0.5, 0.5, 5.0f, 0.5f);
	//m_pDebugHistoryManager->LayoutHelper("ModelOffsetY", NULL, true, 0, 1, 0, 1, 5.0f, 1.5f, 1.0f, 0.5f);

//*
	bool showJump = true;
	m_pDebugHistoryManager->LayoutHelper("OnGround", NULL, showJump, 0, 1, 0, 1, 5.0f, 0.5f, 1.0f, 0.5f);
	m_pDebugHistoryManager->LayoutHelper("Jumping", NULL, showJump, 0, 1, 0, 1, 5.0f, 1.0f, 1.0f, 0.5f);
	m_pDebugHistoryManager->LayoutHelper("Flying", NULL, showJump, 0, 1, 0, 1, 5.0f, 1.5f, 1.0f, 0.5f);
	m_pDebugHistoryManager->LayoutHelper("StuckTimer", NULL, showJump, 0, 0.5, 0, 0.5, 5.0f, 2.0f, 1.0f, 1.0f);
	m_pDebugHistoryManager->LayoutHelper("InAirTimer", NULL, showJump, 0, 5, 0, 5, 4.0f, 2.0f, 1.0f, 1.0f);
	m_pDebugHistoryManager->LayoutHelper("InWaterTimer", NULL, showJump, -5, 5, -0.5, 0.5, 4, 3);
	m_pDebugHistoryManager->LayoutHelper("OnGroundTimer", NULL, showJump, 0, 5, 0, 5, 4.0f, 1.0f, 1.0f, 1.0f);
	/**/


	//*
	m_pDebugHistoryManager->LayoutHelper("GroundSlope", NULL, true, 0, 90, 0, 90, 0, 3);
	m_pDebugHistoryManager->LayoutHelper("GroundSlopeMod", NULL, true, 0, 90, 0, 90, 1, 3);
	/**/

		//m_pDebugHistoryManager->LayoutHelper("ZGDashTimer", NULL, showVelo, -20, 20, -0.5, 0.5, 5.0f, 0.5f);
	/*
		m_pDebugHistoryManager->LayoutHelper("StartTimer", NULL, showVelo, -20, 20, -0.5, 0.5, 5.0f, 0.5f);
		m_pDebugHistoryManager->LayoutHelper("DodgeFraction", NULL, showVelo, 0, 1, 0, 1, 5.0f, 1.5f, 1.0f, 0.5f);
		m_pDebugHistoryManager->LayoutHelper("RampFraction", NULL, showVelo, 0, 1, 0, 1, 5.0f, 2.0f, 1.0f, 0.5f);
		m_pDebugHistoryManager->LayoutHelper("ThrustAmp", NULL, showVelo, 0, 5, 0, 5, 5.0f, 2.5f, 1.0f, 0.5f);
	*/
}

void CPlayer::DebugGraph_AddValue(const char* id, float value) const
{
	if (m_pDebugHistoryManager == NULL)
		return;

	if (id == NULL)
		return;

	// NOTE: It's alright to violate the const here. The player is a good common owner for debug graphs,
	// but it's also not non-const in all places, even though graphs might want to be added from those places.
	IDebugHistory* pDH = const_cast<IDebugHistoryManager*>(m_pDebugHistoryManager)->GetHistory(id);
	if (pDH != NULL)
		pDH->AddValue(value);
}

//Try to predict if the player needs to go to crouch stance to pick up a weapon/item
bool CPlayer::NeedToCrouch(const Vec3& pos)
{
	if (IMovementController* pMC = GetMovementController())
	{
		SMovementState state;
		pMC->GetMovementState(state);

		// determine height delta (0 is at player feet ... greater zero is higher and means shorter crouch time)
		float delta = pos.z - GetEntity()->GetWorldPos().z;
		Limit(delta, 0.0f, 0.8f);
		delta /= 0.8f;

		//Maybe this "prediction" is not really accurate...
		//If the player is looking down, probably the item is on the ground
		if (state.aimDirection.z < -0.7f && GetStance() != STANCE_PRONE)
		{
			m_stats.forceCrouchTime = 0.75f * (1.0f - delta);
			return true;
		}
	}

	return false;
}

//------------------------------------------------------------------------

void CPlayer::RemoveAllExplosives(float timeDelay, uint8 typeId)
{
	if (gEnv->bMultiplayer && gEnv->bServer)
	{
		int i = 0;
		int n = 3;

		if (typeId != 0xff)
		{
			i = typeId;
			n = typeId + 1;
		}

		for (int i = 0;i < 3;i++)
		{
			std::list<EntityId>& explosives = m_explosiveList[i];

			for (std::list<EntityId>::iterator it = explosives.begin(); it != explosives.end(); ++it)
			{
				IEntity* pExplosive = gEnv->pEntitySystem->GetEntity(*it);
				if (pExplosive)
					pExplosive->SetTimer(CProjectile::ePTIMER_LIFETIME, (int)timeDelay);
			}
		}
	}
}

void CPlayer::RemoveExplosiveEntity(EntityId entityId)
{
	gEnv->pEntitySystem->RemoveEntity(entityId);
}

void CPlayer::RecordExplosivePlaced(EntityId entityId, uint8 typeId)
{
	int limit = 0;
	bool debug = (g_pGameCVars->g_debugMines != 0);

	if (typeId == 0)
		limit = g_pGameCVars->g_claymore_limit;
	else if (typeId == 1)
		limit = g_pGameCVars->g_avmine_limit;

	std::list<EntityId>& explosives = m_explosiveList[typeId];

	if (limit && explosives.size() >= limit)
	{
		// remove the oldest mine.
		EntityId explosiveId = explosives.front();
		explosives.pop_front();
		if (debug)
			CryLog("%s: Explosive(%d) force removed: %d", GetEntity()->GetName(), typeId, explosiveId);
		gEnv->pEntitySystem->RemoveEntity(explosiveId);
	}
	explosives.push_back(entityId);

	if (debug)
		CryLog("%s: Explosive(%d) placed: %d, now %d", GetEntity()->GetName(), typeId, entityId, explosives.size());
}

void CPlayer::RecordExplosiveDestroyed(EntityId entityId, uint8 typeId)
{
	bool debug = (g_pGameCVars->g_debugMines != 0);

	std::list<EntityId>& explosives = m_explosiveList[typeId];

	std::list<EntityId>::iterator it = std::find(explosives.begin(), explosives.end(), entityId);
	if (it != explosives.end())
	{
		explosives.erase(it);
		if (debug)
			CryLog("%s: Explosive(%d) destroyed: %d, now %d", GetEntity()->GetName(), typeId, entityId, explosives.size());
	}
	else
	{
		if (debug)
			CryLog("%s: Explosive(%d) destroyed but not in list: %d", GetEntity()->GetName(), typeId, entityId);
	}
}

//------------------------------------------------------------------------
void CPlayer::EnterFirstPersonSwimming()
{
	CFists* pFists = static_cast<CFists*>(GetItemByClass(CItem::sFistsClass));
	if (!pFists)
		return;

	COffHand* pOffHand = static_cast<COffHand*>(GetItemByClass(CItem::sOffHandClass));
	//Drop object or NPC
	if (pOffHand)
	{
		if (pOffHand->IsHoldingEntity())
		{
			//Force drop
			if (pOffHand->GetOffHandState() == eOHS_MELEE)
			{
				pOffHand->GetScheduler()->Reset();
				pOffHand->SetOffHandState(eOHS_HOLDING_OBJECT);
			}
			pOffHand->OnAction(GetEntityId(), ActionId("use"), eAAM_OnPress, 0);
			pOffHand->OnAction(GetEntityId(), ActionId("use"), eAAM_OnRelease, 0);
		}
		else if (pOffHand->GetOffHandState() == eOHS_HOLDING_GRENADE)
			pOffHand->FinishAction(eOHA_RESET);
	}

	//Entering the water (select fists...)
	CItem* currentItem = static_cast<CItem*>(GetCurrentItem());
	if (!currentItem)
	{
		//Player has no item selected... just select fists
		pFists->EnableAnimations(false);
		SelectItem(pFists->GetEntityId(), false);
		pFists->EnableAnimations(true);
	}
	else if (pFists->GetEntityId() == currentItem->GetEntityId())
	{
		//Fists already selected
		GetInventory()->SetLastItem(pFists->GetEntityId());
	}
	else
	{
		//Deselect current item and select fists
		currentItem->Select(false);
		pFists->EnableAnimations(false);
		SelectItem(pFists->GetEntityId(), false);
		pFists->EnableAnimations(true);
	}
	pFists->EnterWater(true);
	pFists->RequestAnimState(CFists::eFAS_SWIM_IDLE);

	SendMusicLogicEvent(eMUSICLOGICEVENT_PLAYER_SWIM_ENTER);

}

//------------------------------------------------------------------------
void CPlayer::ExitFirstPersonSwimming()
{
	CFists* pFists = static_cast<CFists*>(GetItemByClass(CItem::sFistsClass));
	if (!pFists)
		return;

	// we probably left water, so reactivate last item
	EntityId lastItemId = GetInventory()->GetLastItem();
	CItem* lastItem = (CItem*)gEnv->pGame->GetIGameFramework()->GetIItemSystem()->GetItem(lastItemId);

	pFists->EnterWater(false);
	pFists->ResetAnimation();
	pFists->GetScheduler()->Reset();
	pFists->RequestAnimState(CFists::eFAS_NOSTATE);
	pFists->RequestAnimState(CFists::eFAS_FIGHT);

	if (GetLinkedVehicle())
		HolsterItem(false);

	if (lastItemId && lastItem && (lastItemId != pFists->GetEntityId()))
	{
		CBinocular* pBinoculars = static_cast<CBinocular*>(GetItemByClass(CItem::sBinocularsClass));
		if ((pBinoculars == NULL) || (pBinoculars->GetEntityId() != lastItemId))
		{
			//Select last item, except binoculars
			pFists->Select(false);
			SelectItem(lastItemId, true);
		}
	}

	if (GetLinkedVehicle())
		HolsterItem(true);

	UpdateFirstPersonSwimmingEffects(false, 0.0f);

	m_bUnderwater = false;

	SendMusicLogicEvent(eMUSICLOGICEVENT_PLAYER_SWIM_LEAVE);
}

//------------------------------------------------------------------------
void CPlayer::UpdateFirstPersonSwimming()
{
	bool swimming = false;

	if (ShouldSwim())
		swimming = true;

	if (m_stats.isOnLadder.Value())
	{
		UpdateFirstPersonSwimmingEffects(false, 0.0f);
		return;
	}

	if (swimming && !m_bSwimming)
	{
		EnterFirstPersonSwimming();
	}
	else if (!swimming && m_bSwimming)
	{
		ExitFirstPersonSwimming();
		m_bSwimming = swimming;
		return;
	}
	else if (swimming && m_bSwimming)
	{
		CFists* pFists = static_cast<CFists*>(GetItemByClass(CItem::sFistsClass));
		if (!pFists)
			return;

		//Retrieve some player info...
		pe_status_dynamics dyn;
		IPhysicalEntity* phys = GetEntity()->GetPhysics();

		// only thing used is dyn.v, which is set to zero by default constructor.
		if (phys)
			phys->GetStatus(&dyn);

		Vec3 direction(0, 0, 1);
		if (IMovementController* pMC = GetMovementController())
		{
			SMovementState state;
			pMC->GetMovementState(state);
			direction = state.aimDirection;
		}

		// dyn.v is zero by default constructor, meaning it's safe to use even if the GetParams call fails.
		bool moving = (dyn.v.GetLengthSquared() > 1.0f);
		float  dotP = dyn.v.GetNormalized().Dot(direction);
		bool underWater = m_stats.headUnderWaterTimer > 0.0f;

		if (moving && fabs_tpl(dotP) > 0.1f)
		{
			if (dotP >= 0.1f)
			{
				CNanoSuit* pSuit = GetNanoSuit();
				if (pSuit && pSuit->GetMode() == NANOMODE_SPEED && m_stats.bSprinting)
					pFists->RequestAnimState(CFists::eFAS_SWIM_SPEED);
				else if (underWater)
					pFists->RequestAnimState(CFists::eFAS_SWIM_FORWARD_UW);
				else
					pFists->RequestAnimState(CFists::eFAS_SWIM_FORWARD);

				m_stats.bSprinting = false;
			}
			else
			{
				pFists->RequestAnimState(CFists::eFAS_SWIM_BACKWARD);
			}
		}
		else
		{
			// idling in water
			if (underWater)
				pFists->RequestAnimState(CFists::eFAS_SWIM_IDLE_UW);
			else
				pFists->RequestAnimState(CFists::eFAS_SWIM_IDLE);
		}

		UpdateFirstPersonSwimmingEffects(false, dyn.v.len2());
	}
	m_bSwimming = swimming;

}
//------------------------------------------------------------------------
void CPlayer::UpdateFirstPersonSwimmingEffects(bool exitWater, float velSqr)
{
	//CScreenEffects *pSE = GetScreenEffects();
	//if (pSE && (((m_stats.headUnderWaterTimer < 0.0f) && m_bUnderwater)||exitWater)) //going in and out of water
	//{
	//	pSE->ClearBlendGroup(14);
	//	CPostProcessEffect *blend = new CPostProcessEffect(GetEntityId(), "WaterDroplets_Amount", 1.0f);
	//	CWaveBlend *wave = new CWaveBlend();
	//	CPostProcessEffect *blend2 = new CPostProcessEffect(GetEntityId(), "WaterDroplets_Amount", 0.0f);
	//	CWaveBlend *wave2 = new CWaveBlend();
	//	pSE->StartBlend(blend, wave, 1.0f/.25f, 14);
	//	pSE->StartBlend(blend2, wave2, 1.0f/3.0f, 14);
	//	SAFE_HUD_FUNC(PlaySound(ESound_WaterDroplets));
	//}
	//else if(pSE && (m_stats.headUnderWaterTimer > 0.0f) && !m_bUnderwater)
	//{
	//	pSE->ClearBlendGroup(14);
	//	CPostProcessEffect *blend = new CPostProcessEffect(GetEntityId(), "WaterDroplets_Amount", 0.0f);
	//	CWaveBlend *wave = new CWaveBlend();
	//	pSE->StartBlend(blend,wave,4.0f,14);
	//	SAFE_HUD_FUNC(PlaySound(ESound_WaterDroplets));
	//}

	//if(velSqr>40.0f && pSE)
	//{
	//	//Only when sprinting in speed mode under water
	//	pSE->ClearBlendGroup(98);
	//	gEnv->p3DEngine->SetPostEffectParam("FilterRadialBlurring_Radius", 0.3f);
	//	gEnv->p3DEngine->SetPostEffectParam("FilterRadialBlurring_Amount", 1.0f);

	//	CPostProcessEffect *pBlur = new CPostProcessEffect(GetEntityId(),"FilterRadialBlurring_Amount", 0.0f);
	//	CLinearBlend *pLinear = new CLinearBlend(1.0f);
	//	pSE->StartBlend(pBlur, pLinear, 1.0f, 98);
	//}

	m_bUnderwater = (m_stats.headUnderWaterTimer > 0.0f);
}

//------------------------------------------------------------------------
void CPlayer::UpdateFirstPersonFists()
{
	if (m_stats.inFreefall.Value())
	{
		return;
	}
	else if (ShouldSwim() || m_bSwimming)
	{
		UpdateFirstPersonSwimming();
		return;
	}

	COffHand* pOffHand = static_cast<COffHand*>(GetItemByClass(CItem::sOffHandClass));
	CFists* pFists = static_cast<CFists*>(GetItemByClass(CItem::sFistsClass));

	if (pFists && pFists->IsSelected() && pOffHand && !pOffHand->IsSelected())
	{

		//Retrieve some player info...
		pe_status_dynamics dyn;
		IPhysicalEntity* phys = GetEntity()->GetPhysics();

		// only thing used is dyn.v, which is set to zero by default constructor.
		if (phys)
			phys->GetStatus(&dyn);

		int stance = GetStance();

		//Select fists state...
		if (pFists->GetCurrentAnimState() == CFists::eFAS_JUMPING && (m_stats.landed || (m_stats.onGround > 0.0001f && m_stats.inAir <= 0.5f)))
			pFists->RequestAnimState(CFists::eFAS_LANDING);

		// dyn.v is zero by default constructor, meaning it's safe to use even if the GetParams call fails.
		if (stance == STANCE_PRONE && GetPlayerInput() &&
			(GetPlayerInput()->GetMoveButtonsState() & CPlayerInput::eMBM_Forward))
			pFists->RequestAnimState(CFists::eFAS_CRAWL);
		else if (stance == STANCE_PRONE)
			pFists->RequestAnimState(CFists::eFAS_RELAXED);
		else if (stance != STANCE_PRONE && pFists->GetCurrentAnimState() == CFists::eFAS_CRAWL)
			pFists->RequestAnimState(CFists::eFAS_RELAXED);


		if (m_stats.bSprinting && stance == STANCE_STAND)
		{
			//m_stats.bSprinting = false;		//Need to do this, or you barely saw the fists on screen...
			pFists->RequestAnimState(CFists::eFAS_RUNNING);
		}
		else if (pFists->GetCurrentAnimState() == CFists::eFAS_RUNNING)
		{
			if (m_stats.jumped)
				pFists->RequestAnimState(CFists::eFAS_JUMPING);
			else
				pFists->RequestAnimState(CFists::eFAS_RELAXED);
		}

	}
}

bool CPlayer::HasHitAssistance()
{
	return m_bHasAssistance;
}

//------------------------------------------------------------------------
int32 CPlayer::GetArmor() const
{
	if (m_pNanoSuit && m_pNanoSuit->GetMode() == NANOMODE_DEFENSE)
		return int32((m_pNanoSuit->GetSuitEnergy() / NANOSUIT_ENERGY) * g_pGameCVars->g_suitArmorHealthValue);
	return 0;
}

//------------------------------------------------------------------------
int32 CPlayer::GetMaxArmor() const
{
	if (m_pNanoSuit && m_pNanoSuit->GetMode() == NANOMODE_DEFENSE)
		return int32(g_pGameCVars->g_suitArmorHealthValue);
	return int32(0);
}

//-----------------------------------------------------------------------
bool CPlayer::CanFire()
{
	//AI can always
	if (!IsPlayer())
		return true;

	//For the player

	float velSqr = m_stats.velocity.len2();

	//1- Player can not fire while sprinting
	if (m_stats.bSprinting && velSqr > 0.2f &&
		GetPlayerInput() && (GetPlayerInput()->GetActions() & ACTION_SPRINT))
		return false;

	//2- Player can not fire while moving in prone
	//if((GetStance()==STANCE_PRONE) && (velSqr>0.03f))
	//{
		//if(GetPlayerInput() && GetPlayerInput()->GetMoveButtonsState()!=0)
			//return false;
	//}

	//3- Player can not fire while his weapon is underwater level
	//	(doesn't apply in vehicles - CVehicleWeapon::CanFire() takes care of this,
	//	 else it breaks in 3rd person view)
	if (!GetLinkedVehicle() && m_stats.worldWaterLevel > m_stats.FPWeaponPos.z)
		return false;

	return true;
}

//-----------------------------------------------------------------------
bool CPlayer::IsSprinting()
{
	//Only for the player
	return (IsPlayer() && m_stats.bSprinting && (GetPlayerInput() && (GetPlayerInput()->GetMoveButtonsState() || (GetPlayerInput()->GetActions() & ACTION_MOVE))));
}

//------------------------------------------------------------------------
IMPLEMENT_RMI(CPlayer, SvRequestUnfreeze)
{
	if (params.delta > 0.0f && params.delta <= 1.0f && GetHealth() > 0)
	{
		SetFrozenAmount(m_frozenAmount - params.delta);

		if (m_frozenAmount <= 0.0f)
			g_pGame->GetGameRules()->FreezeEntity(GetEntityId(), false, false);

		GetGameObject()->ChangedNetworkState(ASPECT_FROZEN);
	}

	return true;
}

//------------------------------------------------------------------------
IMPLEMENT_RMI(CPlayer, SvRequestHitAssistance)
{
	m_bHasAssistance = params.assistance;
	return true;
}

//------------------------------------------------------------------------
IMPLEMENT_RMI(CPlayer, ClEMP)
{
	if (CNanoSuit* pSuit = GetNanoSuit())
	{
		pSuit->Activate(false);
		pSuit->Activate(true, params.time);

		if (IsClient())
		{
			if (CHUD* pHUD = g_pGame->GetHUD())
				pHUD->BreakHUD();
		}
	}

	return true;
}

//------------------------------------------------------------------------
IMPLEMENT_RMI(CPlayer, ClJump)
{
	if (params.strengthJump)
	{
		if (CPlayerMovementController* pPMC = static_cast<CPlayerMovementController*>(GetMovementController()))
			pPMC->StrengthJump(true);
	}

	CMovementRequest request;
	request.SetJump();
	GetMovementController()->RequestMovement(request);

	return true;
}

//------------------------------------------------------------------------
IMPLEMENT_RMI(CPlayer, SvRequestJump)
{
	GetGameObject()->InvokeRMI(ClJump(), params, eRMI_ToOtherClients | eRMI_NoLocalCalls, m_pGameFramework->GetGameChannelId(pNetChannel));
	GetGameObject()->Pulse('bang');

	if (!IsClient())
	{
		if (params.strengthJump)
		{
			if (CPlayerMovementController* pPMC = static_cast<CPlayerMovementController*>(GetMovementController()))
				pPMC->StrengthJump(true);
		}

		CMovementRequest request;
		request.SetJump();
		GetMovementController()->RequestMovement(request);
	}

	return true;
}

//------------------------------------------------------------------------
IMPLEMENT_RMI(CPlayer, SvRequestParachute)
{
	if (!IsClient() && m_parachuteEnabled && (m_stats.inFreefall.Value() == 1))
	{
		ChangeParachuteState(3);
	}
	GetGameObject()->InvokeRMI(CPlayer::ClParachute(), CPlayer::NoParams(), eRMI_ToRemoteClients);

	return true;
}

//-------------------------------------------------------------------------
IMPLEMENT_RMI(CPlayer, ClParachute)
{
	if (!IsClient())
		ChangeParachuteState(3);

	return true;
}

//------------------------------------------------------------------------
void CPlayer::StagePlayer(bool bStage, SStagingParams* pStagingParams /* = 0 */)
{
	if (IsClient() == false)
		return;

	EStance stance = STANCE_NULL;
	bool bLock = false;
	if (bStage == false)
	{
		m_params.vLimitDir.zero();
		m_params.vLimitRangeH = 0.0f;
		m_params.vLimitRangeV = 0.0f;
	}
	else if (pStagingParams != 0)
	{
		bLock = pStagingParams->bLocked;
		m_params.vLimitDir = pStagingParams->vLimitDir;
		m_params.vLimitRangeH = pStagingParams->vLimitRangeH;
		m_params.vLimitRangeV = pStagingParams->vLimitRangeV;
		stance = pStagingParams->stance;
		if (bLock)
		{
			IPlayerInput* pPlayerInput = GetPlayerInput();
			if (pPlayerInput)
				pPlayerInput->Reset();
		}
	}
	else
	{
		bStage = false;
	}

	if (bLock || m_stagingParams.bLocked)
	{
		g_pGameActions->FilterNoMove()->Enable(bLock);
	}
	m_stagingParams.bActive = bStage;
	m_stagingParams.bLocked = bLock;
	m_stagingParams.vLimitDir = m_params.vLimitDir;
	m_stagingParams.vLimitRangeH = m_params.vLimitRangeH;
	m_stagingParams.vLimitRangeV = m_params.vLimitRangeV;
	m_stagingParams.stance = stance;
	if (stance != STANCE_NULL)
		SetStance(stance);
}

void CPlayer::ResetScreenFX()
{
	if (!IsClient())
		return;

	if (GetScreenEffects())
	{
		GetScreenEffects()->ClearBlendGroup(14, true);
		//CPostProcessEffect *blend = new CPostProcessEffect(GetEntity()->GetId(), "WaterDroplets_Amount", 0.0f);
		//CWaveBlend *wave = new CWaveBlend();
		//GetScreenEffects()->StartBlend(blend, wave, 20.0f, 14);

		//reset possible death blur
		GetScreenEffects()->ClearBlendGroup(66, true);
		//reset possible alien fear
		GetScreenEffects()->ClearBlendGroup(15, true);

		//gEnv->p3DEngine->SetPostEffectParam("Global_ColorK", 0.0f);

		//gEnv->p3DEngine->SetPostEffectParam("FilterBlurring_Amount", 0.0f);
		SAFE_HUD_FUNC(ShowDeathFX(0));
	}

	ResetDofFx();
	ResetMotionFx();
}

void CPlayer::ResetFPView()
{
	float defaultFov = 60.0f;
	gEnv->pRenderer->EF_Query(EFQ_DrawNearFov, (INT_PTR)&defaultFov);
	g_pGameCVars->i_offset_front = g_pGameCVars->i_offset_right = g_pGameCVars->i_offset_up = 0.0f;
}

void CPlayer::NotifyObjectGrabbed(bool bIsGrab, EntityId objectId, bool bIsNPC, bool bIsTwoHanded /*= false*/)
{
	CALL_PLAYER_EVENT_LISTENERS(OnObjectGrabbed(this, bIsGrab, objectId, bIsNPC, bIsTwoHanded));

	//Set Player stats
	if (bIsGrab)
	{
		if (bIsNPC)
			m_stats.grabbedHeavyEntity = 2;
		else if (bIsTwoHanded)
			m_stats.grabbedHeavyEntity = 1;
	}
	else if (!bIsGrab)
		m_stats.grabbedHeavyEntity = 0;
}

void CPlayer::StopLoopingSounds()
{
	//stop sounds
	for (int i = (int)ESound_Player_First + 1; i < (int)ESound_Player_Last;++i)
		PlaySound((EPlayerSounds)i, false);
	if (m_pNanoSuit)
	{
		for (int i = (int)NO_SOUND + 1; i < (int)ESound_Suit_Last;++i)
			m_pNanoSuit->PlaySound((ENanoSound)i, 0.0f, true);
	}
}


EntityId	CPlayer::GetGrabbedEntityId() const
{
	CWeapon* pWeapon = static_cast<CWeapon*>(GetItemByClass(CItem::sOffHandClass));
	if (pWeapon)
		return pWeapon->GetHeldEntityId();
	return 0;
}

//----------------------------------------------------------
void CPlayer::SendMusicLogicEvent(EMusicLogicEvents event)
{
	if (IsClient())
		m_pGameFramework->GetMusicLogic()->SetEvent(event);
}

struct RecursionFlagLock
{
	RecursionFlagLock(bool& flag) : m_bFlag(flag) { m_bFlag = true; }
	~RecursionFlagLock() { m_bFlag = false; }
	bool m_bFlag;
};
//----------------------------------------------------------
void CPlayer::OnSoundSystemEvent(ESoundSystemCallbackEvent event, ISound* pSound)
{
	if (m_bVoiceSoundRecursionFlag)
		return;

	RecursionFlagLock recursionFlagLock(m_bVoiceSoundRecursionFlag);

	// called for voice sounds only

	// early returns
	if (event != SOUNDSYSTEM_EVENT_ON_PLAYBACK_STARTED && event != SOUNDSYSTEM_EVENT_ON_PLAYBACK_STOPPED)
		return;

	if (pSound == 0)
		return;

	if (m_pSoundProxy == 0)
		m_pSoundProxy = (IEntitySoundProxy*)(GetEntity()->GetProxy(ENTITY_PROXY_SOUND));

	if (m_pSoundProxy == 0)
		return;

	// is it playing on us?
	ISound* pProxySound = m_pSoundProxy->GetSound(pSound->GetId());
	if (pProxySound != pSound)
		return;

	// some sounds played on the player proxy are not actually player talking, but only played
	// through player's soundproxy for convenience
	// player talking sounds have 'nomad' in their name
	const char* soundName = pSound->GetName();
	if (CryStringUtils::stristr(soundName, "nomad") == 0)
		return;

	if (event == SOUNDSYSTEM_EVENT_ON_PLAYBACK_STARTED)
	{
		// not only loop over known sounds but all sounds on soundproxy
		// stop all player foley sounds and supress further playing
		for (int i = 0; i < ESound_Player_Last; ++i)
		{
			tSoundID soundId = m_sounds[i];
			ISound* pFoleySound = m_pSoundProxy->GetSound(soundId);
			if (pFoleySound && pFoleySound->GetSemantic() == eSoundSemantic_Player_Foley_Voice)
			{
				pFoleySound->Stop();
				m_sounds[i] = 0;
			}
		}

		/* below's code is dangerous, leave commented out until Tomas is back
		   because we can't know if sound proxy actually stops the sound
			 if so, we would NOT have to increase the index, because the sound got removed
			 but currently there is no way of knowing wether the sound got removed or not
		*/
#if 0
		int i = 0;
		while (pProxySound = m_pSoundProxy->GetSoundByIndex(i))
		{
			if (pProxySound->GetSemantic() == eSoundSemantic_Player_Foley_Voice)
				pProxySound->Stop();
			++i;
		}
#endif

		m_bVoiceSoundPlaying = true;
	}
	else
	{
		m_bVoiceSoundPlaying = false;
	}
}

//--------------------------------------------------------
void CPlayer::AnimationEvent(ICharacterInstance* pCharacter, const AnimEventInstance& event)
{
	CActor::AnimationEvent(pCharacter, event);

	//"sound_tp" are sounds that has to be only triggered in thirdperson, never for client
	//Client is supposed to have its own FP sound
	if (IsThirdPerson())
	{
		const char* eventName = event.m_EventName;
		if (gEnv->pSoundSystem && eventName && (_stricmp(eventName, "sound_tp") == 0))
		{
			Vec3 offset(0.0f, 0.0f, 1.0f);
			if (event.m_BonePathName && event.m_BonePathName[0])
			{
				ISkeletonPose* pSkeletonPose = (pCharacter ? pCharacter->GetISkeletonPose() : 0);

				int id = (pSkeletonPose ? pSkeletonPose->GetJointIDByName(event.m_BonePathName) : -1);
				if (pSkeletonPose && id >= 0)
				{
					QuatT boneQuat(pSkeletonPose->GetAbsJointByID(id));
					offset = boneQuat.t;
				}
			}

			int flags = FLAG_SOUND_DEFAULT_3D;
			if (strchr(event.m_CustomParameter, ':') == NULL)
				flags |= FLAG_SOUND_VOICE;

			if (IEntitySoundProxy* pSoundProxy = static_cast<IEntitySoundProxy*>(GetEntity()->GetProxy(ENTITY_PROXY_SOUND)))
				pSoundProxy->PlaySound(event.m_CustomParameter, offset, FORWARD_DIRECTION, flags, eSoundSemantic_Animation, 0, 0);
		}
	}

}

void CPlayer::SetPainEffect(float progress /* = 0.0f */)
{
	if (!IsClient())
		return;

	I3DEngine* pEngine = gEnv->p3DEngine;

	if (progress < 0.0f)
	{
		pEngine->SetPostEffectParam("Global_User_ColorC", 0.0f);
		pEngine->SetPostEffectParam("FilterRadialBlurring_Amount", 0.0f);
		pEngine->SetPostEffectParam("ScreenCondensation_Amount", 0.0f);
	}
	else
	{
		float now = gEnv->pTimer->GetFrameStartTime().GetSeconds();
		float delta = now - m_merciTimeLastHit;

		if (m_merciTimeLastHit != 0 && delta <= 1.0f)		//hit spike
		{
			//if(delta < 0.25f)
			//	progress = progress + (delta * 2.0f);
			//else
			progress = progress + 0.5f - delta * 0.5;
		}

		pEngine->SetPostEffectParam("Global_User_ColorC", -0.4f * progress);

		pEngine->SetPostEffectParam("FilterRadialBlurring_Amount", progress);
		pEngine->SetPostEffectParam("FilterRadialBlurring_ScreenPosX", 0.5f);
		pEngine->SetPostEffectParam("FilterRadialBlurring_ScreenPosY", 0.5f);
		pEngine->SetPostEffectParam("FilterRadialBlurring_Radius", 0.6f);

		pEngine->SetPostEffectParam("ScreenCondensation_Amount", progress * 0.5f);
		pEngine->SetPostEffectParam("ScreenCondensation_CenterAmount", 1.0f);
	}

}

void CPlayer::UpdateDraw()
{
	bool hideMaster = m_hideMaster;
	bool hideActor = m_hideActor;

	const bool thirdPersonMode = m_stats.isThirdPerson;

	if (thirdPersonMode)
	{
		hideMaster = false;
		hideActor = false;
	}
	else
	{
		CWeapon* pWeapon = GetCurrentWeapon(!IsClient()); //on remote players we need to check vehicleweapon too
		if (pWeapon)
		{
			if (IsClient())
			{
				hideMaster = pWeapon->IsUsed();
			}
			else
			{
				hideActor = pWeapon->IsUsed(); 
			}
		}
	}

	static constexpr std::string_view deadAttachments[] = { "head", "helmet", "eye_left", "eye_right", "glasses"};
	// AI or third person, show all
	if (!IsFpSpectatorTarget() && (m_stats.isHidden.Value() || GetSpectatorMode() != eASM_None))
	{
		DrawSlot(0, 0);
	}
	else if ((!IsClient() && !IsFpSpectatorTarget()) || thirdPersonMode || m_stats.isOnLadder.Value())
	{
		DrawSlot(0, 1);
		// Show all
		HideAllAttachments(0, false, false);

		// Hide head if we are on a ladder and third person is not set
		if (IsClient() && m_stats.isOnLadder.Value() && !thirdPersonMode)
		{
			for (const auto& attachment : deadAttachments)
			{
				HideAttachment(0, attachment.data(), true, false);
			}
		}
	}
	else
	{
		const bool ghostPit = IsGhostPit();

		if (hideActor)
		{
			DrawSlot(0, 0);
		}
		else if (!IsFpSpectatorTarget() && ((m_stats.followCharacterHead.Value() == 1 || (m_pGrabHandler && m_pGrabHandler->GetStats() && m_pGrabHandler->GetStats()->grabId) || (GetLinkedVehicle() && !ghostPit))))
		{
			DrawSlot(0, 1);
			// First show all
			HideAllAttachments(0, false, false);
			// Then hide the necessary
			for (const auto& attachment : deadAttachments)
			{
				HideAttachment(0, attachment.data(), true, false);
			}
		}
		else if ((m_stats.firstPersonBody.Value() > 0) && !ghostPit)
		{
			const bool isFp3p = IsFp3pModel();
			if (!isFp3p)
			{
				DrawSlot(0, 0); //hide actor
			}
			else
			{
				DrawSlot(0, 1);

				// Hide attachments for the body first person model
				HideAllAttachments(0, true, false);
			}
		}
		else
		{
			DrawSlot(0, 0);
		}
	}

	if (ICharacterInstance* pCharacter = GetEntity()->GetCharacter(0))
	{
		pCharacter->HideMaster(hideMaster ? 1 : 0);

		UpdateCharacter(pCharacter);
	}

	const bool hide = !m_ParachuteOpen;
	HideAttachment(0, m_parachuteAttachmentName.data(), hide, hide);
}

void CPlayer::UpdateCharacter(ICharacterInstance *pCharacter, bool characterLoad)
{
	IAttachmentManager* pIAttachmentManager = pCharacter ? pCharacter->GetIAttachmentManager() : nullptr;
	if (!pIAttachmentManager)
		return;

	const int attachmentCount = pIAttachmentManager->GetAttachmentCount();
	if (attachmentCount != m_lastAttachmentCount)
	{
		m_lastAttachmentCount = attachmentCount;

		if (characterLoad || GetPhysicsProfile() != eAP_Alive)
		{
			return;
		}

		IAnimationGraphState* pGraphState = GetAnimationGraphState();
		if (pGraphState)
		{
			pGraphState->SetInput(m_inputPseudoSpeed, 0.0f);
			pGraphState->Update();
		}
	}
}

void CPlayer::UpdateScreenFrost()
{
	// Get the frozen amount
	const float frozenAmount = GetFrozenAmount();
	// Determine if we should apply frost
	bool doFrost = m_stats.isFrozen.Value() || (frozenAmount > 0.05f && !gEnv->bMultiplayer);
	bool isClient = IsClient();

	if (doFrost && frozenAmount < 1.0f)
	{
		if (gEnv->bMultiplayer)
		{
			doFrost = false;
		}
	}

	if (doFrost)
	{
		if (m_stats.isFrozen.Value())
		{
			m_params.speedMultiplier = 1.0f - frozenAmount;
		}

		if (isClient)
		{
			// Set screen effects for frost
			gEnv->p3DEngine->SetPostEffectParam("ScreenFrost_CenterAmount", 1.0f);
			gEnv->p3DEngine->SetPostEffectParam("ScreenFrost_Amount", std::min(1.0f, 1.5f * frozenAmount));
		}
	}
	else if (isClient && m_prevFrozenAmount > 0.1f && frozenAmount <= 0.1f)
	{
		// Clear screen effects for frost
		gEnv->p3DEngine->SetPostEffectParam("ScreenFrost_CenterAmount", 0.0f);
		gEnv->p3DEngine->SetPostEffectParam("ScreenFrost_Amount", 0.0f);
	}

	// Update previous frozen amount
	m_prevFrozenAmount = frozenAmount;
}

void CPlayer::UpdateScreenEffects(float frameTime)
{
	// Temperature camo effect
	float frostScale = 1.0f;
	if (!m_camoState)
		frostScale = -1.0f;

	if (m_camoFading)
	{
		float curFrost = 0.0f;
		gEnv->p3DEngine->GetPostEffectParam("ScreenFrost_Amount", curFrost);

		const float maxFrost = 0.5f;
		const float frostRate = maxFrost / 2.0f * frostScale;
		const float frostDelta = frostRate * frameTime;
		curFrost += frostDelta;
		curFrost = std::clamp(curFrost, 0.0f, 1.0f);

		if (curFrost <= 0.01f)
			curFrost = 0.0f;

		gEnv->p3DEngine->SetPostEffectParam("ScreenFrost_Amount", curFrost);
		gEnv->p3DEngine->SetPostEffectParam("ScreenFrost_CenterAmount", 1.0f - curFrost);

		if (curFrost == 0.0f || curFrost == 1.0f)
		{
			m_camoFading = false;
			if (curFrost == 0.0f)
				gEnv->p3DEngine->SetPostEffectParam("ScreenFrost_Amount", 0.0f);
		}
	}

	static ICVar* pMotionBlurCVar = gEnv->pConsole->GetCVar("cl_motionBlur");
	static ICVar* pSprintBlurCVar = gEnv->pConsole->GetCVar("cl_sprintBlur");

	m_blurType = pMotionBlurCVar->GetIVal();

	float speed = m_stats.speedFlat;
	float minSpeed = GetStanceInfo(STANCE_STAND)->maxSpeed;

	float viewBlur = m_viewBlur;
	viewBlur = max(0.0f, viewBlur - frameTime);
	m_viewBlur = viewBlur;

	if (viewBlur > 0.001f)
	{
		float blurAmount = m_viewBlurAmt;
		SetMotionFxMask(nullptr);
		SetMotionFxAmount(blurAmount, 2.5f);
	}
	else if (m_stats.onGround > 0.1f && speed > minSpeed)
	{
		float maxSpeed = minSpeed * m_params.sprintMultiplier;
		float blurAmount = (speed - minSpeed) / (maxSpeed - minSpeed) * pSprintBlurCVar->GetFVal();
		SetMotionFxMask("textures/player/motionblur_mask.dds");
		SetMotionFxAmount(blurAmount, 2.5f);
	}
	else
	{
		SetMotionFxAmount(0.0f, 4.0f);
	}

	UpdateDofFx(frameTime);
	UpdateMotionFx(frameTime);
}

void CPlayer::SetDofFxLimits(float focusmin, float focusmax, float focuslim, float speed)
{
	if (speed > 0.0f)
	{
		m_dof_distance_speed = speed;
		m_target_dof_min = focusmin;
		m_target_dof_max = focusmax;
		m_target_dof_lim = focuslim;
	}
	else
	{
		m_dof_distance_speed = 0.0f;
		m_current_dof_min = focusmin;
		m_current_dof_max = focusmax;
		m_current_dof_lim = focuslim;
		m_target_dof_min = focusmin;
		m_target_dof_max = focusmax;
		m_target_dof_lim = focuslim;
		gEnv->p3DEngine->SetPostEffectParam("Dof_FocusRange", -1);
		gEnv->p3DEngine->SetPostEffectParam("Dof_FocusMin", focusmin);
		gEnv->p3DEngine->SetPostEffectParam("Dof_FocusMax", focusmax);
		gEnv->p3DEngine->SetPostEffectParam("Dof_FocusLimit", focuslim);
	}
}

void CPlayer::SetDofFxMask(const char* texName)
{
	if (texName)
	{
		gEnv->p3DEngine->SetPostEffectParam("Dof_UseMask", 1);
		gEnv->p3DEngine->SetPostEffectParamString("Dof_MaskTexName", texName);
	}
	else
	{
		gEnv->p3DEngine->SetPostEffectParam("Dof_UseMask", 0);
	}
}

void CPlayer::SetDofFxAmount(float amount, float speed)
{
	if (speed > 0.0f)
	{
		m_dof_amount_speed = speed;
		m_target_dof_amount = amount;
	}
	else
	{
		m_dof_amount_speed = 0.0f;
		m_current_dof_amount = amount;
		m_target_dof_amount = amount;

		ApplyDofFxAmount(amount);
	}
}

void CPlayer::ApplyDofFxAmount(float amount)
{
	gEnv->p3DEngine->SetPostEffectParam("Dof_BlurAmount", amount);

	if (amount <= 0.075f)
		gEnv->p3DEngine->SetPostEffectParam("Dof_Active", 0);
	else
		gEnv->p3DEngine->SetPostEffectParam("Dof_Active", 1);
}

void CPlayer::ApplyDofFxLimits(float focusmin, float focusmax, float focuslim)
{
	gEnv->p3DEngine->SetPostEffectParam("Dof_FocusRange", -1);
	gEnv->p3DEngine->SetPostEffectParam("Dof_FocusMin", focusmin);
	gEnv->p3DEngine->SetPostEffectParam("Dof_FocusMax", focusmax);
	gEnv->p3DEngine->SetPostEffectParam("Dof_FocusLimit", focuslim);
}

void CPlayer::ResetDofFx(float speed)
{
	if (speed > 0.0f)
	{
		m_dof_amount_speed = speed;
		m_dof_distance_speed = speed;

		m_target_dof_min = 0.0f;
		m_target_dof_max = 2000.0f;
		m_target_dof_lim = 2500.0f;
		m_target_dof_amount = 0.0f;
	}
	else
	{
		m_dof_amount_speed = 0.0f;
		m_dof_distance_speed = 0.0f;

		m_target_dof_min = 0.0f;
		m_target_dof_max = 2000.0f;
		m_target_dof_lim = 2500.0f;
		m_target_dof_amount = 0.0f;

		m_current_dof_min = 0.0f;
		m_current_dof_max = 2000.0f;
		m_current_dof_lim = 2500.0f;
		m_current_dof_amount = 0.0f;

		ApplyDofFxLimits(m_current_dof_min, m_current_dof_max, m_current_dof_lim);
		ApplyDofFxAmount(0.0f);
	}
}

void CPlayer::UpdateDofFx(float frameTime)
{
	//if (m_dof_amount_speed <= 0.0f)
	//{
	//	ResetDofFx();
	//}

	// Update dof amount
	float curr_dof_amt = m_current_dof_amount;
	float target_dof_amt = m_target_dof_amount;

	if (curr_dof_amt != target_dof_amt)
	{
		m_current_dof_amount = DofInterpolate(curr_dof_amt, target_dof_amt, m_dof_amount_speed, frameTime);
		ApplyDofFxAmount(m_current_dof_amount);
	}

	// Update dof distances
	bool changelimits = false;

	float curr_dof_min = m_current_dof_min;
	float target_dof_min = m_target_dof_min;

	float curr_dof_max = m_current_dof_max;
	float target_dof_max = m_target_dof_max;

	float curr_dof_lim = m_current_dof_lim;
	float target_dof_lim = m_target_dof_lim;

	if (curr_dof_min != target_dof_min)
	{
		m_current_dof_min = DofInterpolate(curr_dof_min, target_dof_min, m_dof_distance_speed, frameTime);
		changelimits = true;
	}

	if (curr_dof_max != target_dof_max)
	{
		m_current_dof_max = DofInterpolate(curr_dof_max, target_dof_max, m_dof_distance_speed, frameTime);
		changelimits = true;
	}

	if (curr_dof_lim != target_dof_lim)
	{
		m_current_dof_lim = DofInterpolate(curr_dof_lim, target_dof_lim, m_dof_distance_speed, frameTime);
		changelimits = true;
	}

	if (changelimits)
	{
		ApplyDofFxLimits(m_current_dof_min, m_current_dof_max, m_current_dof_lim);
	}
}

void CPlayer::SetMotionFxAmount(float amount, float speed)
{
	if (m_blurType == 0)
	{
		gEnv->p3DEngine->SetPostEffectParam("MotionBlur_Active", 0);
	}

	// Accumulation based
	if (m_blurType == 1)
	{
		gEnv->p3DEngine->SetPostEffectParam("MotionBlur_Type", 0);
		if (speed > 0)
		{
			m_mblur_amount_speed = speed;
			m_target_mblur_amount = amount;
		}
		else
		{
			m_mblur_amount_speed = 0.0f;
			m_current_mblur_amount = amount;
			m_target_mblur_amount = amount;
			gEnv->p3DEngine->SetPostEffectParam("MotionBlur_Amount", amount);
		}

		if (amount < 0.075f)
		{
			gEnv->p3DEngine->SetPostEffectParam("MotionBlur_Active", 0);
		}
		else
		{
			gEnv->p3DEngine->SetPostEffectParam("MotionBlur_Active", 1);
		}
	}

	// Velocity based
	if (m_blurType == 2)
	{
		amount = std::clamp(amount, 0.0f, 1.0f);
		amount *= amount;
		gEnv->p3DEngine->SetPostEffectParam("MotionBlur_Type", 1);
		gEnv->p3DEngine->SetPostEffectParam("MotionBlur_Quality", 2);

		if (speed > 0.0f)
		{
			m_mblur_amount_speed = speed;
			m_target_mblur_amount = amount;
		}
		else
		{
			m_mblur_amount_speed = 0.0f;
			m_current_mblur_amount = amount;
			m_target_mblur_amount = amount;

			gEnv->p3DEngine->SetPostEffectParam("MotionBlur_CameraSphereScale", 2.0f * amount);
			gEnv->p3DEngine->SetPostEffectParam("MotionBlur_VectorsScale", 1.5f * amount);
		}
	}
}

void CPlayer::SetMotionFxMask(const char* texName)
{
	if (m_blurType == 1)
	{
		if (texName)
		{
			gEnv->p3DEngine->SetPostEffectParam("MotionBlur_UseMask", 1);
			gEnv->p3DEngine->SetPostEffectParamString("MotionBlur_MaskTexName", texName);
		}
		else
		{
			gEnv->p3DEngine->SetPostEffectParam("MotionBlur_UseMask", 0);
		}
	}
}

void CPlayer::ResetMotionFx()
{
	m_viewBlur = 0.0f;
	m_viewBlurAmt = 0.0f;

	m_mblur_amount_speed = 0.0f;
	m_target_mblur_amount = 0.0f;
	m_current_mblur_amount = 0.0f;
	SetMotionFxAmount(0.0f);
	gEnv->p3DEngine->SetPostEffectParam("MotionBlur_Active", 0);
}

void CPlayer::UpdateMotionFx(float frameTime)
{
	if (m_mblur_amount_speed <= 0.0f)
	{
		ResetMotionFx();
	}

	// Update motion blur amount
	float curr_mblur_amt = m_current_mblur_amount;
	float target_mblur_amt = m_target_mblur_amount;

	if (curr_mblur_amt != target_mblur_amt)
	{
		m_current_mblur_amount = MBlurInterpolate(curr_mblur_amt, target_mblur_amt, m_mblur_amount_speed, frameTime);
		SetMotionFxAmount(m_current_mblur_amount);
	}
}

// Helper functions for interpolation
float CPlayer::DofInterpolate(float curr, float target, float speed, float frameTime)
{
	float dt = target - curr;
	if (fabs(dt) > 0.005f)
	{
		return curr + min(frameTime * speed, 1.0f) * dt;
	}
	else
	{
		return target;
	}
}

float CPlayer::MBlurInterpolate(float curr, float target, float speed, float frameTime)
{
	float dt = target - curr;
	if (fabs(dt) > 0.005f)
	{
		return curr + min(frameTime * speed, 1.0f) * dt;
	}
	else
	{
		return target;
	}
}

void CPlayer::UpdateModelChangeInVehicle()
{
	const EntityId vehicleId = GetVehicleRelinkUpdateId();
	if (vehicleId)
	{
		LinkToVehicle(vehicleId);

		IVehicle* pVehicle = m_pGameFramework->GetIVehicleSystem()->GetVehicle(vehicleId);
		if (pVehicle)
		{
			IVehicleSeat* pSeat = pVehicle->GetSeatForPassenger(GetEntityId());
			if (pSeat)
			{
				pSeat->ForceAnimGraphInputs();

				HolsterItem(false);
				HolsterItem(true);

			}
		}

		SetVehicleRelinkUpdateId(0);
	}
}

void CPlayer::OnObjectEvent(ObjectEvent evnt, const EntityId objectId)
{
	if (evnt == ObjectEvent::GRAB)
	{
		COffHand* pOffHand = static_cast<COffHand*>(GetItemByClass(CItem::sOffHandClass));
		if (pOffHand)
		{
			pOffHand->PickUpObject_MP(this, objectId);
		}
	}
	else if (evnt == ObjectEvent::THROW)
	{
		COffHand* pOffHand = static_cast<COffHand*>(GetItemByClass(CItem::sOffHandClass));
		if (pOffHand)
		{
			pOffHand->ThrowObject_MP(this, objectId);
		}
	}
}

void CPlayer::PlayAnimation(const char* animationName, float speed /*= 1.0f*/, bool loop /*= false*/, bool noBlend /*= false*/, int layerID /*= 0*/)
{
	ICharacterInstance* pCharInstance = GetEntity()->GetCharacter(0);
	if (!pCharInstance)
	{
		return;
	}

	ISkeletonAnim* pSkeletonAnim = pCharInstance->GetISkeletonAnim();
	if (!pSkeletonAnim)
	{
		return;
	}

	// Prepare animation parameters
	CryCharAnimationParams params;
	float blend = noBlend ? 0.0f : 0.125f; // Default blend time
	params.m_fTransTime = blend;
	params.m_fLayerBlendIn = 0.0f; // No layer blending for simplicity
	params.m_nLayerID = layerID; // Layer ID for this animation
	params.m_nFlags = loop ? CA_LOOP_ANIMATION : 0; // Set looping if needed

	const char* fixedResourceName = animationName;
	if (!fixedResourceName || !*fixedResourceName)
	{
		return;
	}

	// Start the animation
	pSkeletonAnim->StartAnimation(fixedResourceName, nullptr, nullptr, nullptr, params);
}

bool CPlayer::IsStanceInputValid(int stance) const
{
	// Valid actionable stance range: STANCE_STAND (0) .. STANCE_LAST-1
	return (stance >= static_cast<int>(STANCE_STAND) &&
		stance < static_cast<int>(STANCE_LAST));
}
