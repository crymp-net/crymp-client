-- =============================================================================
-- BAI.lua (Bot AI) - SafeWriting Plugin
-- =============================================================================
--
-- Server-side AI bot planning, squad coordination, spawning/reviving, and
-- PowerStruggle objective capture for CryMP multiplayer `Grunt` entities.
--
-- Architecture split:
--   C++ (Code/CryGame/):
--     * Network sync (input, health/maxHealth, fileModel, weapon RMIs)
--     * Vehicle blocking, radar/minimap, scoreboard ("AI" rank), healthbars
--     * Physics/navmesh helpers exposed on `actor`:
--         - actor:SetAIControl(moveDir, lookPos, aimPos, firePos, hasFireTarget, wantFire, wantSprint, wantJump)
--         - actor:ClearAIControl()
--         - actor:FindAIPath(goalPos, teamId [, roadSpeed [, isVehicle]]) -> { {x,y,z}, ... }
--         - actor:SteerAI(desiredDir, preferSign, probeDist) -> steerDir, blocked, wallNormal
--         - actor:FindAIEscapeDir(preferredDir, preferSign) -> escapeDir
--         - actor:ApplyAITurretAvoidance(moveDir, teamId) -> adjustedDir
--         - actor:IsPointGuardedByEnemyTurret(pos, teamId) -> bool
--         - actor:HasAILOS(targetPos, maxDist, targetId) -> bool
--         - actor:SetAIAllowVehicles(allow)
--         - actor:EnterAIVehicle(vehicleId, driverOnly) -> bool
--         - actor:ExitAIVehicle(force) -> bool
--         - actor:SetAIDriveControl(targetPos, desiredSpeed, wantExit)
--         - actor:GetAIVehicleInfo(vehicleId) -> { isLand, isDestroyed, isFlipped, isLocked, teamId, driverId, hasFreeDriverSeat, hasFreePassengerSeat, speed } | nil
--
--   Lua (this file, AdditionalScripts/BAI.lua):
--     * Auto-fill / 50% team cap / revive cycle / outdoor spawn resolver
--     * Random Nomad naming & per-team AISkins selection
--     * 3-man squad formation, role selection (capture / offensive)
--     * Friendly player approach (spot <= 25m, walk up to 20m toward player)
--     * Enemy scanning (ignores NANOMODE_CLOAK), target selection, burst fire
--     * Minimum 1.5m separation, stuck detection, wall-escape state machine
--     * PowerStruggle Factory & SpawnGroup objective capture/uncapture
--
-- Prerequisites:
--   * CVar `mp_ai 1` (default 1 on server, 0 on client, resets to 0 on disconnect)
--   * CVar `sv_AISystem 1` on dedicated server startup
--   * Optional: `SafeWriting.Settings.FillWithAI = true`
--   * Optional: `SafeWriting.Settings.AISkins = { [1] = {...}, [2] = {...} }`
--   * Optional: `mp_healthBars 1` to display overhead healthbars
--
-- Reload safety:
--   * `BAI = BAI or {}` preserves runtime state tables across script reloads.
--   * `BAI.config = { ... }` and all `function BAI:...()` methods are refreshed
--     every time the file is reloaded.
--   * Existing plugin callback references in SafeWriting.FuncContainer are
--     updated in-place so reloading never creates duplicate OnTimerTick calls.
-- =============================================================================

BAI = BAI or {}

-- =============================================================================
-- Configuration (reloaded cleanly on script reload)
-- =============================================================================
BAI.config = {
	-- Tick throttling (seconds)
	fillInterval              = 1.0,   -- FillWithAI & revive check cadence
	captureInterval           = 0.25,  -- Objective capture zone scan cadence
	scanInterval              = 0.25,  -- Per-bot enemy LOS scan cadence

	-- Team fill & revive cycle
	maxTeamBotFraction        = 0.5,   -- Max bots per team (e.g. 8 per 16-slot team)
	psMinDeadTime             = 2.5,   -- Minimum ragdoll seconds before PS revive
	psReviveThreshold         = 1.0,   -- Remaining PS cycle time window to revive
	defaultReviveDelay        = 4.0,   -- Revive delay in non-PowerStruggle modes

	-- Squad coordination
	maxSquadSize              = 3,     -- Never exceed 3 bots per squad
	maxSquadsPerObjective     = 2,     -- Max friendly squads assigned to the same objective (non-FFA)
	ffaSpawnArriveDist        = 8.0,   -- Pick next random SpawnGroup in InstantAction when leader is this close
	captureRoleWeight         = 2.0,   -- Bias toward "capture" over "offensive" (~2:1 ratio while objectives remain)
	roleMinDuration           = 22.0,  -- Seconds before re-evaluating squad orders
	roleStaggerMod            = 10,    -- Per-squad stagger added to role duration
	captureObjectiveBonus     = 180.0, -- Extra score discount on objectives for "capture" squads
	factoryBonusScore         = 140.0, -- Score discount for Factory objectives
	offensiveEnemyObjBonus    = 120.0, -- Extra discount on enemy-owned objectives for offensive squads
	turretHazardPenalty       = 90.0,  -- Penalty on objectives guarded by enemy AutoTurrets
	squadSpreadPenalty        = 400.0, -- Penalty if another friendly squad targets the same objective

	-- Friendly player approach ("spot within 25m -> confirm sequentially -> walk 20m toward player")
	followConfirmationTimer   = 5,     -- Seconds player must continuously satisfy follow condition before bots follow
	playerSpotRange           = 25.0,
	playerWalkDist            = 20.0,
	playerMinStopDist         = 1.8,
	playerApproachTimeout     = 12.0,
	playerApproachCooldown    = 10.0,

	-- Vehicle driving (land/amphibious: cars, trucks, tanks)
	driveVehicles             = false, -- Allow bots to enter and drive vehicles
	maxVehiclesPerTeam        = 1,     -- Max distinct vehicles concurrently driven/claimed by bots per team
	vehicleSearchRange        = 45.0,
	vehicleSearchInterval     = 1.0,
	vehicleMinTripDist        = 350.0, -- Only enter a vehicle if the goal is farther than this distance (meters)
	vehicleEnterDist          = 5.5,
	vehicleExitDist           = 20.0,
	vehicleCruiseSpeed        = 14.0,
	vehicleTurnSpeed          = 7.0,
	vehicleReverseSpeed       = -5.5,
	vehicleReverseTime        = 1.2,
	vehicleStuckCheckTime     = 1.5,
	vehicleStuckExitTime      = 5.0,
	vehicleExitCooldown       = 12.0,

	-- Formation & minimum separation (meters)
	minActorDistance          = 1.5,   -- Minimum distance to any other living bot or player
	wingmanBackOff            = 2.0,
	wingmanSideOff            = 1.8,
	wingmanStopDist           = 1.8,
	wingmanTetherDist         = 16.0,
	wingmanSprintDist         = 10.0,

	-- Combat & vision
	maxSightRange             = 85.0,
	visionFOV                 = 190.0, -- Full horizontal field of view in degrees (half-angle = 95 deg)
	maxFireRange              = 75.0,
	engageDistCapture         = 22.0,
	engageDistOffensive       = 14.0,
	engageRetreatDist         = 10.0,
	burstPeriod               = 1.45,
	burstOnTime               = 1.10,
	strafeFlipTime            = 2.5,

	-- Pathfinding, steering & stuck recovery
	roadSpeed                 = 3,     -- Pathfinding speed weight for road network on foot (normal paths = 1)
	roadSpeedVehicles         = 10,    -- Pathfinding speed weight for road network when driving vehicles
	objectiveStopDist         = 6.0,
	sprintMinDist             = 30.0,
	pathReplanInterval        = 1.6,
	pathGoalMoveThreshold     = 8.0,
	waypointReachDist         = 2.2,
	steerProbeDist            = 3.2,
	stuckCheckInterval        = 0.85,
	stuckMinMoveDist          = 0.7,
	escapeDuration            = 1.1,
	emptyPathEscapeDuration   = 1.0,

	-- PowerStruggle objective capture defaults (timing/requirements come from native MakeCapturable)
	defaultCaptureRadius      = 18.0,

	-- Equipment & fallback skins (overridden by SafeWriting.Settings.AISkins)
	weapons = {
		[0] = "FY71",
		[1] = "FY71",
		[2] = "SCAR",
	},
	defaultSkins = {
		[1] = { "Objects/Characters/Human/Asian/NK_Soldier/nk_soldier_jungle_cover_light_01.cdf" },
		[2] = { "Objects/Characters/Human/US/Marine/marine_caucasian_05.cdf" },
	},
}

-- =============================================================================
-- Persistent state (survives script reloads)
-- =============================================================================
BAI.managedBots     = BAI.managedBots     or {}   -- [botEntityId] = { team = int, deadAt = float|nil }
BAI.botState        = BAI.botState        or {}   -- [botEntityId] = per-bot runtime planning state
BAI.squads          = BAI.squads          or {}   -- array of squad tables (max 3 members each)
BAI.nextSquadId     = BAI.nextSquadId     or 1
BAI.captureState     = BAI.captureState     or {}   -- [groupEntityId] = capture state machine
BAI.vehicleCooldowns = BAI.vehicleCooldowns or {}   -- [vehicleEntityId] = expire _time
BAI.spawnCounter     = BAI.spawnCounter     or 0
BAI.lastFillTick    = BAI.lastFillTick    or nil
BAI.lastCaptureTime = BAI.lastCaptureTime or nil
BAI.lastLevelName   = BAI.lastLevelName   or ""

-- =============================================================================
-- Small math helpers
-- =============================================================================
local function vecSub2D(a, b)
	return { x = a.x - b.x, y = a.y - b.y, z = 0.0 }
end

local function vecLen2D(v)
	return math.sqrt(v.x * v.x + v.y * v.y)
end

local function vecLenSq2D(v)
	return v.x * v.x + v.y * v.y
end

local function vecDistSq2D(a, b)
	local dx = a.x - b.x
	local dy = a.y - b.y
	return dx * dx + dy * dy
end

local function vecNorm2D(v, fallback)
	local l = math.sqrt(v.x * v.x + v.y * v.y)
	if l > 0.001 then
		return { x = v.x / l, y = v.y / l, z = 0.0 }, l
	end
	if fallback then
		return { x = fallback.x, y = fallback.y, z = 0.0 }, 0.0
	end
	return { x = 0.0, y = 0.0, z = 0.0 }, 0.0
end

local function vecZero()
	return { x = 0.0, y = 0.0, z = 0.0 }
end

-- =============================================================================
-- Feature gate & map reset
-- =============================================================================

--- Returns true when multiplayer bot AI (`mp_ai >= 1`) is enabled.
function BAI:IsEnabled()
	return (tonumber(System.GetCVar("mp_ai")) or 0) >= 1
end

--- Clears level-scoped caches when the map changes (does not reset on script reload).
function BAI:CheckMapChange()
	local mapName = (GetMapName and GetMapName()) or ""
	if mapName ~= self.lastLevelName then
		self.lastLevelName   = mapName
		self.managedBots     = {}
		self.botState        = {}
		self.squads          = {}
		self.nextSquadId      = 1
		self.captureState     = {}
		self.vehicleCooldowns = {}
		self.lastFillTick     = nil
		self.lastCaptureTime = _time or 0
		return true
	end
	return false
end

-- =============================================================================
-- Outdoor spawning helpers
-- =============================================================================

--- Returns `isOutdoor, clampedZ`. Rejects deep water, interiors/ceilings, and tight walls.
function BAI:IsOutdoorSpawnPos(pos)
	local z = pos.z
	local terrainZ = System.GetTerrainElevation(pos)
	if z < terrainZ then
		z = terrainZ
	end

	-- Reject deep water
	if CryAction and CryAction.GetWaterInfo then
		local waterLevel = CryAction.GetWaterInfo({ x = pos.x, y = pos.y, z = z })
		if waterLevel and z < waterLevel - 0.5 then
			return false, z
		end
	end

	-- Require open sky directly overhead (no roof/ceiling/interior)
	local skyStart = { x = pos.x, y = pos.y, z = z + 1.2 }
	local skyEnd   = { x = pos.x, y = pos.y, z = z + 60.0 }
	if not Physics.RayTraceCheck(skyStart, skyEnd, NULL_ENTITY, NULL_ENTITY) then
		return false, z
	end

	-- Require horizontal clearance so the bot isn't wedged inside walls or props
	local dirs = {
		{ x =  1.6, y =  0.0 },
		{ x = -1.6, y =  0.0 },
		{ x =  0.0, y =  1.6 },
		{ x =  0.0, y = -1.6 },
	}
	local mid = { x = pos.x, y = pos.y, z = z + 1.0 }
	for _, d in ipairs(dirs) do
		local dst = { x = pos.x + d.x, y = pos.y + d.y, z = z + 1.0 }
		if not Physics.RayTraceCheck(mid, dst, NULL_ENTITY, NULL_ENTITY) then
			return false, z
		end
	end

	return true, z
end

--- Searches outward in concentric rings for the nearest valid outdoor spawn point.
function BAI:ResolveOutdoorSpawnPos(basePos)
	local ox, oy, oz = basePos.x, basePos.y, basePos.z

	local ok, z = self:IsOutdoorSpawnPos(basePos)
	if ok then
		return { x = ox, y = oy, z = z }
	end

	local radii = { 4, 8, 12, 18, 26, 36 }
	local samples = 12
	for _, r in ipairs(radii) do
		local startAngle = math.random() * 6.2831853
		for i = 0, samples - 1 do
			local ang = startAngle + (i * 6.2831853 / samples)
			local cx = ox + math.cos(ang) * r
			local cy = oy + math.sin(ang) * r
			local cz = System.GetTerrainElevation({ x = cx, y = cy, z = oz })
			local candidate = { x = cx, y = cy, z = cz }
			local cok, finalZ = self:IsOutdoorSpawnPos(candidate)
			if cok then
				return { x = cx, y = cy, z = finalZ }
			end
		end
	end

	local fallbackZ = System.GetTerrainElevation(basePos)
	if oz < fallbackZ then
		oz = fallbackZ
	end
	return { x = ox, y = oy, z = oz }
end

--- Picks a random outdoor spawn location at a team-owned bunker, factory, or base.
function BAI:FindSpawnPos(teamId)
	if not g_gameRules or not g_gameRules.game then
		return nil
	end

	local spawnLocs = g_gameRules.game:GetSpawnLocations()
	local chosen = nil

	if teamId == 1 or teamId == 2 then
		local teamGroups = {}
		local groups = g_gameRules.game:GetSpawnGroups()
		if groups then
			for _, groupId in pairs(groups) do
				if g_gameRules.game:GetTeam(groupId) == teamId then
					teamGroups[#teamGroups + 1] = groupId
				end
			end
		end

		local defGroupId = g_gameRules.game:GetTeamDefaultSpawnGroup(teamId)
		if defGroupId and defGroupId ~= NULL_ENTITY then
			local found = false
			for _, gid in ipairs(teamGroups) do
				if gid == defGroupId then
					found = true
					break
				end
			end
			if not found then
				teamGroups[#teamGroups + 1] = defGroupId
			end
		end

		if #teamGroups > 0 then
			local chosenGroupId = teamGroups[math.random(1, #teamGroups)]
			local groupLocs = {}
			if spawnLocs then
				for _, spawnId in pairs(spawnLocs) do
					if g_gameRules.game:GetSpawnLocationGroup(spawnId) == chosenGroupId then
						local ent = System.GetEntity(spawnId)
						if ent then
							groupLocs[#groupLocs + 1] = ent
						end
					end
				end
			end

			if #groupLocs > 0 then
				local outdoorLocs = {}
				for _, ent in ipairs(groupLocs) do
					if self:IsOutdoorSpawnPos(ent:GetWorldPos()) then
						outdoorLocs[#outdoorLocs + 1] = ent
					end
				end
				chosen = (#outdoorLocs > 0)
					and outdoorLocs[math.random(1, #outdoorLocs)]
					or  groupLocs[math.random(1, #groupLocs)]
			else
				chosen = System.GetEntity(chosenGroupId)
			end
		end
	end

	-- Fallback: any valid spawn location (prefer outdoor)
	if not chosen and spawnLocs then
		local anyLocs, outdoorLocs = {}, {}
		for _, spawnId in pairs(spawnLocs) do
			local ent = System.GetEntity(spawnId)
			if ent then
				anyLocs[#anyLocs + 1] = ent
				if self:IsOutdoorSpawnPos(ent:GetWorldPos()) then
					outdoorLocs[#outdoorLocs + 1] = ent
				end
			end
		end
		if #outdoorLocs > 0 then
			chosen = outdoorLocs[math.random(1, #outdoorLocs)]
		elseif #anyLocs > 0 then
			chosen = anyLocs[math.random(1, #anyLocs)]
		end
	end

	if not chosen then
		return nil
	end

	local pos = chosen:GetWorldPos()
	pos.x = pos.x + (math.random() * 4.0 - 2.0)
	pos.y = pos.y + (math.random() * 4.0 - 2.0)
	return self:ResolveOutdoorSpawnPos(pos)
end

-- =============================================================================
-- Bot lifecycle (spawn, remove, revive, FillWithAI)
-- =============================================================================

--- Picks a random unused name from `SafeWriting.Settings.PlayerNames` (Nomad pool).
function BAI:PickBotName()
	local namePool = SafeWriting and SafeWriting.Settings and SafeWriting.Settings.PlayerNames
	if namePool and #namePool > 0 then
		local candidates = {}
		for _, cand in ipairs(namePool) do
			if not GetPlayerByName(cand) and not System.GetEntityByName(cand) then
				candidates[#candidates + 1] = cand
			end
		end
		if #candidates > 0 then
			return candidates[math.random(1, #candidates)]
		end
	end
	return "AI_Grunt_" .. tostring(self.spawnCounter)
end

--- Picks a random `.cdf` skin for the given team from Settings.AISkins (or BAI.config.defaultSkins).
function BAI:PickBotSkin(teamId)
	local cfgSkins = SafeWriting and SafeWriting.Settings and SafeWriting.Settings.AISkins
	local skins = (cfgSkins and cfgSkins[teamId]) or self.config.defaultSkins[teamId]
	if skins and #skins > 0 then
		return skins[math.random(1, #skins)]
	end
	return nil
end

--- Equips and selects the default weapon for a bot's team and enables its AI/species.
function BAI:EquipAndEnableBot(bot, teamId)
	local weaponClass = self.config.weapons[teamId] or self.config.weapons[0]
	ItemSystem.GiveItem(weaponClass, bot.id, false)
	if bot.actor and bot.actor.SelectItemByName then
		bot.actor:SelectItemByName(weaponClass)
	end
	if bot.TriggerEvent then
		bot:TriggerEvent(AIEVENT_ENABLE)
	end
	if ENTITY_FLAG_TRIGGER_AREAS and bot.SetFlags then
		bot:SetFlags(ENTITY_FLAG_TRIGGER_AREAS, 0)
	end
	if teamId == 1 or teamId == 2 then
		g_gameRules.game:SetTeam(teamId, bot.id)
		if AI and AI.ChangeParameter then
			AI.ChangeParameter(bot.id, AIPARAM_SPECIES, teamId)
		end
	end
end

--- Spawns a new AI Grunt on `teamId` (1 = NK, 2 = US, 0 = none).
function BAI:SpawnBot(teamId, pos, dir)
	if not self:IsEnabled() then
		return nil
	end

	if not pos then
		pos = self:FindSpawnPos(teamId)
	else
		pos = self:ResolveOutdoorSpawnPos(pos)
	end
	if not pos then
		return nil
	end

	local botName = self:PickBotName()
	self.spawnCounter = self.spawnCounter + 1

	local props = {
		equip_EquipmentPack = "NK_Rifle",
		bAutoGenAIHidePts = 0,
	}
	local skin = self:PickBotSkin(teamId)
	if skin then
		props.fileModel = skin
	end

	local orientation = dir
		and { x = -dir.x, y = -dir.y, z = 0 }
		or  { x = 0, y = 1, z = 0 }

	local grunt = System.SpawnEntity({
		class = "Grunt",
		position = pos,
		orientation = orientation,
		name = botName,
		properties = props,
	})
	if not grunt then
		return nil
	end

	self:EquipAndEnableBot(grunt, teamId)
	self.botState[grunt.id] = nil
	return grunt
end

--- Removes a bot entity and cleans up its managed, planning, and objective-inside state.
function BAI:RemoveBot(botId)
	self.managedBots[botId] = nil
	self.botState[botId] = nil
	if botId then
		for groupId, tracked in pairs(self.captureState) do
			if tracked[botId] then
				tracked[botId] = nil
				local ent = System.GetEntity(groupId)
				if ent and ent.inside then
					local botEnt = System.GetEntity(botId)
					local areaId = (ent.Properties and ent.Properties.captureAreaId) or 0
					if botEnt and ent.Server and type(ent.Server.OnLeaveArea) == "function" then
						ent.Server.OnLeaveArea(ent, botEnt, areaId)
					else
						for i = #ent.inside, 1, -1 do
							if ent.inside[i] == botId then
								table.remove(ent.inside, i)
							end
						end
					end
				end
			end
		end
	end
	if botId and System.GetEntity(botId) then
		System.RemoveEntity(botId)
	end
end

--- Revives a dead bot in place (preserves name, skin, entity ID, and scoreboard K/D).
function BAI:ReviveBot(botId, teamId)
	local ent = botId and System.GetEntity(botId)
	if not ent or not ent.actor or not g_gameRules or not g_gameRules.game then
		return false
	end

	local pos = self:FindSpawnPos(teamId)
	if not pos then
		return false
	end

	local angles = { x = 0, y = 0, z = math.random() * 6.2831853 }
	g_gameRules.game:RevivePlayer(botId, pos, angles, teamId, true)
	self:EquipAndEnableBot(ent, teamId)
	self.botState[botId] = nil
	return true
end

--- Manages `SafeWriting.Settings.FillWithAI` (50% team cap, 1-for-1 player swap, revive cycle).
function BAI:UpdateFillWithAI()
	local enabled = SafeWriting and SafeWriting.Settings and SafeWriting.Settings.FillWithAI == true
	if not enabled or not self:IsEnabled() then
		for botId in pairs(self.managedBots) do
			self:RemoveBot(botId)
		end
		return
	end

	if not g_gameRules or not g_gameRules.game then
		return
	end
	if g_gameRules.GetState and g_gameRules:GetState() == "Reset" then
		return
	end

	local now = _time or 0
	self.lastFillTick = self.lastFillTick or (now - self.config.fillInterval - 1.0)
	if (now - self.lastFillTick) < self.config.fillInterval then
		return
	end
	self.lastFillTick = now

	local maxPlayers = tonumber(System.GetCVar("sv_maxplayers")) or 0
	if maxPlayers <= 0 then
		return
	end

	-- Prune deleted bots and revive dead bots on the revive cycle
	local isPS = (g_gameRules.class == "PowerStruggle" and g_gameRules.game.GetRemainingReviveCycleTime ~= nil)
	local reviveRemaining = isPS and (g_gameRules.game:GetRemainingReviveCycleTime() or 0) or 0

	for botId, info in pairs(self.managedBots) do
		local ent = System.GetEntity(botId)
		if not ent then
			self.managedBots[botId] = nil
			self.botState[botId] = nil
		else
			local health = (ent.actor and ent.actor.GetHealth) and ent.actor:GetHealth() or 1
			if health <= 0 then
				if not info.deadAt then
					info.deadAt = now
				else
					local deadTime = now - info.deadAt
					local readyToRevive
					if isPS then
						readyToRevive = (deadTime >= self.config.psMinDeadTime and reviveRemaining <= self.config.psReviveThreshold)
					else
						readyToRevive = (deadTime >= self.config.defaultReviveDelay)
					end
					if readyToRevive and self:ReviveBot(botId, info.team) then
						info.deadAt = nil
					end
				end
			else
				info.deadAt = nil
			end
		end
	end

	local function getTeamBots(teamId)
		local alive, dead = {}, {}
		for botId, info in pairs(self.managedBots) do
			if info.team == teamId then
				if info.deadAt then
					dead[#dead + 1] = botId
				else
					alive[#alive + 1] = botId
				end
			end
		end
		return alive, dead
	end

	local teamCount = g_gameRules.game:GetTeamCount()
	local players = g_gameRules.game:GetPlayers() or {}

	if teamCount > 1 then
		local realCounts = { [1] = 0, [2] = 0 }
		for _, pl in pairs(players) do
			if pl and pl.actor and pl.actor.GetChannel and pl.actor:GetChannel() > 0 then
				local t = g_gameRules.game:GetTeam(pl.id)
				if t == 1 or t == 2 then
					realCounts[t] = realCounts[t] + 1
				end
			end
		end

		local half = math.floor(maxPlayers / 2)
		local teamCaps = { [1] = half, [2] = maxPlayers - half }
		local spawnedThisTick = 0

		for teamId = 1, 2 do
			local aliveBots, deadBots = getTeamBots(teamId)
			local botCount = #aliveBots + #deadBots
			local maxBots = math.floor(teamCaps[teamId] * self.config.maxTeamBotFraction)
			-- Every real player on the team reduces the bot count 1-for-1 (and adds back when leaving)
			local targetBots = math.max(0, maxBots - realCounts[teamId])

			while botCount > targetBots and (#deadBots > 0 or #aliveBots > 0) do
				local removeId = (#deadBots > 0) and table.remove(deadBots) or table.remove(aliveBots)
				self:RemoveBot(removeId)
				botCount = botCount - 1
			end

			if botCount < targetBots and spawnedThisTick < 2 then
				local bot = self:SpawnBot(teamId)
				if bot then
					self.managedBots[bot.id] = { team = teamId, deadAt = nil }
					spawnedThisTick = spawnedThisTick + 1
				end
			end
		end
	else
		local realCount = 0
		for _, pl in pairs(players) do
			if pl and pl.actor and pl.actor.GetChannel and pl.actor:GetChannel() > 0 then
				realCount = realCount + 1
			end
		end

		local aliveBots, deadBots = getTeamBots(0)
		local botCount = #aliveBots + #deadBots
		local maxBots = math.floor(maxPlayers * self.config.maxTeamBotFraction)
		local targetBots = math.max(0, maxBots - realCount)

		while botCount > targetBots and (#deadBots > 0 or #aliveBots > 0) do
			local removeId = (#deadBots > 0) and table.remove(deadBots) or table.remove(aliveBots)
			self:RemoveBot(removeId)
			botCount = botCount - 1
		end

		if botCount < targetBots then
			local bot = self:SpawnBot(0)
			if bot then
				self.managedBots[bot.id] = { team = 0, deadAt = nil }
			end
		end
	end
end

-- =============================================================================
-- Squad management (max 3 per squad, Capture / Offensive roles)
-- =============================================================================

--- Returns true when running free-for-all InstantAction.
function BAI:IsFFA()
	return g_gameRules ~= nil and g_gameRules.class == "InstantAction"
end

--- Returns true if two entity IDs currently belong to the same squad.
function BAI:AreSquadMates(idA, idB)
	if not idA or not idB or idA == idB then
		return false
	end
	for _, sq in ipairs(self.squads) do
		local foundA, foundB = false, false
		for _, mid in ipairs(sq.members) do
			if mid == idA then foundA = true end
			if mid == idB then foundB = true end
		end
		if foundA and foundB then
			return true
		end
	end
	return false
end

--- Removes dead/missing/team-changed members from squads and promotes a new leader if needed.
function BAI:PruneSquads()
	local isFFA = self:IsFFA()
	local i = 1
	while i <= #self.squads do
		local sq = self.squads[i]
		local m = 1
		while m <= #sq.members do
			local mid = sq.members[m]
			local ent = System.GetEntity(mid)
			local valid = ent and ent.actor and not ent.actor:IsPlayer()
				and (ent.actor:GetHealth() or 0) > 0
				and (isFFA or g_gameRules.game:GetTeam(mid) == sq.teamId)
			if not valid then
				table.remove(sq.members, m)
			else
				m = m + 1
			end
		end

		if #sq.members == 0 then
			table.remove(self.squads, i)
		else
			local leaderValid = false
			for _, mid in ipairs(sq.members) do
				if mid == sq.leaderId then
					leaderValid = true
					break
				end
			end
			if not leaderValid then
				sq.leaderId = sq.members[1]
			end
			i = i + 1
		end
	end
end

--- Finds `botId`'s squad, joins the smallest eligible squad with room (< 3), or creates a new one.
-- In InstantAction (FFA), bots form squads with `teamId = 0` and fight all other squads and players.
function BAI:GetOrAssignSquad(botId, teamId)
	local isFFA = self:IsFFA()
	if not isFFA and teamId <= 0 then
		return nil
	end
	local sqTeam = isFFA and 0 or teamId

	for _, sq in ipairs(self.squads) do
		if sq.teamId == sqTeam then
			for _, mid in ipairs(sq.members) do
				if mid == botId then
					return sq
				end
			end
		end
	end

	local best = nil
	for _, sq in ipairs(self.squads) do
		if sq.teamId == sqTeam and #sq.members < self.config.maxSquadSize then
			if not best or #sq.members < #best.members then
				best = sq
			end
		end
	end

	if best then
		best.members[#best.members + 1] = botId
		return best
	end

	local sq = {
		id                  = self.nextSquadId,
		teamId              = sqTeam,
		leaderId            = botId,
		members             = { botId },
		role                = isFFA and "offensive" or "capture", -- "capture" | "offensive"
		objectiveId         = nil,
		roleExpireTime      = 0,
		orderEpoch          = 0,
		hasFollowGoal        = false,
		followGoalPos        = nil,
		followExpireTime     = 0,
		followCooldownUntil  = 0,
		followCandidateId    = nil,
		followCandidateTimer = 0.0,
		followSeenPlayer     = nil,
		followSeenDistSq     = 1e30,
		followSeenBotPos     = nil,
		vehicleId            = nil,
	}
	self.nextSquadId = self.nextSquadId + 1
	self.squads[#self.squads + 1] = sq
	return sq
end

--- Returns 1-based slot index for non-leader wingmen (0 for the leader).
function BAI:GetSquadMemberSlot(sq, botId)
	local slot = 0
	for _, mid in ipairs(sq.members) do
		if mid ~= sq.leaderId then
			slot = slot + 1
			if mid == botId then
				return slot
			end
		end
	end
	return 0
end

--- Assigns or rotates a squad's role ("capture" or "offensive") and target objective.
-- In InstantAction (FFA), squads roam randomly from SpawnGroup to SpawnGroup.
-- In team modes, at most `maxSquadsPerObjective` (2) squads may target the same objective.
function BAI:UpdateSquadOrders(sq, leaderEnt, leaderPos, now)
	if self:IsFFA() then
		local needNextSpawn = (now >= sq.roleExpireTime)
		if not needNextSpawn then
			local curEnt = sq.objectiveId and System.GetEntity(sq.objectiveId)
			if not curEnt then
				needNextSpawn = true
			elseif vecLen2D(vecSub2D(curEnt:GetWorldPos(), leaderPos)) <= self.config.ffaSpawnArriveDist then
				needNextSpawn = true
			end
		end
		if not needNextSpawn then
			return
		end

		sq.role = "offensive"
		sq.orderEpoch = sq.orderEpoch + 1
		sq.roleExpireTime = now + self.config.roleMinDuration + ((sq.id * 3) % self.config.roleStaggerMod)

		-- Gather SpawnGroups (fallback to SpawnGroup class entities, then SpawnLocations)
		local candidates = {}
		local groups = g_gameRules.game:GetSpawnGroups()
		if groups then
			for _, gid in pairs(groups) do
				if System.GetEntity(gid) then
					candidates[#candidates + 1] = gid
				end
			end
		end
		if #candidates == 0 then
			local sgEnts = System.GetEntitiesByClass("SpawnGroup")
			if sgEnts then
				for _, ent in ipairs(sgEnts) do
					if ent then
						candidates[#candidates + 1] = ent.id
					end
				end
			end
		end
		if #candidates == 0 then
			local locs = g_gameRules.game:GetSpawnLocations()
			if locs then
				for _, lid in pairs(locs) do
					if System.GetEntity(lid) then
						candidates[#candidates + 1] = lid
					end
				end
			end
		end

		if #candidates == 0 then
			sq.objectiveId = nil
			return
		end

		-- Prefer picking a different SpawnGroup than the one we just visited
		local filtered = {}
		if #candidates > 1 and sq.objectiveId then
			for _, cid in ipairs(candidates) do
				if cid ~= sq.objectiveId then
					filtered[#filtered + 1] = cid
				end
			end
		end
		local pool = (#filtered > 0) and filtered or candidates
		sq.objectiveId = pool[math.random(1, #pool)]
		return
	end

	local myTeam = sq.teamId

	local needNewOrder = (now >= sq.roleExpireTime)
	if not needNewOrder then
		local objEnt = sq.objectiveId and System.GetEntity(sq.objectiveId)
		if not objEnt or g_gameRules.game:GetTeam(sq.objectiveId) == myTeam then
			needNewOrder = true
		end
	end
	if not needNewOrder then
		return
	end

	local groups = g_gameRules.game:GetSpawnGroups() or {}
	local hasUncaptured = false
	for _, gid in pairs(groups) do
		if System.GetEntity(gid) and g_gameRules.game:GetTeam(gid) ~= myTeam then
			hasUncaptured = true
			break
		end
	end

	-- Balance capture vs offensive across friendly squads
	local counts = { capture = 0, offensive = 0 }
	for _, other in ipairs(self.squads) do
		if other.id ~= sq.id and other.teamId == myTeam then
			counts[other.role] = (counts[other.role] or 0) + 1
		end
	end

	local chosenRole = "offensive"
	if hasUncaptured then
		-- Weight "capture" higher than "offensive" (default 2:1) so squads prioritize objectives
		local capRatio = counts.capture / math.max(0.1, self.config.captureRoleWeight)
		local offRatio = counts.offensive
		if capRatio < offRatio then
			chosenRole = "capture"
		elseif offRatio < capRatio then
			chosenRole = "offensive"
		else
			chosenRole = (((sq.id + sq.orderEpoch) % 3) == 0) and "offensive" or "capture"
		end
	end

	sq.role = chosenRole
	sq.orderEpoch = sq.orderEpoch + 1
	sq.objectiveId = nil
	sq.roleExpireTime = now + self.config.roleMinDuration + ((sq.id * 3) % self.config.roleStaggerMod)

	-- Pick best uncaptured/enemy objective (max `maxSquadsPerObjective` squads per objective)
	local bestScore = 1e30
	local bestObjId = nil
	for _, gid in pairs(groups) do
		local ent = System.GetEntity(gid)
		if ent then
			local gTeam = g_gameRules.game:GetTeam(gid)
			if gTeam ~= myTeam then
				local assigned = 0
				for _, other in ipairs(self.squads) do
					if other.id ~= sq.id and other.teamId == myTeam and other.objectiveId == gid then
						assigned = assigned + 1
					end
				end

				-- Hard cap: at most `maxSquadsPerObjective` (2) squads may target the same objective
				if assigned < self.config.maxSquadsPerObjective then
					local gPos = ent:GetWorldPos()
					local score = vecLen2D(vecSub2D(gPos, leaderPos))

					if ent.class == "Factory" then
						score = score - self.config.factoryBonusScore
					end
					if chosenRole == "capture" then
						score = score - self.config.captureObjectiveBonus
					elseif chosenRole == "offensive" and gTeam ~= 0 then
						score = score - self.config.offensiveEnemyObjBonus
					end
					if leaderEnt.actor and leaderEnt.actor:IsPointGuardedByEnemyTurret(gPos, myTeam) then
						score = score + self.config.turretHazardPenalty
					end
					if assigned > 0 then
						score = score + self.config.squadSpreadPenalty * assigned
					end

					if score < bestScore then
						bestScore = score
						bestObjId = gid
					end
				end
			end
		end
	end

	sq.objectiveId = bestObjId
	if not sq.objectiveId then
		sq.role = "offensive"
	end
end

-- =============================================================================
-- Bot AI decision loop (planning, target scanning, steering, burst fire)
-- =============================================================================

--- Returns true if `other` is a valid hostile target for `bot` (ignores cloaked players).
-- In InstantAction (FFA), every actor outside `mySquad` is hostile.
function BAI:IsHostileActor(bot, myTeam, teamGame, other, mySquad)
	if not other or other.id == bot.id or not other.actor then
		return false
	end
	if (other.actor:GetHealth() or 0) <= 0 then
		return false
	end
	if other.IsHidden and other:IsHidden() then
		return false
	end
	if other.actor.GetSpectatorMode and other.actor:GetSpectatorMode() ~= 0 then
		return false
	end
	-- Cloaked players are completely invisible to AI bots
	if other.actor.GetNanoSuitMode and other.actor:GetNanoSuitMode() == NANOMODE_CLOAK then
		return false
	end

	if self:IsFFA() then
		if mySquad then
			for _, mid in ipairs(mySquad.members) do
				if mid == other.id then
					return false
				end
			end
		end
		return true
	end

	local otherTeam = g_gameRules.game:GetTeam(other.id) or 0
	if teamGame then
		if otherTeam == 0 then
			return false
		end
		if myTeam > 0 and otherTeam == myTeam then
			return false
		end
	elseif myTeam > 0 and otherTeam == myTeam then
		return false
	end

	return true
end

--- Returns true if `targetPos` lies within the bot's horizontal `config.visionFOV` cone.
function BAI:IsInFOV(myPos, myFwd, targetPos)
	local fov = self.config.visionFOV or 190.0
	if fov >= 360.0 then
		return true
	end
	local dirToTarget, dist = vecNorm2D(vecSub2D(targetPos, myPos))
	if dist < 0.01 then
		return true
	end
	local fwd2D = vecNorm2D(myFwd)
	if vecLenSq2D(fwd2D) < 0.001 then
		return true
	end
	local minDot = math.cos(math.rad(fov * 0.5))
	local dot = fwd2D.x * dirToTarget.x + fwd2D.y * dirToTarget.y
	return dot >= minDot
end

--- Gets or initializes persistent per-bot runtime planning state.
function BAI:GetBotState(botId, myPos)
	local st = self.botState[botId]
	if not st then
		self.nextSeed = (self.nextSeed or 0) + 1
		st = {
			seed         = self.nextSeed,
			targetId     = nil,
			objectiveId  = nil,
			lastPos      = { x = myPos.x, y = myPos.y, z = myPos.z },
			scanTimer    = 0.0,
			objTimer     = 0.0,
			fireTimer    = 0.0,
			strafeTimer  = 0.0,
			strafeSign   = 1.0,
			stuckTimer   = 0.0,
			pathTimer    = 0.0,
			pathGoal     = vecZero(),
			path         = {},
			pathIdx      = 1,
			escapeDir        = vecZero(),
			escapeTimer      = 0.0,
			vehTargetId      = nil,
			vehSearchTimer   = 0.0,
			vehPathTimer     = 0.0,
			vehPathGoal      = vecZero(),
			vehPath          = {},
			vehPathIdx       = 1,
			vehStuckTimer    = 0.0,
			vehStuckTotal    = 0.0,
			vehReverseTimer  = 0.0,
			vehLastPos       = { x = myPos.x, y = myPos.y, z = myPos.z },
		}
		self.botState[botId] = st
	end
	return st
end

--- Returns true if a bot may enter `vehEnt` (land/amphibious, intact, unlocked, same/neutral team, allowed by GameRules).
function BAI:CanBotEnterVehicle(bot, vehEnt, myTeam, info, needDriverSeat)
	if not vehEnt or not info or not info.isLand or info.isDestroyed or info.isFlipped then
		return false
	end
	if info.isLocked then
		return false
	end
	local vTeam = info.teamId or (g_gameRules and g_gameRules.game and g_gameRules.game:GetTeam(vehEnt.id)) or 0
	if vTeam ~= 0 and vTeam ~= myTeam then
		return false
	end
	if needDriverSeat then
		if info.driverId or not info.hasFreeDriverSeat then
			return false
		end
	elseif not info.hasFreePassengerSeat then
		return false
	end
	if g_gameRules and type(g_gameRules.CanEnterVehicle) == "function" then
		if g_gameRules:CanEnterVehicle(vehEnt, bot.id) == false then
			return false
		end
	end
	return true
end

--- Counts distinct vehicles currently occupied or claimed by living AI Grunts on `myTeam`.
function BAI:CountTeamAIVehicles(myTeam, allActors, excludeBotId)
	local used = {}
	local count = 0
	for _, other in ipairs(allActors) do
		if other and other.id ~= excludeBotId and other.class == "Grunt" and other.actor
			and (other.actor:GetHealth() or 0) > 0 then
			local oTeam = g_gameRules.game:GetTeam(other.id) or 0
			if oTeam == myTeam then
				local vid = other.actor.GetLinkedVehicleId and other.actor:GetLinkedVehicleId() or nil
				if vid and vid ~= NULL_ENTITY and not used[vid] then
					used[vid] = true
					count = count + 1
				end
				local ost = self.botState[other.id]
				if ost and ost.vehTargetId and not used[ost.vehTargetId] then
					local vEnt = System.GetEntity(ost.vehTargetId)
					if vEnt and vEnt.vehicle then
						used[ost.vehTargetId] = true
						count = count + 1
					else
						ost.vehTargetId = nil
					end
				end
			end
		end
	end
	return count
end

--- Finds the nearest usable land/amphibious vehicle for a bot to drive (or join as passenger).
function BAI:FindNearbyVehicle(bot, actor, myPos, myTeam, now)
	local ents = System.GetEntitiesInSphere(myPos, self.config.vehicleSearchRange)
	if not ents then
		return nil
	end

	local bestId = nil
	local bestDistSq = self.config.vehicleSearchRange * self.config.vehicleSearchRange
	for _, ent in ipairs(ents) do
		if ent and ent.vehicle and ent.id ~= bot.id then
			local cd = self.vehicleCooldowns[ent.id]
			if not cd or now >= cd then
				local info = actor:GetAIVehicleInfo(ent.id)
				if self:CanBotEnterVehicle(bot, ent, myTeam, info, true) then
					local vPos = ent:GetWorldPos()
					local dSq = vecDistSq2D(vPos, myPos)
					if dSq < bestDistSq and not actor:IsPointGuardedByEnemyTurret(vPos, myTeam) then
						local inWater = false
						if CryAction and CryAction.GetWaterInfo then
							local wl = CryAction.GetWaterInfo(vPos)
							if wl and vPos.z < wl - 1.0 then
								inWater = true
							end
						end
						if not inWater then
							bestDistSq = dSq
							bestId = ent.id
						end
					end
				end
			end
		end
	end

	return bestId
end

--- Updates a bot currently seated inside a vehicle (driver navigation along roads or passenger ride-along).
function BAI:UpdateBotInVehicle(bot, actor, st, sq, isLeader, myTeam, vehId, frameTime, now)
	local myId = bot.id

	if not self.config.driveVehicles then
		actor:ExitAIVehicle(true)
		if sq and sq.vehicleId == vehId then sq.vehicleId = nil end
		return
	end

	local vehEnt = System.GetEntity(vehId)
	local info = actor:GetAIVehicleInfo(vehId)
	if not vehEnt or not info or not info.isLand or info.isDestroyed or info.isFlipped then
		actor:ExitAIVehicle(true)
		if sq and sq.vehicleId == vehId then sq.vehicleId = nil end
		return
	end
	local driverId = info.driverId

	local vehPos = vehEnt:GetWorldPos()
	if CryAction and CryAction.GetWaterInfo then
		local wl = CryAction.GetWaterInfo(vehPos)
		if wl and vehPos.z < wl - 1.2 then
			actor:ExitAIVehicle(true)
			self.vehicleCooldowns[vehId] = now + self.config.vehicleExitCooldown
			if sq and sq.vehicleId == vehId then sq.vehicleId = nil end
			return
		end
	end

	if driverId == myId then
		if isLeader and sq then
			sq.vehicleId = vehId
			self:UpdateSquadOrders(sq, bot, vehPos, now)
			st.objectiveId = sq.objectiveId
		end

		local objEnt = st.objectiveId and System.GetEntity(st.objectiveId)
		local shouldExit = (sq and sq.hasFollowGoal) or (not objEnt)
		local goalPos = objEnt and objEnt:GetWorldPos() or vehPos
		local goalDist = vecLen2D(vecSub2D(goalPos, vehPos))
		if shouldExit or goalDist <= self.config.vehicleExitDist then
			actor:ExitAIVehicle(false)
			self.vehicleCooldowns[vehId] = now + self.config.vehicleExitCooldown
			if sq and sq.vehicleId == vehId then sq.vehicleId = nil end
			st.vehPath = {}
			st.vehPathIdx = 1
			st.vehStuckTimer = 0.0
			st.vehStuckTotal = 0.0
			st.vehReverseTimer = 0.0
			return
		end

		-- Stuck / reverse recovery
		if st.vehReverseTimer > 0.0 then
			st.vehReverseTimer = st.vehReverseTimer - frameTime
		end
		st.vehStuckTimer = st.vehStuckTimer + frameTime
		if st.vehStuckTimer >= self.config.vehicleStuckCheckTime then
			local movedSq = vecDistSq2D(vehPos, st.vehLastPos)
			st.vehLastPos = { x = vehPos.x, y = vehPos.y, z = vehPos.z }
			st.vehStuckTimer = 0.0
			if movedSq < 6.25 then
				st.vehStuckTotal = st.vehStuckTotal + self.config.vehicleStuckCheckTime
				if st.vehStuckTotal >= self.config.vehicleStuckExitTime then
					actor:ExitAIVehicle(false)
					self.vehicleCooldowns[vehId] = now + self.config.vehicleExitCooldown
					if sq and sq.vehicleId == vehId then sq.vehicleId = nil end
					st.vehStuckTotal = 0.0
					st.vehReverseTimer = 0.0
					return
				end
				st.vehReverseTimer = self.config.vehicleReverseTime
				st.vehPath = {}
				st.vehPathIdx = 1
			else
				st.vehStuckTotal = 0.0
			end
		end

		-- Replan road-weighted vehicle path
		st.vehPathTimer = st.vehPathTimer - frameTime
		local goalMoved = vecDistSq2D(goalPos, st.vehPathGoal) > (12.0 * 12.0)
		if st.vehPathTimer <= 0.0 or #st.vehPath == 0 or st.vehPathIdx > #st.vehPath or goalMoved then
			st.vehPathTimer = 1.5 + ((st.seed % 7) * 0.1)
			st.vehPathGoal = { x = goalPos.x, y = goalPos.y, z = goalPos.z }
			st.vehPath = actor:FindAIPath(goalPos, myTeam, self.config.roadSpeedVehicles, true) or {}
			st.vehPathIdx = 1
		end

		while st.vehPathIdx <= #st.vehPath do
			if vecDistSq2D(st.vehPath[st.vehPathIdx], vehPos) < (9.0 * 9.0) then
				st.vehPathIdx = st.vehPathIdx + 1
			else
				break
			end
		end

		-- Pick a slightly ahead lookahead waypoint for smoother vehicle steering
		local wp = st.vehPath[st.vehPathIdx] or goalPos
		if st.vehPath[st.vehPathIdx] then
			for idx = st.vehPathIdx, #st.vehPath do
				wp = st.vehPath[idx]
				if vecDistSq2D(wp, vehPos) >= (14.0 * 14.0) then
					break
				end
			end
		end

		local toWp = vecNorm2D(vecSub2D(wp, vehPos), vehEnt:GetDirectionVector(1))
		toWp = actor:ApplyAITurretAvoidance(toWp, myTeam) or toWp
		local targetPt = { x = vehPos.x + toWp.x * 20.0, y = vehPos.y + toWp.y * 20.0, z = vehPos.z }

		local vehFwd = vecNorm2D(vehEnt:GetDirectionVector(1), toWp)
		local dot = vehFwd.x * toWp.x + vehFwd.y * toWp.y
		local desiredSpeed = self.config.vehicleCruiseSpeed
		if st.vehReverseTimer > 0.0 or (dot < -0.25 and goalDist > 12.0) then
			desiredSpeed = self.config.vehicleReverseSpeed
		elseif dot < 0.70 then
			desiredSpeed = self.config.vehicleTurnSpeed
		end

		actor:SetAIDriveControl(targetPt, desiredSpeed, false)
	else
		-- Passenger: stay only while a living friendly actor drives the vehicle
		if not driverId then
			actor:ExitAIVehicle(false)
			return
		end
		local driverEnt = System.GetEntity(driverId)
		if not driverEnt or not driverEnt.actor or (driverEnt.actor:GetHealth() or 0) <= 0 then
			actor:ExitAIVehicle(false)
			return
		end
		if self:IsFFA() then
			if not self:AreSquadMates(myId, driverId) then
				actor:ExitAIVehicle(false)
			end
		elseif g_gameRules.game:GetTeam(driverId) ~= myTeam then
			actor:ExitAIVehicle(false)
		end
	end
end

--- Updates one living Grunt entity and sends its desired commands to C++ via `actor:SetAIControl`.
function BAI:UpdateBot(bot, frameTime, allActors, teamGame, now)
	local myId = bot.id
	local actor = bot.actor
	if not actor or (actor:GetHealth() or 0) <= 0 then
		local deadSt = self.botState[myId]
		if deadSt then deadSt.vehTargetId = nil end
		if actor and actor.ClearAIControl then
			actor:ClearAIControl()
		end
		return
	end

	-- Keep C++ vehicle permission synchronized with reloadable BAI.config.driveVehicles
	if actor.SetAIAllowVehicles then
		actor:SetAIAllowVehicles(self.config.driveVehicles == true)
	end

	local myTeam = g_gameRules.game:GetTeam(myId) or 0
	local myPos = bot:GetWorldPos()
	local eyePos = { x = myPos.x, y = myPos.y, z = myPos.z + 1.5 }
	local myFwd = bot:GetDirectionVector(1)
	local st = self:GetBotState(myId, myPos)

	-- Resolve squad early so FFA hostility checks & vehicle sharing can reference it
	local isFFA = self:IsFFA()
	local sq = self:GetOrAssignSquad(myId, myTeam)
	local isLeader = (not sq or sq.leaderId == myId)

	-- Handle bot currently inside a vehicle
	local linkedVehId = actor.GetLinkedVehicleId and actor:GetLinkedVehicleId() or nil
	if linkedVehId and linkedVehId ~= NULL_ENTITY then
		self:UpdateBotInVehicle(bot, actor, st, sq, isLeader, myTeam, linkedVehId, frameTime, now)
		return
	end
	if sq and isLeader and sq.vehicleId then
		sq.vehicleId = nil
	end
	st.vehStuckTimer = 0.0
	st.vehStuckTotal = 0.0
	st.vehReverseTimer = 0.0

	st.scanTimer   = st.scanTimer - frameTime
	st.objTimer    = st.objTimer - frameTime
	st.strafeTimer = st.strafeTimer + frameTime
	st.fireTimer   = st.fireTimer + frameTime
	if st.escapeTimer > 0.0 then
		st.escapeTimer = st.escapeTimer - frameTime
	end
	if st.strafeTimer > self.config.strafeFlipTime then
		st.strafeTimer = 0.0
		st.strafeSign  = -st.strafeSign
	end

	-- 1. Validate current enemy target
	local targetEnt = st.targetId and System.GetEntity(st.targetId) or nil
	if not self:IsHostileActor(bot, myTeam, teamGame, targetEnt, sq) then
		st.targetId = nil
		targetEnt = nil
	end

	local hasLOS = false
	local nearestEnemyPos = nil
	local nearestEnemyDistSq = 1e30

	-- 2. Scan hostile actors (and find nearest enemy for offensive squads)
	if st.scanTimer <= 0.0 or not targetEnt then
		st.scanTimer = self.config.scanInterval
		st.targetId = nil
		targetEnt = nil

		local bestDistSq = self.config.maxSightRange * self.config.maxSightRange
		for _, other in ipairs(allActors) do
			if self:IsHostileActor(bot, myTeam, teamGame, other, sq) then
				local oPos = other:GetWorldPos()
				local dSq = vecDistSq2D(oPos, myPos)
				if dSq < nearestEnemyDistSq then
					nearestEnemyDistSq = dSq
					nearestEnemyPos = oPos
				end
				if dSq <= bestDistSq and self:IsInFOV(myPos, myFwd, oPos) then
					local aimPt = { x = oPos.x, y = oPos.y, z = oPos.z + 1.2 }
					if actor:HasAILOS(aimPt, self.config.maxSightRange, other.id) then
						bestDistSq = dSq
						st.targetId = other.id
						targetEnt = other
						hasLOS = true
					end
				end
			end
		end
	else
		local oPos = targetEnt:GetWorldPos()
		if self:IsInFOV(myPos, myFwd, oPos) then
			local aimPt = { x = oPos.x, y = oPos.y, z = oPos.z + 1.2 }
			hasLOS = actor:HasAILOS(aimPt, self.config.maxSightRange, targetEnt.id)
		end
		if not hasLOS then
			st.targetId = nil
			targetEnt = nil
		end
	end

	-- 3. Squad orders and 25m -> 20m friendly player approach (team modes only, with sequential confirmation timer)
	local squadRole = sq and sq.role or "capture"
	local leaderEnt = nil
	local squadFormationPos = myPos
	local distToSquadSlot = 0.0
	local distToSquadLeader = 0.0
	local hasFollowGoal = false
	local followFormationPos = myPos
	local distToFollowGoal = 0.0

	if sq then
		if sq.hasFollowGoal then
			local d = vecLen2D(vecSub2D(sq.followGoalPos, myPos))
			if (isLeader and d <= 2.2) or now >= sq.followExpireTime then
				sq.hasFollowGoal = false
				sq.followCooldownUntil = now + self.config.playerApproachCooldown
			end
		end

		if not isFFA and not sq.hasFollowGoal and now >= sq.followCooldownUntil and myTeam > 0 then
			local bestPlDistSq = self.config.playerSpotRange * self.config.playerSpotRange
			local bestPlayer = nil
			local keptCandidate = false
			for _, other in ipairs(allActors) do
				if other.actor and other.actor:IsPlayer() and (other.actor:GetHealth() or 0) > 0
					and not (other.IsHidden and other:IsHidden())
					and (not other.actor.GetSpectatorMode or other.actor:GetSpectatorMode() == 0)
					and g_gameRules.game:GetTeam(other.id) == myTeam then
					local oPos = other:GetWorldPos()
					local dSq = vecDistSq2D(oPos, myPos)
					if dSq <= bestPlDistSq and self:IsInFOV(myPos, myFwd, oPos) then
						local aimPt = { x = oPos.x, y = oPos.y, z = oPos.z + 1.2 }
						if actor:HasAILOS(aimPt, self.config.playerSpotRange, other.id) then
							-- Prefer the current sequential confirmation candidate so another player passing closer doesn't reset it
							if sq.followCandidateId and other.id == sq.followCandidateId then
								bestPlayer = other
								bestPlDistSq = dSq
								keptCandidate = true
								break
							elseif not keptCandidate and dSq < bestPlDistSq then
								bestPlDistSq = dSq
								bestPlayer = other
							end
						end
					end
				end
			end

			if bestPlayer then
				if (sq.followCandidateId and bestPlayer.id == sq.followCandidateId) or not sq.followSeenPlayer
					or (sq.followSeenPlayer.id ~= sq.followCandidateId and bestPlDistSq < sq.followSeenDistSq) then
					sq.followSeenPlayer = bestPlayer
					sq.followSeenDistSq = bestPlDistSq
					sq.followSeenBotPos = myPos
				end
			end
		end

		if sq.hasFollowGoal then
			hasFollowGoal = true
			local dirToGoal = vecNorm2D(vecSub2D(sq.followGoalPos, myPos), myFwd)
			local rightDir = { x = dirToGoal.y, y = -dirToGoal.x, z = 0.0 }
			local memberIdx = 0
			for idx, mid in ipairs(sq.members) do
				if mid == myId then
					memberIdx = idx - 1
					break
				end
			end
			local backOff = (memberIdx == 0) and 0.0 or 2.0
			local sideOff = (memberIdx == 0) and 0.0 or (((memberIdx % 2) == 1) and -2.0 or 2.0)
			followFormationPos = {
				x = sq.followGoalPos.x - dirToGoal.x * backOff + rightDir.x * sideOff,
				y = sq.followGoalPos.y - dirToGoal.y * backOff + rightDir.y * sideOff,
				z = sq.followGoalPos.z,
			}
			distToFollowGoal = vecLen2D(vecSub2D(followFormationPos, myPos))
		end

		if isLeader then
			self:UpdateSquadOrders(sq, bot, myPos, now)
		else
			leaderEnt = System.GetEntity(sq.leaderId)
			if leaderEnt and leaderEnt.actor and (leaderEnt.actor:GetHealth() or 0) > 0 then
				local lPos = leaderEnt:GetWorldPos()
				local lFwd = vecNorm2D(leaderEnt:GetDirectionVector(1), { x = 0, y = 1, z = 0 })
				local lRight = { x = lFwd.y, y = -lFwd.x, z = 0.0 }
				local slotIdx = self:GetSquadMemberSlot(sq, myId)
				local sideSign = ((slotIdx % 2) == 1) and -1.0 or 1.0
				squadFormationPos = {
					x = lPos.x - lFwd.x * self.config.wingmanBackOff + lRight.x * (self.config.wingmanSideOff * sideSign),
					y = lPos.y - lFwd.y * self.config.wingmanBackOff + lRight.y * (self.config.wingmanSideOff * sideSign),
					z = lPos.z,
				}
				distToSquadSlot   = vecLen2D(vecSub2D(squadFormationPos, myPos))
				distToSquadLeader = vecLen2D(vecSub2D(lPos, myPos))
			else
				leaderEnt = nil
			end
		end

		squadRole      = sq.role
		st.objectiveId = sq.objectiveId
	elseif st.objTimer <= 0.0 or not st.objectiveId then
		-- Fallback solo objective targeting when bot has no team
		st.objTimer = 1.0
		st.objectiveId = nil
		local groups = g_gameRules.game:GetSpawnGroups() or {}
		local bestFactSq, bestFactId = 1e30, nil
		local bestGrpSq, bestGrpId   = 1e30, nil
		for _, gid in pairs(groups) do
			local ent = System.GetEntity(gid)
			if ent and (myTeam <= 0 or g_gameRules.game:GetTeam(gid) ~= myTeam) then
				local dSq = vecDistSq2D(ent:GetWorldPos(), myPos)
				if ent.class == "Factory" then
					if dSq < bestFactSq then bestFactSq, bestFactId = dSq, gid end
				elseif dSq < bestGrpSq then
					bestGrpSq, bestGrpId = dSq, gid
				end
			end
		end
		st.objectiveId = bestFactId or bestGrpId
	end

	-- 4. Movement & look/aim planning
	local moveDir = vecZero()
	local lookPos = { x = eyePos.x + myFwd.x * 10.0, y = eyePos.y + myFwd.y * 10.0, z = eyePos.z }
	local aimPos = lookPos
	local firePos = vecZero()
	local hasFireTarget = false
	local targetDist = 1e30
	local wantSprint = false
	local wantJump = false

	local function followPathTo(goalPos, stopDist, allowSprint)
		local toGoal = vecSub2D(goalPos, myPos)
		local dist = vecLen2D(toGoal)
		if dist <= stopDist then
			st.path = {}
			st.pathIdx = 1
			return false
		end

		if st.escapeTimer > 0.0 and vecLenSq2D(st.escapeDir) > 0.01 then
			moveDir = st.escapeDir
			wantSprint = false
			lookPos = { x = eyePos.x + moveDir.x * 12.0, y = eyePos.y + moveDir.y * 12.0, z = eyePos.z }
			aimPos = lookPos
			return true
		end

		st.pathTimer = st.pathTimer - frameTime
		local goalMoved = vecDistSq2D(goalPos, st.pathGoal) > (self.config.pathGoalMoveThreshold * self.config.pathGoalMoveThreshold)
		if st.pathTimer <= 0.0 or #st.path == 0 or st.pathIdx > #st.path or goalMoved then
			st.pathTimer = self.config.pathReplanInterval + ((st.seed % 9) * 0.1)
			st.pathGoal = { x = goalPos.x, y = goalPos.y, z = goalPos.z }
			st.path = actor:FindAIPath(goalPos, myTeam, self.config.roadSpeed, false) or {}
			st.pathIdx = 1

			if #st.path == 0 then
				local goalDir = vecNorm2D(toGoal, myFwd)
				st.escapeDir = actor:FindAIEscapeDir(goalDir, st.strafeSign) or vecZero()
				st.escapeTimer = self.config.emptyPathEscapeDuration
				moveDir = st.escapeDir
				lookPos = { x = eyePos.x + moveDir.x * 12.0, y = eyePos.y + moveDir.y * 12.0, z = eyePos.z }
				aimPos = lookPos
				return true
			end
		end

		while st.pathIdx <= #st.path do
			if vecDistSq2D(st.path[st.pathIdx], myPos) < (self.config.waypointReachDist * self.config.waypointReachDist) then
				st.pathIdx = st.pathIdx + 1
			else
				break
			end
		end

		local wp = st.path[st.pathIdx] or goalPos
		local dir, wpLen = vecNorm2D(vecSub2D(wp, myPos))
		if wpLen > 0.1 then
			moveDir = dir
			wantSprint = allowSprint and (dist > self.config.sprintMinDist)
			lookPos = { x = eyePos.x + dir.x * 15.0, y = eyePos.y + dir.y * 15.0, z = eyePos.z }
			aimPos = lookPos
			return true
		end
		return false
	end

	local wingmanTethered = (not hasFollowGoal and not isLeader and leaderEnt and distToSquadLeader > self.config.wingmanTetherDist)
	local wingmanHolding  = (not hasFollowGoal and not isLeader and leaderEnt ~= nil)

	-- Optional vehicle boarding when `driveVehicles = true`
	local seekingVehicle = false
	if self.config.driveVehicles and not hasFollowGoal and not (targetEnt and hasLOS) then
		local desiredVehId = nil
		local driverOnly = true

		if not isLeader and sq and sq.vehicleId then
			local vEnt = System.GetEntity(sq.vehicleId)
			local info = actor:GetAIVehicleInfo(sq.vehicleId)
			if vEnt and info and info.driverId and self:CanBotEnterVehicle(bot, vEnt, myTeam, info, false) then
				desiredVehId = sq.vehicleId
				driverOnly = false
			end
		end

		if not desiredVehId and st.objectiveId then
			local maxVeh = math.max(0, math.floor(self.config.maxVehiclesPerTeam or 0))
			local objEnt = System.GetEntity(st.objectiveId)
			if maxVeh > 0 and objEnt and vecLen2D(vecSub2D(objEnt:GetWorldPos(), myPos)) > self.config.vehicleMinTripDist
				and self:CountTeamAIVehicles(myTeam, allActors, myId) < maxVeh then
				st.vehSearchTimer = st.vehSearchTimer - frameTime
				if st.vehTargetId then
					local cd = self.vehicleCooldowns[st.vehTargetId]
					local vEnt = System.GetEntity(st.vehTargetId)
					local info = actor:GetAIVehicleInfo(st.vehTargetId)
					if (cd and now < cd) or not self:CanBotEnterVehicle(bot, vEnt, myTeam, info, true) then
						st.vehTargetId = nil
					end
				end
				if not st.vehTargetId and st.vehSearchTimer <= 0.0 then
					st.vehSearchTimer = self.config.vehicleSearchInterval
					st.vehTargetId = self:FindNearbyVehicle(bot, actor, myPos, myTeam, now)
				end
				desiredVehId = st.vehTargetId
				driverOnly = true
			else
				st.vehTargetId = nil
			end
		end

		if desiredVehId then
			local vEnt = System.GetEntity(desiredVehId)
			if vEnt then
				local vPos = vEnt:GetWorldPos()
				local vDist = vecLen2D(vecSub2D(vPos, myPos))
				if vDist <= self.config.vehicleEnterDist then
					local maxVeh = math.max(0, math.floor(self.config.maxVehiclesPerTeam or 0))
					if not driverOnly or self:CountTeamAIVehicles(myTeam, allActors, myId) < maxVeh then
						if actor:EnterAIVehicle(desiredVehId, driverOnly) then
							st.vehTargetId = nil
							if isLeader and sq then
								sq.vehicleId = desiredVehId
							end
							return
						end
					else
						st.vehTargetId = nil
					end
				else
					followPathTo(vPos, self.config.vehicleEnterDist * 0.75, true)
					seekingVehicle = true
				end
			end
		end
	else
		st.vehTargetId = nil
	end

	if seekingVehicle then
		-- Already moving toward target vehicle
	elseif hasFollowGoal and not (targetEnt and hasLOS) then
		followPathTo(followFormationPos, 1.6, distToFollowGoal > 12.0)
	elseif wingmanTethered then
		followPathTo(squadFormationPos, self.config.wingmanStopDist, distToSquadLeader > self.config.wingmanSprintDist)
		wantSprint = (distToSquadLeader > self.config.wingmanSprintDist)
		if targetEnt and hasLOS then
			local oPos = targetEnt:GetWorldPos()
			firePos = { x = oPos.x, y = oPos.y, z = oPos.z + 1.2 }
			hasFireTarget = true
			targetDist = vecLen2D(vecSub2D(oPos, myPos))
			lookPos, aimPos = firePos, firePos
		end
	elseif targetEnt and hasLOS then
		local oPos = targetEnt:GetWorldPos()
		firePos = { x = oPos.x, y = oPos.y, z = oPos.z + 1.2 }
		hasFireTarget = true
		local toEnemyDir, dist = vecNorm2D(vecSub2D(oPos, myPos), myFwd)
		targetDist = dist
		local sideDir = { x = -toEnemyDir.y, y = toEnemyDir.x, z = 0.0 }
		local engageDist = (squadRole == "offensive") and self.config.engageDistOffensive or self.config.engageDistCapture

		if dist > engageDist then
			moveDir = toEnemyDir
		elseif dist < self.config.engageRetreatDist then
			moveDir = vecNorm2D({
				x = -toEnemyDir.x + sideDir.x * (st.strafeSign * 0.5),
				y = -toEnemyDir.y + sideDir.y * (st.strafeSign * 0.5),
				z = 0.0,
			}, sideDir)
		else
			moveDir = { x = sideDir.x * st.strafeSign, y = sideDir.y * st.strafeSign, z = 0.0 }
		end

		lookPos, aimPos = firePos, firePos
	elseif wingmanHolding then
		if not followPathTo(squadFormationPos, self.config.wingmanStopDist, distToSquadSlot > self.config.wingmanSprintDist) then
			local ang = st.strafeTimer * 1.2
			lookPos = { x = eyePos.x + math.cos(ang) * 15.0, y = eyePos.y + math.sin(ang) * 15.0, z = eyePos.z }
			aimPos = lookPos
		end
	elseif squadRole == "offensive" and nearestEnemyPos then
		followPathTo(nearestEnemyPos, 8.0, true)
	elseif st.objectiveId then
		local objEnt = System.GetEntity(st.objectiveId)
		if objEnt and not followPathTo(objEnt:GetWorldPos(), self.config.objectiveStopDist, true) then
			local ang = st.strafeTimer * 1.2
			lookPos = { x = eyePos.x + math.cos(ang) * 15.0, y = eyePos.y + math.sin(ang) * 15.0, z = eyePos.z }
			aimPos = lookPos
		end
	elseif nearestEnemyPos then
		followPathTo(nearestEnemyPos, 8.0, true)
	end

	-- 5. Enemy AutoTurret avoidance (C++ helper)
	moveDir = actor:ApplyAITurretAvoidance(moveDir, myTeam) or moveDir

	-- 6. Minimum 1.5m separation from all other living bots and players
	local minDist = self.config.minActorDistance
	local sepVec = vecZero()
	local tooClose = false
	for _, other in ipairs(allActors) do
		if other.id ~= myId and other.actor and (other.actor:GetHealth() or 0) > 0
			and not (other.IsHidden and other:IsHidden())
			and (not other.actor.GetSpectatorMode or other.actor:GetSpectatorMode() == 0) then
			local away = vecSub2D(myPos, other:GetWorldPos())
			local dSq = vecLenSq2D(away)
			if dSq < minDist * minDist then
				local d = math.sqrt(dSq)
				if d > 0.01 then
					away.x, away.y = away.x / d, away.y / d
				else
					away.x, away.y = ((st.seed % 2) == 0) and 1.0 or -1.0, 0.0
				end
				local w = 1.0 + (minDist - d) / minDist
				sepVec.x = sepVec.x + away.x * w
				sepVec.y = sepVec.y + away.y * w
				tooClose = true
			elseif dSq < (minDist + 0.35) * (minDist + 0.35) and vecLenSq2D(moveDir) > 0.01 then
				local d = math.sqrt(dSq)
				away.x, away.y = away.x / d, away.y / d
				local toward = moveDir.x * (-away.x) + moveDir.y * (-away.y)
				if toward > 0.0 then
					moveDir.x = moveDir.x + away.x * toward
					moveDir.y = moveDir.y + away.y * toward
				end
			end
		end
	end
	if tooClose and vecLenSq2D(sepVec) > 0.001 then
		sepVec = vecNorm2D(sepVec)
		if vecLenSq2D(moveDir) > 0.01 then
			moveDir = vecNorm2D({ x = sepVec.x * 1.5 + moveDir.x * 0.5, y = sepVec.y * 1.5 + moveDir.y * 0.5, z = 0.0 }, sepVec)
		else
			moveDir = sepVec
		end
		wantSprint = false
	elseif vecLenSq2D(moveDir) > 1.0 then
		moveDir = vecNorm2D(moveDir)
	end

	-- 7. Obstacle/slope steering & stuck wall-escape (C++ physics helpers)
	if vecLenSq2D(moveDir) > 0.01 then
		local steered, blocked, wallNormal = actor:SteerAI(moveDir, st.strafeSign, self.config.steerProbeDist)
		if steered then
			moveDir = steered
		end
		if blocked then
			wantSprint = false
		end

		st.stuckTimer = st.stuckTimer + frameTime
		if st.stuckTimer >= self.config.stuckCheckInterval then
			st.stuckTimer = 0.0
			local movedSq = vecDistSq2D(myPos, st.lastPos)
			if movedSq < (self.config.stuckMinMoveDist * self.config.stuckMinMoveDist) then
				st.strafeSign = -st.strafeSign
				st.path = {}
				st.pathIdx = 1
				st.pathTimer = 0.0
				local bias = (wallNormal and vecLenSq2D(wallNormal) > 0.01)
					and wallNormal
					or  { x = -moveDir.x, y = -moveDir.y, z = 0.0 }
				st.escapeDir = actor:FindAIEscapeDir(bias, st.strafeSign) or vecZero()
				st.escapeTimer = self.config.escapeDuration
				moveDir = st.escapeDir
			end
			st.lastPos = { x = myPos.x, y = myPos.y, z = myPos.z }
		end
	else
		st.stuckTimer = 0.0
		st.lastPos = { x = myPos.x, y = myPos.y, z = myPos.z }
	end

	-- 8. Burst fire decision & push control frame to C++ executor
	local wantFire = hasFireTarget and (targetDist < self.config.maxFireRange)
		and ((st.fireTimer % self.config.burstPeriod) < self.config.burstOnTime)

	actor:SetAIControl(moveDir, lookPos, aimPos, firePos, hasFireTarget, wantFire, wantSprint, wantJump)
end

-- =============================================================================
-- PowerStruggle objective capture for AI Grunts (native MakeCapturable integration)
-- =============================================================================
-- See Internals/GameRules/PowerStruggleUtils.lua (`MakeCapturable`):
--   * Native `entity.Server:OnEnterArea` / `OnLeaveArea` maintain `entity.inside`.
--   * Native `entity:UpdateCapture(frameTime)` checks `not IsDead()`,
--     `actor:GetSpectatorMode() == 0`, and `GetTeam(id)` with NO `IsPlayer()` check!
--   * When BOTH teams are in `entity.inside` (any mix of Players and Grunts),
--     native `UpdateCapture` automatically calls `SetContested(true)` and blocks
--     both sides symmetrically.
--   * The only player-only assumptions are `AwardPPCount` (`ClPP`) and
--     `AwardCPCount` (`ClRank`) inside `entity:Capture`, which send RMIs to
--     `actor:GetChannel()`. We guard those to skip channel <= 0.

--- Wraps `AwardPPCount` / `AwardCPCount` once on `g_gameRules` so Grunts inside
-- `entity.inside` during `entity:Capture` never trigger `RMI No such server channel 0`.
function BAI:EnsureGameRulesGuards()
	if not g_gameRules or g_gameRules.class ~= "PowerStruggle" or g_gameRules._baiPPCPGuarded then
		return
	end
	g_gameRules._baiPPCPGuarded = true

	if type(g_gameRules.AwardPPCount) == "function" then
		local origAwardPP = g_gameRules.AwardPPCount
		g_gameRules.AwardPPCount = function(rulesSelf, playerId, amount, why)
			local ent = playerId and System.GetEntity(playerId)
			if not ent or not ent.actor or (ent.actor:GetChannel() or 0) <= 0 then
				return
			end
			return origAwardPP(rulesSelf, playerId, amount, why)
		end
	end

	if type(g_gameRules.AwardCPCount) == "function" then
		local origAwardCP = g_gameRules.AwardCPCount
		g_gameRules.AwardCPCount = function(rulesSelf, playerId, amount)
			local ent = playerId and System.GetEntity(playerId)
			if not ent or not ent.actor or (ent.actor:GetChannel() or 0) <= 0 then
				return
			end
			return origAwardCP(rulesSelf, playerId, amount)
		end
	end
end

--- Syncs living AI Grunts into each capturable Factory/SpawnGroup's native `entity.inside`
-- list via `OnEnterArea` / `OnLeaveArea` so Crysis's stock `MakeCapturable` state machine
-- handles capture, uncapture, contest, links, flags, status boards, and alerts natively.
function BAI:UpdateObjectiveCapture()
	if not self:IsEnabled() then
		return
	end
	if not g_gameRules or g_gameRules.class ~= "PowerStruggle" or not g_gameRules.game then
		return
	end
	if g_gameRules.GetState and g_gameRules:GetState() ~= "InGame" then
		return
	end

	self:EnsureGameRulesGuards()

	local now = _time or 0
	self.lastCaptureTime = self.lastCaptureTime or now
	local dt = now - self.lastCaptureTime
	if dt < self.config.captureInterval then
		return
	end
	self.lastCaptureTime = now

	local groups = g_gameRules.game:GetSpawnGroups()
	if not groups then
		return
	end

	local defGroup1 = g_gameRules.game:GetTeamDefaultSpawnGroup(1)
	local defGroup2 = g_gameRules.game:GetTeamDefaultSpawnGroup(2)

	for _, groupId in pairs(groups) do
		if groupId ~= defGroup1 and groupId ~= defGroup2 then
			local ent = System.GetEntity(groupId)
			if ent and ent.capturable and ent.inside and ent.Server
				and type(ent.Server.OnEnterArea) == "function"
				and type(ent.Server.OnLeaveArea) == "function"
				and not ent.isLDCapturable and not ent.vehicle then

				local areaId = (ent.Properties and ent.Properties.captureAreaId) or 0
				local pos = ent:GetWorldPos()
				local radius = tonumber(ent.Properties and (ent.Properties.fRadius or ent.Properties.nCaptureAreaRadius))
					or self.config.defaultCaptureRadius

				local tracked = self.captureState[groupId]
				if not tracked then
					tracked = {}
					self.captureState[groupId] = tracked
				end

				-- Find all living team Grunts currently inside the objective area
				local present = {}
				local grunts = System.GetEntitiesInSphereByClass(pos, radius, "Grunt")
				if grunts then
					for _, g in ipairs(grunts) do
						if g and g.actor and not g:IsDead() and math.abs(g:GetWorldPos().z - pos.z) <= 10.0 then
							local t = g_gameRules.game:GetTeam(g.id) or 0
							if t == 1 or t == 2 then
								present[g.id] = g
								if not tracked[g.id] then
									tracked[g.id] = true
									ent.Server.OnEnterArea(ent, g, areaId)
								end
							end
						end
					end
				end

				-- Remove any Grunt we previously registered that left, died, changed team, or vanished
				for gid in pairs(tracked) do
					if not present[gid] then
						tracked[gid] = nil
						local gEnt = System.GetEntity(gid)
						if gEnt then
							ent.Server.OnLeaveArea(ent, gEnt, areaId)
						else
							for i = #ent.inside, 1, -1 do
								if ent.inside[i] == gid then
									table.remove(ent.inside, i)
								end
							end
						end
					end
				end

				-- Also prune any dead/deleted Grunt IDs that may have entered via engine area triggers
				for i = #ent.inside, 1, -1 do
					local eid = ent.inside[i]
					local e = System.GetEntity(eid)
					if not e then
						table.remove(ent.inside, i)
					elseif e.class == "Grunt" and (not e.actor or e:IsDead()) then
						table.remove(ent.inside, i)
						tracked[eid] = nil
					end
				end
			end
		end
	end
end

-- =============================================================================
-- SafeWriting plugin hook
-- =============================================================================

--- Called every server frame by SafeWriting via `MakePluginEvent("OnTimerTick", frameTime)`.
function BAI:OnTimerTick(frameTime)
	self:CheckMapChange()
	self:UpdateFillWithAI()
	self:UpdateObjectiveCapture()

	if not self:IsEnabled() or not g_gameRules or not g_gameRules.game then
		return
	end

	local dt = math.min(math.max(frameTime or 0.0, 0.0), 0.1)
	local now = _time or 0
	local teamGame = g_gameRules.game:GetTeamCount() > 1

	-- Collect all living actors once per tick for scanning & separation
	local allActors = {}
	local players = System.GetEntitiesByClass("Player")
	if players then
		for _, p in ipairs(players) do
			if p and p.actor then
				allActors[#allActors + 1] = p
			end
		end
	end

	local grunts = System.GetEntitiesByClass("Grunt")
	if grunts then
		for _, g in ipairs(grunts) do
			if g and g.actor then
				allActors[#allActors + 1] = g
			end
		end
	end

	self:PruneSquads()

	-- Reset per-tick friendly-player sighting trackers for sequential followConfirmationTimer
	for _, sq in ipairs(self.squads) do
		sq.followSeenPlayer = nil
		sq.followSeenDistSq = 1e30
		sq.followSeenBotPos = nil
	end

	if grunts then
		for _, g in ipairs(grunts) do
			if g and g.actor then
				self:UpdateBot(g, dt, allActors, teamGame, now)
			end
		end
	end

	-- Advance or reset each squad's sequential followConfirmationTimer
	if not self:IsFFA() then
		local confirmSec = math.max(0.0, self.config.followConfirmationTimer or 0.0)
		for _, sq in ipairs(self.squads) do
			if not sq.hasFollowGoal and now >= sq.followCooldownUntil then
				if sq.followSeenPlayer then
					if sq.followCandidateId == sq.followSeenPlayer.id then
						sq.followCandidateTimer = (sq.followCandidateTimer or 0.0) + dt
					else
						sq.followCandidateId = sq.followSeenPlayer.id
						sq.followCandidateTimer = dt
					end

					if sq.followCandidateTimer >= confirmSec then
						local pPos = sq.followSeenPlayer:GetWorldPos()
						local bPos = sq.followSeenBotPos or pPos
						local toP, d = vecNorm2D(vecSub2D(pPos, bPos))
						local walkDist = math.min(self.config.playerWalkDist, math.max(0.0, d - self.config.playerMinStopDist))
						if walkDist > 0.5 and d > 0.01 then
							sq.followGoalPos = { x = bPos.x + toP.x * walkDist, y = bPos.y + toP.y * walkDist, z = bPos.z }
							sq.hasFollowGoal = true
							sq.followExpireTime = now + self.config.playerApproachTimeout
						else
							sq.followCooldownUntil = now + self.config.playerApproachCooldown
						end
						sq.followCandidateId = nil
						sq.followCandidateTimer = 0.0
					end
				else
					sq.followCandidateId = nil
					sq.followCandidateTimer = 0.0
				end
			else
				sq.followCandidateId = nil
				sq.followCandidateTimer = 0.0
			end
		end
	end
end

-- =============================================================================
-- Reload-safe plugin registration
-- =============================================================================
if not BAI._registered then
	BAI._registered = true
	LoadPlugin(BAI)
elseif SafeWriting and SafeWriting.FuncContainer and SafeWriting.FuncContainer.Funcs then
	-- Refresh function references in-place so reloading never duplicates callbacks
	for name, list in pairs(SafeWriting.FuncContainer.Funcs) do
		if type(BAI[name]) == "function" then
			for _, entry in ipairs(list) do
				if entry[2] == BAI then
					entry[1] = BAI[name]
				end
			end
		end
	end
end
