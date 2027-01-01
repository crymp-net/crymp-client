/*************************************************************************
  Crytek Source File.
  Copyright (C), Crytek Studios, 2001-2004.
 -------------------------------------------------------------------------
  $Id$
  $DateTime$

 -------------------------------------------------------------------------
  History:
  - 7:10:2004   14:19 : Created by Márcio Martins

*************************************************************************/
#include "CryCommon/CrySystem/ISystem.h"
#include "ScriptBind_Actor.h"
#include "Actor.h"
#include "CryCommon/CryAction/IMovementController.h"
#include "CryGame/Items/Item.h"
#include "CryGame/HUD/HUD.h"
#include "CryGame/Game.h"
#include "Player/Player.h"
#include "Alien/Alien.h"
#include "CryGame/GameCVars.h"
#include "CryGame/Items/Weapons/OffHand.h"

#include "CryCommon/CryAction/IGameFramework.h"
#include "CryCommon/CryAction/IVehicleSystem.h"
#include "CryCommon/CryAction/IGameObject.h"
#include "CryCommon/CryAction/IWorldQuery.h"
#include "CryCommon/CryMath/Cry_Geo.h"
#include "CryCommon/CryEntitySystem/IEntitySystem.h"

#include "CryMP/Client/Client.h"
#include "CryMP/Client/HandGripRegistry.h"

//------------------------------------------------------------------------
CScriptBind_Actor::CScriptBind_Actor(ISystem* pSystem)
	: m_pSystem(pSystem),
	m_pGameFW(pSystem->GetIGame()->GetIGameFramework())
{
	Init(pSystem->GetIScriptSystem(), pSystem, 1);

	//////////////////////////////////////////////////////////////////////////
	// Init tables.
	//////////////////////////////////////////////////////////////////////////
	m_pParams.Create(m_pSS);

#undef SCRIPT_REG_CLASSNAME
#define SCRIPT_REG_CLASSNAME &CScriptBind_Actor::

	SCRIPT_REG_FUNC(DumpActorInfo);
	SCRIPT_REG_FUNC(SetViewAngleOffset);
	SCRIPT_REG_FUNC(GetViewAngleOffset);
	SCRIPT_REG_FUNC(Revive);
	SCRIPT_REG_FUNC(Kill);
	SCRIPT_REG_FUNC(RagDollize);
	SCRIPT_REG_FUNC(SetStats);
	SCRIPT_REG_FUNC(SetParams);
	SCRIPT_REG_FUNC(GetParams);
	SCRIPT_REG_FUNC(GetHeadPos);
	SCRIPT_REG_FUNC(GetHeadDir);
	SCRIPT_REG_FUNC(PostPhysicalize);
	SCRIPT_REG_FUNC(GetChannel);
	SCRIPT_REG_FUNC(IsPlayer);
	SCRIPT_REG_FUNC(IsLocalClient);
	SCRIPT_REG_FUNC(LinkToEntity);
	SCRIPT_REG_TEMPLFUNC(GetLinkedVehicleId, "");
	SCRIPT_REG_FUNC(LinkToVehicle);
	SCRIPT_REG_FUNC(LinkToVehicleRemotely);
	SCRIPT_REG_FUNC(IsGhostPit);
	SCRIPT_REG_FUNC(IsFlying);
	SCRIPT_REG_TEMPLFUNC(SetAngles, "vAngles");
	SCRIPT_REG_FUNC(GetAngles);
	SCRIPT_REG_TEMPLFUNC(AddAngularImpulse, "vAngular,deceleration,duration");
	SCRIPT_REG_TEMPLFUNC(SetViewLimits, "dir,rangeH,rangeV");
	SCRIPT_REG_TEMPLFUNC(PlayAction, "action,extension");
	SCRIPT_REG_TEMPLFUNC(SimulateOnAction, "action,mode,value");
	SCRIPT_REG_TEMPLFUNC(SetMovementTarget, "pos,target,up,speed");
	SCRIPT_REG_TEMPLFUNC(CameraShake, "amount,duration,frequency,pos");
	SCRIPT_REG_TEMPLFUNC(SetViewShake, "shakeAngle, shakeShift, duration, frequency, randomness");
	SCRIPT_REG_FUNC(VectorToLocal);
	SCRIPT_REG_TEMPLFUNC(EnableAspect, "aspects, enable");
	SCRIPT_REG_TEMPLFUNC(SetExtensionActivation, "extension,bActivate");
	SCRIPT_REG_TEMPLFUNC(SetExtensionParams, "extension,params");
	SCRIPT_REG_TEMPLFUNC(GetExtensionParams, "extension,params");

	SCRIPT_REG_TEMPLFUNC(SetInventoryAmmo, "ammo, amount");
	SCRIPT_REG_TEMPLFUNC(AddInventoryAmmo, "ammo, amount");
	SCRIPT_REG_TEMPLFUNC(GetInventoryAmmo, "ammo");

	SCRIPT_REG_TEMPLFUNC(SetHealth, "health");
	SCRIPT_REG_TEMPLFUNC(DamageInfo, "shooterID, targetID, weaponID, damage, damageType");
	SCRIPT_REG_TEMPLFUNC(SetMaxHealth, "health");
	SCRIPT_REG_FUNC(GetHealth);
	SCRIPT_REG_FUNC(GetMaxHealth);
	SCRIPT_REG_FUNC(GetArmor);
	SCRIPT_REG_FUNC(GetMaxArmor);
	SCRIPT_REG_FUNC(GetFrozenAmount);
	SCRIPT_REG_TEMPLFUNC(AddFrost, "frost");

	SCRIPT_REG_TEMPLFUNC(SetPhysicalizationProfile, "profile");
	SCRIPT_REG_TEMPLFUNC(GetPhysicalizationProfile, "");

	SCRIPT_REG_TEMPLFUNC(GetClosestAttachment, "characterSlot, testPos, maxDistance, suffix");
	SCRIPT_REG_TEMPLFUNC(AttachVulnerabilityEffect, "characterSlot, partid, hitPos, radius, effect, attachmentIdentifier");
	SCRIPT_REG_TEMPLFUNC(ResetVulnerabilityEffects, "characterSlot");
	SCRIPT_REG_TEMPLFUNC(GetCloseColliderParts, "characterSlot, hitPos, radius");
	SCRIPT_REG_TEMPLFUNC(QueueAnimationState, "animationState");
	SCRIPT_REG_TEMPLFUNC(ChangeAnimGraph, "graph, layer");
	SCRIPT_REG_TEMPLFUNC(CreateCodeEvent, "params");
	SCRIPT_REG_FUNC(GetCurrentAnimationState);
	SCRIPT_REG_TEMPLFUNC(SetAnimationInput, "name,value");
	SCRIPT_REG_TEMPLFUNC(TrackViewControlled, "characterSlot");
	SCRIPT_REG_TEMPLFUNC(SetSpectatorMode, "mode, target");
	SCRIPT_REG_TEMPLFUNC(GetSpectatorMode, "");
	SCRIPT_REG_TEMPLFUNC(GetSpectatorTarget, "");

	SCRIPT_REG_TEMPLFUNC(Fall, "hitPosX, hitPosY, hitPosZ");
	SCRIPT_REG_FUNC(IsFallen);
	SCRIPT_REG_FUNC(GetFallenTime);
	SCRIPT_REG_TEMPLFUNC(LooseHelmet, "hitDir, hitPos, simulate");
	SCRIPT_REG_TEMPLFUNC(GoLimp, "");
	SCRIPT_REG_TEMPLFUNC(StandUp, "");

	SCRIPT_REG_TEMPLFUNC(ActivateNanoSuit, "on");
	SCRIPT_REG_TEMPLFUNC(SetNanoSuitMode, "mode");
	SCRIPT_REG_FUNC(GetNanoSuitMode);
	SCRIPT_REG_FUNC(GetNanoSuitEnergy);
	SCRIPT_REG_TEMPLFUNC(SetNanoSuitEnergy, "energy");
	SCRIPT_REG_TEMPLFUNC(PlayNanoSuitSound, "sound");
	SCRIPT_REG_TEMPLFUNC(NanoSuitHit, "damage");

	//------------------------------------------------------------------------
	// NETWORK
	//------------------------------------------------------------------------
	SCRIPT_REG_TEMPLFUNC(CheckInventoryRestrictions, "itemClassName");
	SCRIPT_REG_TEMPLFUNC(CheckVirtualInventoryRestrictions, "inventory, itemClassName");
	SCRIPT_REG_TEMPLFUNC(HolsterItem, "holster");
	SCRIPT_REG_TEMPLFUNC(DropItem, "itemId");
	SCRIPT_REG_TEMPLFUNC(PickUpItem, "itemId");

	SCRIPT_REG_TEMPLFUNC(SelectItemByName, "");
	SCRIPT_REG_TEMPLFUNC(SelectItem, "");
	SCRIPT_REG_TEMPLFUNC(SelectLastItem, "");

	SCRIPT_REG_TEMPLFUNC(SelectItemByNameRemote, "itemClassName");

	//------------------------------------------------------------------------

	SCRIPT_REG_TEMPLFUNC(CreateIKLimb, "slot,limbName,rootBone,midBone,endBone,flags");

	SCRIPT_REG_TEMPLFUNC(ResetScores, "");
	SCRIPT_REG_TEMPLFUNC(RenderScore, "");

	SCRIPT_REG_TEMPLFUNC(SetSearchBeam, "dir");

	
	//CryMP:
	SCRIPT_REG_TEMPLFUNC(EnableThirdPerson, "");
	SCRIPT_REG_TEMPLFUNC(IsThirdPerson, "");
	SCRIPT_REG_TEMPLFUNC(SetDeathCamTarget, "");
	SCRIPT_REG_FUNC(GetFlyMode);
	SCRIPT_REG_FUNC(GetPhysicalColliderMode);
	SCRIPT_REG_FUNC(GetLookAtEntity);
	SCRIPT_REG_TEMPLFUNC(GetLookAtPoint, "");
	SCRIPT_REG_TEMPLFUNC(SetHeldObjectOffsets, "");

	// AI execution bridge and pathfinding/physics helpers (used by AdditionalScripts/BAI.lua)
	SCRIPT_REG_TEMPLFUNC(SetAIControl, "moveDir, lookPos, aimPos, firePos, hasFireTarget, wantFire, wantSprint, wantJump");
	SCRIPT_REG_TEMPLFUNC(ClearAIControl, "");
	SCRIPT_REG_FUNC(FindAIPath);
	SCRIPT_REG_TEMPLFUNC(SteerAI, "desiredDir, preferSign, probeDist");
	SCRIPT_REG_TEMPLFUNC(FindAIEscapeDir, "preferredDir, preferSign");
	SCRIPT_REG_TEMPLFUNC(ApplyAITurretAvoidance, "moveDir, teamId");
	SCRIPT_REG_TEMPLFUNC(IsPointGuardedByEnemyTurret, "pos, teamId");
	SCRIPT_REG_TEMPLFUNC(HasAILOS, "targetPos, maxDist, targetId");
	SCRIPT_REG_TEMPLFUNC(SetAIAllowVehicles, "allow");
	SCRIPT_REG_TEMPLFUNC(EnterAIVehicle, "vehicleId, driverOnly");
	SCRIPT_REG_TEMPLFUNC(ExitAIVehicle, "force");
	SCRIPT_REG_TEMPLFUNC(SetAIDriveControl, "targetPos, desiredSpeed, wantExit");
	SCRIPT_REG_TEMPLFUNC(GetAIVehicleInfo, "vehicleId");

	m_pSS->SetGlobalValue("STANCE_PRONE", STANCE_PRONE);
	m_pSS->SetGlobalValue("STANCE_CROUCH", STANCE_CROUCH);
	m_pSS->SetGlobalValue("STANCE_STAND", STANCE_STAND);
	m_pSS->SetGlobalValue("STANCE_RELAXED", STANCE_RELAXED);
	m_pSS->SetGlobalValue("STANCE_STEALTH", STANCE_STEALTH);
	m_pSS->SetGlobalValue("STANCE_SWIM", STANCE_SWIM);
	m_pSS->SetGlobalValue("STANCE_ZEROG", STANCE_ZEROG);

	m_pSS->SetGlobalValue("ZEROG_AREA_ID", ZEROG_AREA_ID);

	m_pSS->SetGlobalValue("IKLIMB_LEFTHAND", IKLIMB_LEFTHAND);
	m_pSS->SetGlobalValue("IKLIMB_RIGHTHAND", IKLIMB_RIGHTHAND);

	m_pSS->SetGlobalValue("NANOMODE_SPEED", NANOMODE_SPEED);
	m_pSS->SetGlobalValue("NANOMODE_STRENGTH", NANOMODE_STRENGTH);
	m_pSS->SetGlobalValue("NANOMODE_CLOAK", NANOMODE_CLOAK);
	m_pSS->SetGlobalValue("NANOMODE_DEFENSE", NANOMODE_DEFENSE);
	m_pSS->SetGlobalValue("NANOSUIT_ENERGY", NANOSUIT_ENERGY);
}

//------------------------------------------------------------------------
CScriptBind_Actor::~CScriptBind_Actor()
{
}

//------------------------------------------------------------------------
void CScriptBind_Actor::AttachTo(CActor* pActor)
{
	IScriptTable* pScriptTable = pActor->GetEntity()->GetScriptTable();

	if (pScriptTable)
	{
		SmartScriptTable thisTable(m_pSS);

		thisTable->SetValue("__this", ScriptHandle(pActor->GetEntityId()));
		thisTable->Delegate(GetMethodsTable());

		pScriptTable->SetValue("actor", thisTable);
	}
}

//------------------------------------------------------------------------
CActor* CScriptBind_Actor::GetActor(IFunctionHandler* pH)
{
	void* pThis = pH->GetThis();

	if (pThis)
	{
		IActor* pActor = m_pGameFW->GetIActorSystem()->GetActor((EntityId)(UINT_PTR)pThis);
		if (pActor)
			return static_cast<CActor*>(pActor);
	}

	return 0;
}


//------------------------------------------------------------------------
int CScriptBind_Actor::DumpActorInfo(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->DumpActorInfo();

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetViewAngleOffset(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	Vec3 offset(0, 0, 0);
	pH->GetParam(1, offset);

	pActor->SetViewAngleOffset(offset);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetViewAngleOffset(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	return pH->EndFunction(pActor->GetViewAngleOffset());
}

//------------------------------------------------------------------------
int CScriptBind_Actor::Revive(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->Revive(CActor::ReasonForRevive::SCRIPT_BIND);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::Kill(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->Kill();

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::RagDollize(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->GetGameObject()->SetAspectProfile(eEA_Physics, eAP_Ragdoll);
	//pActor->RagDollize();

	return pH->EndFunction();
}

//------------------------------------------------------------------------
//set some status of the actor
int CScriptBind_Actor::SetStats(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
	{
		SmartScriptTable params;

		if (pH->GetParamType(1) != svtNull && pH->GetParam(1, params))
			pActor->SetStats(params);
	}

	return pH->EndFunction();
}

//------------------------------------------------------------------------
//set the actor params, pass the params table to the actor
int CScriptBind_Actor::SetParams(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
	{
		SmartScriptTable params;

		if (pH->GetParamType(1) != svtNull && pH->GetParam(1, params))
			pActor->SetParams(params);
	}

	return pH->EndFunction();
}

//------------------------------------------------------------------------
//get some infos from the actor
int CScriptBind_Actor::GetParams(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor && pActor->GetParams(m_pParams))
	{
		return pH->EndFunction(m_pParams);
	}
	else
	{
		return pH->EndFunction();
	}
}

// has to be changed! (maybe bone position)
//------------------------------------------------------------------------
int CScriptBind_Actor::GetHeadDir(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	Vec3 headDir = FORWARD_DIRECTION;

	if (IMovementController* pMC = pActor->GetMovementController())
	{
		SMovementState ms;
		pMC->GetMovementState(ms);
		headDir = ms.eyeDirection;
	}

	return pH->EndFunction(Script::SetCachedVector(headDir, pH, 1));
}

// has to be changed! (maybe bone position)
//------------------------------------------------------------------------
int CScriptBind_Actor::GetHeadPos(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	//FIXME:dir is not used
	//	Vec3 dir(0,0,0);
	//	Vec3 pos(0,0,0);
	//	pActor->GetActorInfo(pos,dir);

	Vec3 headPos(0, 0, 0);

	if (IMovementController* pMC = pActor->GetMovementController())
	{
		SMovementState ms;
		pMC->GetMovementState(ms);
		headPos = ms.eyePosition;
	}

	return pH->EndFunction(Script::SetCachedVector(headPos, pH, 1));
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetChannel(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	return pH->EndFunction((int)pActor->GetChannelId());
}

//------------------------------------------------------------------------
int CScriptBind_Actor::IsPlayer(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor && pActor->IsPlayer())
		return pH->EndFunction(1);
	else
		return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::IsLocalClient(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor && pActor->IsClient())
		return pH->EndFunction(1);
	else
		return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::PostPhysicalize(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		pActor->PostPhysicalize();

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetLinkedVehicleId(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
	{
		ScriptHandle vehicleHandle;

		if (IVehicle* pVehicle = pActor->GetLinkedVehicle())
		{
			vehicleHandle.n = pVehicle->GetEntityId();
			return pH->EndFunction(vehicleHandle);
		}
	}

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::LinkToVehicle(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
	{
		IVehicle* pVehicle(NULL);
		ScriptHandle vehicleId;

		vehicleId.n = 0;
		if (pH->GetParamType(1) != svtNull)
			pH->GetParam(1, vehicleId);

		pActor->LinkToVehicle(vehicleId.n);
	}

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::LinkToVehicleRemotely(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
	{
		IVehicle* pVehicle(NULL);
		ScriptHandle vehicleId;

		vehicleId.n = 0;
		if (pH->GetParamType(1) != svtNull)
			pH->GetParam(1, vehicleId);

		pActor->LinkToVehicleRemotely(vehicleId.n);
	}

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::LinkToEntity(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
	{
		IEntity* pEntity(0);
		ScriptHandle entityId;

		entityId.n = 0;
		if (pH->GetParamType(1) != svtNull)
			pH->GetParam(1, entityId);

		pActor->LinkToEntity(entityId.n);
	}

	return pH->EndFunction();
}

//------------------------------------------------------------------------
//TOFIX:rendundant with CScriptBind_Entity::SetAngles
int CScriptBind_Actor::SetAngles(IFunctionHandler* pH, Ang3 vAngles)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		pActor->SetAngles(vAngles);

	return pH->EndFunction();
}

int CScriptBind_Actor::GetAngles(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	Ang3 angles(0, 0, 0);

	if (pActor)
		angles = pActor->GetAngles();

	return pH->EndFunction(Script::SetCachedVector((Vec3)angles, pH, 1));
}

int CScriptBind_Actor::AddAngularImpulse(IFunctionHandler* pH, Ang3 vAngular, float deceleration, float duration)
{
	CActor* pActor = GetActor(pH);
	if (pActor)
		pActor->AddAngularImpulse(vAngular, deceleration, duration);

	return pH->EndFunction();
}

int CScriptBind_Actor::SetViewLimits(IFunctionHandler* pH, Vec3 dir, float rangeH, float rangeV)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		pActor->SetViewLimits(dir, rangeH, rangeV);

	return pH->EndFunction();
}

int CScriptBind_Actor::PlayAction(IFunctionHandler* pH, const char* action, const char* extension)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		pActor->PlayAction(action, extension);

	return pH->EndFunction();
}

int CScriptBind_Actor::SimulateOnAction(IFunctionHandler* pH, const char* action, int mode, float value)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		pActor->OnAction(ActionId(action), mode, value);

	return pH->EndFunction();
}

int CScriptBind_Actor::SetMovementTarget(IFunctionHandler* pH, Vec3 pos, Vec3 target, Vec3 up, float speed)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		pActor->SetMovementTarget(pos, target, up, speed);

	return pH->EndFunction();
}

int CScriptBind_Actor::CameraShake(IFunctionHandler* pH, float amount, float duration, float frequency, Vec3 pos)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	const char* source = "";
	if (pH->GetParamType(5) != svtNull)
		pH->GetParam(5, source);

	pActor->CameraShake(amount, 0, duration, frequency, pos, 0, source);

	return pH->EndFunction();
}

int CScriptBind_Actor::SetViewShake(IFunctionHandler* pH, Ang3 shakeAngle, Vec3 shakeShift, float duration, float frequency, float randomness)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	EntityId actorId = pActor->GetEntityId();
	IView* pView = m_pGameFW->GetIViewSystem()->GetViewByEntityId(actorId);
	if (pView)
	{
		const int SCRIPT_SHAKE_ID = 42;
		pView->SetViewShake(shakeAngle, shakeShift, duration, frequency, randomness, SCRIPT_SHAKE_ID);
	}

	return pH->EndFunction();
}

int CScriptBind_Actor::VectorToLocal(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	Vec3 vector;
	if (!pH->GetParam(1, vector))
		return pH->EndFunction();

	pActor->VectorToLocal(vector);

	return pH->EndFunction(Script::SetCachedVector(vector, pH, 2));
}

//------------------------------------------------------------------------
int CScriptBind_Actor::EnableAspect(IFunctionHandler* pH, const char* aspect, bool enable)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	uint8 aspectbit = 0;

	if (!_stricmp(aspect, "physics"))
		aspectbit |= eEA_Physics;
	else if (!_stricmp(aspect, "gameobject"))
		aspectbit |= eEA_GameClientDynamic | eEA_GameServerDynamic | eEA_GameClientStatic | eEA_GameServerStatic;
	else if (!_stricmp(aspect, "script"))
		aspectbit |= eEA_Script;

	if (pActor)
		pActor->GetGameObject()->EnableAspect(aspectbit, enable);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetExtensionActivation(IFunctionHandler* pH, const char* extension, bool activation)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();
	bool ok = false;
	if (pActor)
	{
		if (activation)
			ok = pActor->GetGameObject()->ActivateExtension(extension);
		else
		{
			pActor->GetGameObject()->DeactivateExtension(extension);
			ok = true;
		}
	}
	if (!ok)
		pH->GetIScriptSystem()->RaiseError("Failed to %s extension %s", activation ? "enable" : "disable", extension);
	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetExtensionParams(IFunctionHandler* pH, const char* extension, SmartScriptTable params)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();
	bool ok = false;
	if (pActor)
		ok = pActor->GetGameObject()->SetExtensionParams(extension, params);
	if (!ok)
		pH->GetIScriptSystem()->RaiseError("Failed to set params for extension %s", extension);
	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetExtensionParams(IFunctionHandler* pH, const char* extension, SmartScriptTable params)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();
	bool ok = false;
	if (pActor)
		ok = pActor->GetGameObject()->GetExtensionParams(extension, params);
	if (!ok)
		pH->GetIScriptSystem()->RaiseError("Failed to set params for extension %s", extension);
	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetInventoryAmmo(IFunctionHandler* pH, const char* ammo, int amount)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	IInventory* pInventory = pActor->GetInventory();
	if (!pInventory)
		return pH->EndFunction();

	IEntityClass* pClass = gEnv->pEntitySystem->GetClassRegistry()->FindClass(ammo);
	assert(pClass);

	int capacity = pInventory->GetAmmoCapacity(pClass);
	int current = pInventory->GetAmmoCount(pClass);
	if ((!gEnv->pSystem->IsEditor()) && (amount > capacity))
	{
		if (pActor->IsClient())
			SAFE_HUD_FUNC(DisplayFlashMessage("@ammo_maxed_out", 2, ColorF(1.0f, 0, 0), true, (string("@") + pClass->GetName()).c_str()));

		//If still there's some place, full inventory to maximum...
		if (current < capacity)
		{
			pInventory->SetAmmoCount(pClass, capacity);
			if (pActor->IsClient() && capacity - current > 0)
			{
				/*char buffer[5];
				_itoa(capacity - current, buffer, 10);
				SAFE_HUD_FUNC(DisplayFlashMessage("@grab_ammo", 3, Col_Wheat, true, (string("@")+pClass->GetName()).c_str(), buffer));*/
				if (g_pGame->GetHUD())
					g_pGame->GetHUD()->DisplayAmmoPickup(pClass->GetName(), capacity - current);
			}
			if (gEnv->bServer)
				pActor->GetGameObject()->InvokeRMI(CActor::ClSetAmmo(), CActor::AmmoParams(ammo, amount), eRMI_ToRemoteClients);
		}
	}
	else
	{
		pInventory->SetAmmoCount(pClass, amount);
		if (pActor->IsClient() && amount - current > 0)
		{
			/*char buffer[5];
			_itoa(amount - current, buffer, 10);
			SAFE_HUD_FUNC(DisplayFlashMessage("@grab_ammo", 3, Col_Wheat, true, (string("@")+pClass->GetName()).c_str(), buffer));*/
			if (g_pGame->GetHUD())
				g_pGame->GetHUD()->DisplayAmmoPickup(pClass->GetName(), amount - current);
		}
		if (gEnv->bServer)
			pActor->GetGameObject()->InvokeRMI(CActor::ClSetAmmo(), CActor::AmmoParams(ammo, amount), eRMI_ToRemoteClients);
	}

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::AddInventoryAmmo(IFunctionHandler* pH, const char* ammo, int amount)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	IInventory* pInventory = pActor->GetInventory();
	if (!pInventory)
		return pH->EndFunction();

	IEntityClass* pClass = gEnv->pEntitySystem->GetClassRegistry()->FindClass(ammo);
	assert(pClass);

	int capacity = pInventory->GetAmmoCapacity(pClass);
	int current = pInventory->GetAmmoCount(pClass);
	if ((!gEnv->pSystem->IsEditor()) && (amount > capacity))
	{
		if (pActor->IsClient())
			SAFE_HUD_FUNC(DisplayFlashMessage("@ammo_maxed_out", 2, ColorF(1.0f, 0, 0), true, (string("@") + pClass->GetName()).c_str()));

		//If still there's some place, full inventory to maximum...

		if (current < capacity)
		{
			pInventory->SetAmmoCount(pClass, capacity);
			if (pActor->IsClient() && capacity - current > 0)
			{
				/*char buffer[5];
				_itoa(capacity - current, buffer, 10);
				SAFE_HUD_FUNC(DisplayFlashMessage("@grab_ammo", 3, Col_Wheat, true, (string("@")+pClass->GetName()).c_str(), buffer));*/
				if (g_pGame->GetHUD())
					g_pGame->GetHUD()->DisplayAmmoPickup(pClass->GetName(), capacity - current);
			}
			if (gEnv->bServer)
				pActor->GetGameObject()->InvokeRMI(CActor::ClAddAmmo(), CActor::AmmoParams(ammo, amount), eRMI_ToRemoteClients);
		}
	}
	else
	{
		pInventory->SetAmmoCount(pClass, amount);
		if (pActor->IsClient() && amount - current > 0)
		{
			/*char buffer[5];
			_itoa(amount - current, buffer, 10);
			SAFE_HUD_FUNC(DisplayFlashMessage("@grab_ammo", 3, Col_Wheat, true, (string("@")+pClass->GetName()).c_str(), buffer));*/
			if (g_pGame->GetHUD())
				g_pGame->GetHUD()->DisplayAmmoPickup(pClass->GetName(), amount - current);
		}
		if (gEnv->bServer)
			pActor->GetGameObject()->InvokeRMI(CActor::ClAddAmmo(), CActor::AmmoParams(ammo, amount), eRMI_ToRemoteClients);
	}

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetInventoryAmmo(IFunctionHandler* pH, const char* ammo)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	IInventory* pInventory = pActor->GetInventory();
	if (!pInventory)
		return pH->EndFunction();

	IEntityClass* pClass = gEnv->pEntitySystem->GetClassRegistry()->FindClass(ammo);
	assert(pClass);
	return pH->EndFunction(pInventory->GetAmmoCount(pClass));
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetHealth(IFunctionHandler* pH, float health)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		pActor->SetHealth((int)health);

	return pH->EndFunction();
}
//------------------------------------------------------------------------
int CScriptBind_Actor::DamageInfo(IFunctionHandler* pH, ScriptHandle shooter, ScriptHandle target, ScriptHandle weapon, float damage, const char* damageType)
{
	EntityId shooterID = shooter.n;
	EntityId targetID = target.n;
	EntityId weaponID = weapon.n;
	CActor* pActor = GetActor(pH);
	if (pActor)
	{
		pActor->DamageInfo(shooterID, weaponID, damage, damageType);
	}
	return pH->EndFunction();
}
//------------------------------------------------------------------------
int CScriptBind_Actor::SetMaxHealth(IFunctionHandler* pH, float health)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		pActor->SetMaxHealth((int)health);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetHealth(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		return pH->EndFunction(pActor->GetHealth());

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetMaxHealth(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		return pH->EndFunction(pActor->GetMaxHealth());

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetArmor(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		return pH->EndFunction(pActor->GetArmor());

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetMaxArmor(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		return pH->EndFunction(pActor->GetMaxArmor());

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::QueueAnimationState(IFunctionHandler* pH, const char* animationState)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		pActor->QueueAnimationState(animationState);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::ChangeAnimGraph(IFunctionHandler* pH, const char* graph, int layer)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		pActor->ChangeAnimGraph(graph, layer);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::CreateCodeEvent(IFunctionHandler* pH, SmartScriptTable params)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		return (pActor->CreateCodeEvent(params));

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetCurrentAnimationState(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	const char* value = "<no state>";
	if (IAnimationGraphState* pState = pActor->GetAnimationGraphState())
		value = pState->GetCurrentStateName();

	return pH->EndFunction(value);
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetAnimationInput(IFunctionHandler* pH, const char* inputID, const char* value)
{
	CActor* pActor = GetActor(pH);
	if (pActor)
		return pH->EndFunction(pActor->SetAnimationInput(inputID, value));

	return pH->EndFunction();
}

int CScriptBind_Actor::TrackViewControlled(IFunctionHandler* pH, int characterSlot)
{
	CActor* pActor = GetActor(pH);
	if (pActor)
	{
		ICharacterInstance* pCharacter = pActor->GetEntity()->GetCharacter(characterSlot);
		if (pCharacter)
			return pH->EndFunction((pCharacter->GetISkeletonAnim()->GetTrackViewStatus() ? true : false));
	}

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetSpectatorMode(IFunctionHandler* pH, int mode, ScriptHandle targetId)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->SetSpectatorMode(mode, (EntityId)targetId.n);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetSpectatorMode(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();
	return pH->EndFunction(pActor->GetSpectatorMode());
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetSpectatorTarget(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	return pH->EndFunction(pActor->GetSpectatorTarget());
}

//------------------------------------------------------------------------
int CScriptBind_Actor::Fall(IFunctionHandler* pH, Vec3 hitPos)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	// [Mikko] 11.10.2007 - Moved the check here, since it was causing too much trouble in CActor.Fall().
	// The point of this filtering is to mostly mask out self-induced collision damage on friendly NPCs
	// which are playing special animations.
	if (!g_pGameCVars->g_enableFriendlyFallAndPlay)
	{
		if (IAnimatedCharacter* pAC = pActor->GetAnimatedCharacter())
		{
			if ((pAC->GetPhysicalColliderMode() == eColliderMode_NonPushable) ||
				(pAC->GetPhysicalColliderMode() == eColliderMode_PushesPlayersOnly))
			{
				// Only mask for player friendly NPCs.
				if (pActor->GetEntity() && pActor->GetEntity()->GetAI())
				{
					IAIObject* pAI = pActor->GetEntity()->GetAI();
					IAIActor* pAIActor = pAI->CastToIAIActor();
					if (pAIActor && pAIActor->GetParameters().m_nSpecies == 0)
					{
						return pH->EndFunction();
					}
				}
			}
		}
	}

	pActor->Fall(hitPos);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::IsFallen(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	return pH->EndFunction(int(pActor->IsFallen()));
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetFallenTime(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	return pH->EndFunction(pActor->GetFallenTime());
}

//------------------------------------------------------------------------
int CScriptBind_Actor::LooseHelmet(IFunctionHandler* pH, Vec3 hitDir, Vec3 hitPos, bool simulate)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	return pH->EndFunction(pActor->LooseHelmet(hitDir, hitPos, simulate));
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GoLimp(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->GoLimp();

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::StandUp(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->StandUp();

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetPhysicalizationProfile(IFunctionHandler* pH, const char* profile)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	unsigned int p = 0;
	if (!_stricmp(profile, "alive"))
		p = eAP_Alive;
	else if (!_stricmp(profile, "unragdoll"))
		p = eAP_NotPhysicalized;
	else if (!_stricmp(profile, "ragdoll"))
	{
		if (!pActor->GetLinkedVehicle())
			p = eAP_Ragdoll;
		else
			p = eAP_Alive;
	}
	else if (!_stricmp(profile, "spectator"))
		p = eAP_Spectator;
	else if (!_stricmp(profile, "sleep"))
		p = eAP_Sleep;
	else if (!_stricmp(profile, "frozen"))
		p = eAP_Frozen;
	else
		return pH->EndFunction();

	//Don't turn ragdoll while grabbed
	if (p == eAP_Ragdoll && !pActor->CanRagDollize())
		return pH->EndFunction();

	pActor->GetGameObject()->SetAspectProfile(eEA_Physics, p);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetPhysicalizationProfile(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	uint8 profile = pActor->GetGameObject()->GetAspectProfile(eEA_Physics);
	const char* profileName;
	if (profile == eAP_Alive)
		profileName = "alive";
	else if (profile == eAP_NotPhysicalized)
		profileName = "unragdoll";
	else if (profile == eAP_Ragdoll)
		profileName = "ragdoll";
	else if (profile == eAP_Sleep)
		profileName = "sleep";
	else if (profile == eAP_Spectator)
		profileName = "spectator";
	else
		return pH->EndFunction();

	return pH->EndFunction(profileName);
}


//------------------------------------------------------------------------
int CScriptBind_Actor::AttachVulnerabilityEffect(IFunctionHandler* pH, int characterSlot, int partid, Vec3 hitPos, float radius, const char* effect, const char* attachmentIdentifier)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	IEntity* pEntity = pActor->GetEntity();
	ICharacterInstance* pChar = pEntity->GetCharacter(characterSlot);

	if (!pChar || !effect)
		return pH->EndFunction();

	//fallback: use nearest attachment
	float minDiff = radius * radius;
	IAttachment* pClosestAtt = 0;

	IAttachmentManager* pMan = pChar->GetIAttachmentManager();
	for (int i = 0; i < pMan->GetAttachmentCount(); ++i)
	{
		IAttachment* pAtt = pMan->GetInterfaceByIndex(i);

		float diff = (hitPos - pAtt->GetAttWorldAbsolute().t).len2();
		if (diff < minDiff)
		{
			// only use specified attachments 
			if (attachmentIdentifier[0] && !strstr(pAtt->GetName(), attachmentIdentifier))
				continue;

			minDiff = diff;
			pClosestAtt = pAtt;
		}
		//CryLog("diff: %.2f, att: %s", diff, attName.c_str());
	}

	if (!pClosestAtt)
		return pH->EndFunction();

	//CryLog("AttachVulnerabilityEffect: closest att %s, attaching effect %s", pClosestAtt->GetName(), effect);

	CEffectAttachment* pEffectAttachment = new CEffectAttachment(effect, Vec3(), Vec3(0, 1, 0), 1.f);

	pClosestAtt->AddBinding(pEffectAttachment);
	pClosestAtt->HideAttachment(0);

	return pH->EndFunction(pClosestAtt->GetName());
}

int CScriptBind_Actor::GetClosestAttachment(IFunctionHandler* pH, int characterSlot, Vec3 testPos, float maxDistance, const char* suffix)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	IEntity* pEntity = pActor->GetEntity();
	ICharacterInstance* pChar = pEntity->GetCharacter(characterSlot);

	if (!pChar)
		return pH->EndFunction();

	//fallback: use nearest attachment
	float minDiff = maxDistance * maxDistance;
	IAttachment* pClosestAtt = 0;

	IAttachmentManager* pMan = pChar->GetIAttachmentManager();
	int count = pMan->GetAttachmentCount();

	for (int i = 0; i < count; ++i)
	{
		IAttachment* pAtt = pMan->GetInterfaceByIndex(i);

		if (pAtt->IsAttachmentHidden() || !pAtt->GetIAttachmentObject())
			continue;

		AABB bbox(AABB::CreateTransformedAABB(Matrix34(pAtt->GetAttWorldAbsolute()), pAtt->GetIAttachmentObject()->GetAABB()));
		//gEnv->pRenderer->GetIRenderAuxGeom()->DrawAABB(bbox,false,ColorB(255,0,0,100),eBBD_Faceted);

	//float diff = (testPos - pAtt->GetWMatrix().GetTranslation()).len2();
		float diff((testPos - bbox.GetCenter()).len2());

		if (diff < minDiff)
		{
			//CryLogAlways("%s distance: %.1f", pAtt->GetName(), sqrt(diff));

			if (suffix[0] && !strstr(pAtt->GetName(), suffix))
				continue;

			minDiff = diff;
			pClosestAtt = pAtt;
		}
	}

	if (!pClosestAtt)
		return pH->EndFunction();

	//FIXME FIXME: E3 workaround
	char attachmentName[64];
	strncpy(attachmentName, pClosestAtt->GetName(), 63);
	attachmentName[63] = 0;
	char* pDotChar = strstr(attachmentName, ".");
	if (pDotChar)
		*pDotChar = 0;

	_strlwr(attachmentName);
	//

	return pH->EndFunction(attachmentName);
}

//------------------------------------------------------------------------
int CScriptBind_Actor::ResetVulnerabilityEffects(IFunctionHandler* pH, int characterSlot)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	IEntity* pEntity = pActor->GetEntity();

	ICharacterInstance* pChar = pEntity->GetCharacter(characterSlot);

	if (pChar)
	{
		IAttachmentManager* pMan = pChar->GetIAttachmentManager();
		for (int i = 0; i < pMan->GetAttachmentCount(); ++i)
		{
			IAttachment* pAtt = pMan->GetInterfaceByIndex(i);
			if (strstr(pAtt->GetName(), "vulnerable"))
				pAtt->ClearBinding();
		}
	}
	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetCloseColliderParts(IFunctionHandler* pH, int characterSlot, Vec3 hitPos, float radius)
{
	// find nearest physic. parts to explosion center
	// for now we just return the closest part (using the AABB)  

	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	IEntity* pEntity = pActor->GetEntity();

	ICharacterInstance* pChar = pEntity->GetCharacter(characterSlot);

	if (pChar && pChar->GetISkeletonPose()->GetCharacterPhysics())
	{
		IPhysicalEntity* pPhysics = pChar->GetISkeletonPose()->GetCharacterPhysics();

		pe_status_nparts nparts;
		int numParts = pPhysics->GetStatus(&nparts);

		float minLenSq = radius * radius + 0.1f;
		int minLenPart = -1;

		pe_status_pos status;

		for (int i = 0; i < numParts; ++i)
		{
			status.ipart = i;
			if (pPhysics->GetStatus(&status))
			{
				AABB box(status.pos + status.BBox[0], status.pos + status.BBox[1]);

				// if hitpos inside AABB, return
				if (box.IsContainPoint(hitPos))
				{
					minLenPart = i;
					break;
				}

				// else find closest distance 
				float lenSq = Distance::Point_AABBSq(hitPos, box);
				if (lenSq < minLenSq)
				{
					minLenSq = lenSq;
					minLenPart = i;
				}
			}
		}

		// get material from selected part
		static ISurfaceTypeManager* pSurfaceMan = gEnv->p3DEngine->GetMaterialManager()->GetSurfaceTypeManager();

		if (minLenPart != -1)
		{
			pe_params_part params;
			params.ipart = minLenPart;
			if (pPhysics->GetParams(&params))
			{
				phys_geometry* pGeom = params.pPhysGeomProxy ? params.pPhysGeomProxy : params.pPhysGeom;
				if (pGeom->surface_idx > 0 && pGeom->surface_idx < params.nMats)
				{
					if (ISurfaceType* pSurfaceType = pSurfaceMan->GetSurfaceType(pGeom->pMatMapping[pGeom->surface_idx]))
						return pH->EndFunction(params.partid, pSurfaceType->GetName(), pSurfaceType->GetType());
				}
			}

			return pH->EndFunction(params.partid);
		}
	}
	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::CreateIKLimb(IFunctionHandler* pH, int slot, const char* limbName, const char* rootBone, const char* midBone, const char* endBone, int flags)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
		pActor->CreateIKLimb(slot, limbName, rootBone, midBone, endBone, flags);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::ResetScores(IFunctionHandler* pH)
{
	CActor* pActor = (CActor*)(m_pGameFW->GetClientActor());
	if (!pActor)
		return pH->EndFunction();

	SAFE_HUD_FUNC(ResetScoreBoard());

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::RenderScore(IFunctionHandler* pH, ScriptHandle player, int kills, int deaths, int ping)
{
	CActor* pActor = (CActor*)(m_pGameFW->GetClientActor());
	if (!pActor)
		return pH->EndFunction();

	//CryMP: moved to C++
	//SAFE_HUD_FUNC(AddToScoreBoard((EntityId)player.n, kills, deaths, ping));

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::CheckInventoryRestrictions(IFunctionHandler* pH, const char* itemClassName)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor->CheckInventoryRestrictions(itemClassName))
		return pH->EndFunction(1);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::CheckVirtualInventoryRestrictions(IFunctionHandler* pH, SmartScriptTable inventory, const char* itemClassName)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	static std::vector<string> virtualInventory;
	virtualInventory.reserve(inventory->Count());

	IScriptTable::Iterator it = inventory->BeginIteration();
	while (inventory->MoveNext(it))
	{
		const char* itemClass = 0;
		it.value.CopyTo(itemClass);

		if (itemClass && itemClass[0])
			virtualInventory.push_back(itemClass);
	}

	inventory->EndIteration(it);

	bool result = pActor->CheckVirtualInventoryRestrictions(virtualInventory, itemClassName);
	virtualInventory.resize(0);

	if (result)
		return pH->EndFunction(1);

	return pH->EndFunction();
}


//------------------------------------------------------------------------
int CScriptBind_Actor::HolsterItem(IFunctionHandler* pH, bool holster)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->HolsterItem(holster);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::DropItem(IFunctionHandler* pH, ScriptHandle itemId)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	float impulse = 1.0f;
	bool bydeath = false;

	if (pH->GetParamCount() > 1 && pH->GetParamType(2) == svtNumber)
		pH->GetParam(2, impulse);

	if (pH->GetParamCount() > 2 && pH->GetParamType(3) == svtNumber || pH->GetParamType(2) == svtBool)
		pH->GetParam(3, bydeath);

	pActor->DropItem((EntityId)itemId.n, impulse, true, bydeath);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::PickUpItem(IFunctionHandler* pH, ScriptHandle itemId)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->PickUpItem((EntityId)itemId.n, true);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SelectLastItem(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->SelectLastItem(true);

	return pH->EndFunction();
}


//------------------------------------------------------------------------
int CScriptBind_Actor::SelectItemByName(IFunctionHandler* pH, const char* name)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->SelectItemByName(name, true);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SelectItemByNameRemote(IFunctionHandler* pH, const char* name)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	//Only send to this client
	if (gEnv->bServer)
		pActor->GetGameObject()->InvokeRMI(CActor::ClSelectItemByName(), CActor::SelectItemParams(name), eRMI_ToClientChannel, pActor->GetGameObject()->GetChannelId());

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SelectItem(IFunctionHandler* pH, ScriptHandle itemId)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	pActor->SelectItem(itemId.n, true);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetFrozenAmount(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	return pH->EndFunction(pActor->GetFrozenAmount());
}

//------------------------------------------------------------------------
int CScriptBind_Actor::AddFrost(IFunctionHandler* pH, float frost)
{
	CActor* pActor = GetActor(pH);

	if (pActor)
		pActor->AddFrost(frost);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::IsGhostPit(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	bool hidden = false;

	if (IVehicle* pVehicle = pActor->GetLinkedVehicle())
	{
		IVehicleSeat* pSeat = pVehicle->GetSeatForPassenger(pActor->GetEntityId());
		if (pSeat)
		{
			if (IVehicleView* pView = pSeat->GetView(pSeat->GetCurrentView()))
				hidden = pView->IsPassengerHidden();
		}
	}

	return pH->EndFunction(hidden);
}

//------------------------------------------------------------------------
int CScriptBind_Actor::ActivateNanoSuit(IFunctionHandler* pH, int on)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor->GetActorClass() != CPlayer::GetActorClassType())
		return pH->EndFunction();

	((CPlayer*)pActor)->ActivateNanosuit((on) ? true : false);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetNanoSuitMode(IFunctionHandler* pH, int mode)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();
	if (mode < 0 || mode >= NANOMODE_LAST)
		return pH->EndFunction();
	if (pActor->GetActorClass() != CPlayer::GetActorClassType())
		return pH->EndFunction();

	if (CNanoSuit* pSuit = ((CPlayer*)pActor)->GetNanoSuit())
		pSuit->SetMode((ENanoMode)mode);
	else
		CryLogWarning("Lua tried to set NanoMode on not activated/existing Nanosuit of Player %s!", pActor->GetEntity()->GetName());

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetNanoSuitMode(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor || pActor->GetActorClass() != CPlayer::GetActorClassType())
		return pH->EndFunction(0);

	if (CNanoSuit* pSuit = ((CPlayer*)pActor)->GetNanoSuit())
		return pH->EndFunction((int)(pSuit->GetMode()));

	return pH->EndFunction(0);
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetNanoSuitEnergy(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor || pActor->GetActorClass() != CPlayer::GetActorClassType())
		return pH->EndFunction(0);

	if (CNanoSuit* pSuit = ((CPlayer*)pActor)->GetNanoSuit())
		return pH->EndFunction(pSuit->GetSuitEnergy());

	return pH->EndFunction(0);
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetNanoSuitEnergy(IFunctionHandler* pH, int energy)
{
	CActor* pActor = GetActor(pH);
	if (!pActor || pActor->GetActorClass() != CPlayer::GetActorClassType())
		return pH->EndFunction();

	if (CNanoSuit* pSuit = ((CPlayer*)pActor)->GetNanoSuit())
		pSuit->SetSuitEnergy(energy);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::PlayNanoSuitSound(IFunctionHandler* pH, int sound)
{
	if (sound < NO_SOUND || sound > ESound_Suit_Last)
		return pH->EndFunction();

	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();
	if (pActor->GetActorClass() != CPlayer::GetActorClassType())
		return pH->EndFunction();

	if (CNanoSuit* pSuit = ((CPlayer*)pActor)->GetNanoSuit())
		pSuit->PlaySound((ENanoSound)sound);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::NanoSuitHit(IFunctionHandler* pH, int damage)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor->GetActorClass() != CPlayer::GetActorClassType())
		return pH->EndFunction();

	if (CNanoSuit* pSuit = ((CPlayer*)pActor)->GetNanoSuit())
		pSuit->Hit(damage);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetSearchBeam(IFunctionHandler* pH, Vec3 dir)
{
	CActor* pActor = GetActor(pH);
	if (!pActor || pActor->GetActorClass() != CAlien::GetActorClassType())
		return pH->EndFunction();

	((CAlien*)pActor)->SetSearchBeamGoal(dir);

	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::IsFlying(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor)
	{
		pe_status_living livStat;
		IPhysicalEntity* pPhysEnt = pActor->GetEntity()->GetPhysics();

		if (!pPhysEnt)
			return pH->EndFunction();

		if (pPhysEnt->GetStatus(&livStat))
			return pH->EndFunction(livStat.bFlying != 0);
	}

	return pH->EndFunction();
}

//CryMP:
int CScriptBind_Actor::EnableThirdPerson(IFunctionHandler* pH, bool enable)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor->GetActorClass() != CPlayer::GetActorClassType())
		return pH->EndFunction();

	((CPlayer*)pActor)->EnableThirdPerson(enable);

	return pH->EndFunction();
}

int CScriptBind_Actor::IsThirdPerson(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	return pH->EndFunction(pActor->IsThirdPerson());
}

int CScriptBind_Actor::SetDeathCamTarget(IFunctionHandler* pH, ScriptHandle targetId)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	if (pActor->GetActorClass() != CPlayer::GetActorClassType())
		return pH->EndFunction();

	((CPlayer*)pActor)->SetSpectatorTarget(targetId.n);

	return pH->EndFunction();
}

int CScriptBind_Actor::GetFlyMode(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction(-1);

	CPlayer* pPlayer = CPlayer::FromActor(pActor);
	if (!pPlayer)
		return pH->EndFunction(-1);

	return pH->EndFunction(pPlayer->GetFlyMode());
}

int CScriptBind_Actor::GetPhysicalColliderMode(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction(-1);

	IAnimatedCharacter* pAnim = pActor->GetAnimatedCharacter();
	if (pAnim)
	{
		return pH->EndFunction((int)pAnim->GetPhysicalColliderMode());
	}

	return pH->EndFunction(-1);
}

int CScriptBind_Actor::GetLookAtEntity(IFunctionHandler* pH)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	IWorldQuery* pWQ = pActor->GetGameObject()->GetWorldQuery();
	if (pWQ)
	{
		const EntityId lookAtId = pWQ->GetLookAtEntityId();
		if (lookAtId)
		{
			IEntity *pEntity = gEnv->pEntitySystem->GetEntity(lookAtId);
			if (pEntity)
			{
				return pH->EndFunction(pEntity->GetScriptTable());
			}
		}
	}

	return pH->EndFunction();
}

int CScriptBind_Actor::GetLookAtPoint(IFunctionHandler* pH, float maxDist)
{
	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	IWorldQuery* pWQ = pActor->GetGameObject()->GetWorldQuery();
	if (pWQ)
	{
		const ray_hit* point = pWQ->GetLookAtPoint(maxDist);
		if (point)
		{
			return pH->EndFunction(point->pt, point->dist);
		}
	}

	return pH->EndFunction();
}

int CScriptBind_Actor::SetHeldObjectOffsets(IFunctionHandler* pH)
{
	if (!gClient || !gClient->GetHandGripRegistry())
	{
		return pH->EndFunction();
	}

	CActor* pActor = GetActor(pH);
	if (!pActor)
		return pH->EndFunction();

	int applied = 0;

	// --- parse params (expect exactly one table) ---
	SmartScriptTable root;
	if (!(pH->GetParamCount() >= 1 && pH->GetParamType(1) == svtObject && pH->GetParam(1, root) && root))
		return pH->EndFunction(applied);

	Vec3 fp;
	Vec3 tp;
	bool hasFP = false, hasTP = false;
	{
		CScriptSetGetChain chain(root);
		hasFP = chain.GetValue("posOffset_FP", fp); 
		hasTP = chain.GetValue("posOffset_TP", tp);
	}

	// --- resolve held entity from this actor ---
	IEntity* pEnt = nullptr;
	if (CPlayer* pl = CPlayer::FromActor(pActor))
	{
		if (EntityId id = pl->GetHeldObjectId())
			pEnt = gEnv->pEntitySystem->GetEntity(id);
	}

	// --- update registry entry if present ---
	if (pEnt)
	{
		if (HandGripInfo* info = gClient->GetHandGripRegistry()->GetGripByEntity(pEnt))
		{
			if (hasFP) { info->posOffset_FP = fp; ++applied; }
			if (hasTP) { info->posOffset_TP = tp; ++applied; }

			CryLogAlways("$3[Grips] SetHeldObjectOffsets: '%s'  FP:%s (%.3f,%.3f,%.3f)  TP:%s (%.3f,%.3f,%.3f)",
				pEnt->GetName(),
				hasFP ? "on" : "skip", fp.x, fp.y, fp.z,
				hasTP ? "on" : "skip", tp.x, tp.y, tp.z);

			if (pActor->IsThirdPerson())
			{
				if (COffHand* pOffHand = static_cast<COffHand*>(pActor->GetItemByClass(CItem::sOffHandClass)))
				{
					pOffHand->ReAttachObjectToHand();
				}
			}
		}
		else
		{
			CryLogAlways("$4[Grips] SetHeldObjectOffsets: no grip entry for entity '%s' (capture grips first)", pEnt->GetName());
		}
	}
	else
	{
		CryLogAlways("$4[Grips] SetHeldObjectOffsets: no held entity / not a CPlayer");
	}

	return pH->EndFunction(applied); // 0..2 fields applied
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetAIControl(IFunctionHandler* pH, Vec3 moveDir, Vec3 lookPos, Vec3 aimPos, Vec3 firePos, bool hasFireTarget, bool wantFire, bool wantSprint, bool wantJump)
{
	if (!gEnv->bServer)
		return pH->EndFunction();

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction();

	pPlayer->SetAIControl(moveDir, lookPos, aimPos, firePos, hasFireTarget, wantFire, wantSprint, wantJump);
	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::ClearAIControl(IFunctionHandler* pH)
{
	if (!gEnv->bServer)
		return pH->EndFunction();

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction();

	pPlayer->ClearAIControl();
	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::FindAIPath(IFunctionHandler* pH)
{
	SmartScriptTable pathTable(m_pSS);
	if (!gEnv->bServer)
		return pH->EndFunction(pathTable);

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction(pathTable);

	Vec3 goalPos(0.0f, 0.0f, 0.0f);
	int teamId = 0;
	float roadSpeed = 3.0f;
	bool isVehicle = false;

	if (pH->GetParamCount() < 2 || !pH->GetParam(1, goalPos) || !pH->GetParam(2, teamId))
		return pH->EndFunction(pathTable);
	if (pH->GetParamCount() >= 3)
		pH->GetParam(3, roadSpeed);
	if (pH->GetParamCount() >= 4)
		pH->GetParam(4, isVehicle);

	std::vector<Vec3> path;
	pPlayer->FindAIPath(goalPos, teamId, roadSpeed, isVehicle, path);

	for (size_t i = 0; i < path.size(); ++i)
	{
		SmartScriptTable wp(m_pSS);
		wp->SetValue("x", path[i].x);
		wp->SetValue("y", path[i].y);
		wp->SetValue("z", path[i].z);
		pathTable->SetAt(static_cast<int>(i + 1), wp);
	}

	return pH->EndFunction(pathTable);
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SteerAI(IFunctionHandler* pH, Vec3 desiredDir, float preferSign, float probeDist)
{
	if (!gEnv->bServer)
		return pH->EndFunction(desiredDir, false, Vec3(0.0f, 0.0f, 0.0f));

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction(desiredDir, false, Vec3(0.0f, 0.0f, 0.0f));

	bool blocked = false;
	Vec3 wallNormal(0.0f, 0.0f, 0.0f);
	const Vec3 steerDir = pPlayer->SteerAI(desiredDir, preferSign, probeDist, blocked, wallNormal);
	return pH->EndFunction(steerDir, blocked, wallNormal);
}

//------------------------------------------------------------------------
int CScriptBind_Actor::FindAIEscapeDir(IFunctionHandler* pH, Vec3 preferredDir, float preferSign)
{
	if (!gEnv->bServer)
		return pH->EndFunction(preferredDir);

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction(preferredDir);

	return pH->EndFunction(pPlayer->FindAIEscapeDir(preferredDir, preferSign));
}

//------------------------------------------------------------------------
int CScriptBind_Actor::ApplyAITurretAvoidance(IFunctionHandler* pH, Vec3 moveDir, int teamId)
{
	if (!gEnv->bServer)
		return pH->EndFunction(moveDir);

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction(moveDir);

	return pH->EndFunction(pPlayer->ApplyAITurretAvoidance(moveDir, teamId));
}

//------------------------------------------------------------------------
int CScriptBind_Actor::IsPointGuardedByEnemyTurret(IFunctionHandler* pH, Vec3 pos, int teamId)
{
	if (!gEnv->bServer)
		return pH->EndFunction(false);

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction(false);

	return pH->EndFunction(pPlayer->IsPointGuardedByEnemyTurret(pos, teamId));
}

//------------------------------------------------------------------------
int CScriptBind_Actor::HasAILOS(IFunctionHandler* pH, Vec3 targetPos, float maxDist, ScriptHandle targetId)
{
	if (!gEnv->bServer)
		return pH->EndFunction(false);

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction(false);

	return pH->EndFunction(pPlayer->CheckAILineOfSight(targetPos, maxDist, static_cast<EntityId>(targetId.n)));
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetAIAllowVehicles(IFunctionHandler* pH, bool allow)
{
	if (!gEnv->bServer)
		return pH->EndFunction();

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction();

	pPlayer->SetAIAllowVehicles(allow);
	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::EnterAIVehicle(IFunctionHandler* pH, ScriptHandle vehicleId, bool driverOnly)
{
	if (!gEnv->bServer)
		return pH->EndFunction(false);

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction(false);

	return pH->EndFunction(pPlayer->EnterAIVehicle(static_cast<EntityId>(vehicleId.n), driverOnly));
}

//------------------------------------------------------------------------
int CScriptBind_Actor::ExitAIVehicle(IFunctionHandler* pH, bool force)
{
	if (!gEnv->bServer)
		return pH->EndFunction(false);

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction(false);

	return pH->EndFunction(pPlayer->ExitAIVehicle(force));
}

//------------------------------------------------------------------------
int CScriptBind_Actor::SetAIDriveControl(IFunctionHandler* pH, Vec3 targetPos, float desiredSpeed, bool wantExit)
{
	if (!gEnv->bServer)
		return pH->EndFunction();

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunction();

	pPlayer->SetAIDriveControl(targetPos, desiredSpeed, wantExit);
	return pH->EndFunction();
}

//------------------------------------------------------------------------
int CScriptBind_Actor::GetAIVehicleInfo(IFunctionHandler* pH, ScriptHandle vehicleId)
{
	if (!gEnv->bServer)
		return pH->EndFunctionNull();

	CPlayer* pPlayer = CPlayer::FromIActor(GetActor(pH));
	if (!pPlayer)
		return pH->EndFunctionNull();

	bool isLand = false;
	bool isDestroyed = true;
	bool isFlipped = false;
	bool isLocked = false;
	int teamId = 0;
	EntityId driverId = 0;
	bool hasFreeDriverSeat = false;
	bool hasFreePassengerSeat = false;
	float speed = 0.0f;

	const bool ok = pPlayer->GetAIVehicleInfo(
		static_cast<EntityId>(vehicleId.n),
		isLand, isDestroyed, isFlipped, isLocked, teamId, driverId,
		hasFreeDriverSeat, hasFreePassengerSeat, speed);
	if (!ok)
		return pH->EndFunctionNull();

	SmartScriptTable info(m_pSS);
	info->SetValue("isLand", isLand);
	info->SetValue("isDestroyed", isDestroyed);
	info->SetValue("isFlipped", isFlipped);
	info->SetValue("isLocked", isLocked);
	info->SetValue("teamId", teamId);
	info->SetValue("hasFreeDriverSeat", hasFreeDriverSeat);
	info->SetValue("hasFreePassengerSeat", hasFreePassengerSeat);
	info->SetValue("speed", speed);
	if (driverId != 0)
	{
		ScriptHandle driverHandle;
		driverHandle.n = driverId;
		info->SetValue("driverId", driverHandle);
	}
	return pH->EndFunction(info);
}

