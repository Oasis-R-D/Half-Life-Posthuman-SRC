/*
*
//
/// Copyright PackMail Industries 2026-2026, no rights reserved. (I'll sue you breh)
//
*
*/

/*

===== fire.cpp ==========================================================

  implementation of voxel based fire in GoldSource

*/

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "weapons.h"
#include "soundent.h"
#include "decals.h"
#include "UserMessages.h"

// C++ STD stuff
#include <vector>
#include <iterator>
#include <memory>
#include <map>

#include "fire.h"

CFireManager* FireManager;

#pragma region FireManager

CFireManager::CFireManager()
{
	if (FireManager)
	{
		ALERT(at_error, "Do not create multiple instances of FireManager::\n");
		return;
	}

	FireManager = this;

	voxelTemp.reserve(10);
}

CFireManager::~CFireManager()
{
	if (FireManager != this)
		return;

	FireManager = nullptr;
}

void CFireManager::Spawn()
{
	Precache();

	pev->nextthink = gpGlobals->time + 0.1;
	SetThink(&CFireManager::ManagerThink);
}

void CFireManager::Precache()
{
	// Flag this entity for removal if it's not the actual FireManager entity.
	if (FireManager != this)
	{
		UTIL_Remove(this);
		return;
	}

	PRECACHE_SOUND("soundscape_knockoffs/levels/Sector I/mediumfire_loop.wav");
	PRECACHE_SOUND("soundscape_knockoffs/levels/Sector I/ember_loop.wav");
	PRECACHE_SOUND("soundscape_knockoffs/levels/Sector I/carfire_loop.wav");
}

// Does std::erase_if()
void CFireManager::RemoveDead()
{
	for (auto it = voxelMap.begin(); it != voxelMap.end();)
	{
		if (!it->second || it->second->heat <= 0)
			it = voxelMap.erase(it);
		else
			++it;
	}
}

void CFireManager::ExtinguishFire(Vector pos, int heat, int radiusSquared)
{
	if (voxelMap.empty())
		return;

	if (radiusSquared > 0)
	{
		for (const auto& voxFire : voxelMap)
		{
			if ((voxFire.second->origin - pos).LengthSquared() < radiusSquared)
				voxFire.second->heat -= heat;
		}
	}
	else
	{
		auto voxFire = voxelMap.find(pos);
		if (voxFire != voxelMap.end() && (voxFire->second->origin - pos).LengthSquared() < radiusSquared)
			voxFire->second->heat -= heat;
	}
}

void CFireManager::AddFire(Vector pos, int heat)
{	
	// Check to make sure we aren't trying to add fire where fire already is
	if (!MergeFirePoints(pos, heat))
	{
		auto newFire = std::make_unique<CFireVoxel>();
		newFire->origin = pos;
		newFire->heat = heat;
		newFire->thinktime = gpGlobals->time + RANDOM_FLOAT(0.01, 0.1);
		newFire->spreadTime = gpGlobals->time + RANDOM_FLOAT(0.5, 1);
		newFire->activeCheckTime = gpGlobals->time + RANDOM_FLOAT(0.01, 0.33);

		voxelTemp.emplace_back(pos, std::move(newFire));

		if (RANDOM_LONG(0, 2) == 0)
			return;

		TraceResult GroundCheck;
		Vector newPos = pos;
		newPos.x += RANDOM_FLOAT(-8, 8);
		newPos.y += RANDOM_FLOAT(-8, 8);
		UTIL_TraceLine(newPos, newPos-Vector(0,0,sv_firesize.value*1.5), ignore_monsters, NULL, &GroundCheck);
		if (RANDOM_LONG(0,1))
			UTIL_DecalTrace(&GroundCheck, RANDOM_LONG(DECAL_SMALLSCORCH1, DECAL_SMALLSCORCH3), sv_firesize.value*1.5);
		else
			UTIL_DecalTrace(&GroundCheck, RANDOM_LONG(DECAL_SCORCH1, DECAL_SCORCH1), sv_firesize.value*1.5);
	}
}

void CFireManager::MergeInTemp()
{
	if (voxelTemp.empty())
		return;

	voxelMap.insert(std::make_move_iterator(voxelTemp.begin()), std::make_move_iterator(voxelTemp.end()));

	voxelTemp.clear();
	voxelTemp.reserve(10); // hold some space // TO-DO: verify capacity() is only 2

	if (voxelTemp.size() > 10)
		ALERT(at_error, "CFireManager: data leftover (%zu) in voxelTemp!\n", voxelTemp.size());
}

bool CFireManager::MergeFirePoints(Vector pos, int heat) 
{
	if (!voxelMap.empty())
	{
		auto voxFire = voxelMap.find(pos);
		if (voxFire != voxelMap.end())
		{
			voxFire->second->heat += heat;
			return true;
		}
	}

	// check voxelTemp aswell
	if (!voxelTemp.empty())
	{
		for (auto& tempvoxel : voxelTemp)
		{
			if (tempvoxel.second && tempvoxel.first == pos)
			{
				tempvoxel.second->heat += heat;
				return true;
			}
		}
	}

	return false;
}

void CFireManager::ManagerThink()
{
	// move in fire added from last think or elsewhere
	if (m_flNextMerge < gpGlobals->time)
	{
		MergeInTemp();
		m_flNextMerge = gpGlobals->time + 1;
	}

	// nothing to simulate
	if (voxelMap.empty())
	{
		pev->nextthink = gpGlobals->time + 0.75;
		return;
	}
	
	pev->nextthink = gpGlobals->time;

	// destroy dead fires this frame
	if (m_flNextClear < gpGlobals->time)
	{
		RemoveDead();
		m_flNextClear = gpGlobals->time + 2;
	}

	for (const auto& voxFire : voxelMap)
	{
		if (voxFire.second->thinktime <= gpGlobals->time)
			voxFire.second->Think();
	}
}

// Spawn fire in a ball
void CFireManager::FireExplosion(Vector pos, int radius, int heat)
{
	int firesize = sv_firesize.value; // spread out more
	int totalDist = radius * firesize;

	for (int i = -radius; i < radius; i++)
	{
		for (int j = -radius; j < radius; j++)
		{
			Vector newPos = pos + Vector(j * firesize, i * firesize, 0);
			float dist = (newPos-pos).Length();

			if (dist > totalDist)
				continue;

			AddFire(newPos, (dist / totalDist) * heat);
		}
	}
}

//=========================================================
#pragma endregion
#pragma region Per voxel functions
//=========================================================

void CFireVoxel::Think()
{
	if (heat <= 0)
		return;

	thinktime = gpGlobals->time + 0.125;

	SpawnParticles();
	
	DealDamage(); 

	if (activeCheckTime > 0 && activeCheckTime <= gpGlobals->time)
	{	
		if (CheckWallStick(origin))
			// Still stuck to a wall
			activeCheckTime = gpGlobals->time + RANDOM_FLOAT(3, 4);
		else
			// HOLY CRAP LOIS THE WALL MOVED
			activeCheckTime = -1;
	}

	// don't run spread code while falling
	if (CheckFall())
		return;

	heat -= 1;

	if (spreadTime > gpGlobals->time /*|| heat < 160*/)
		return;

	if (SpreadVertical())
	{
		spreadTime = gpGlobals->time + RANDOM_LONG(4, 10);
		//heat -= 150;
		return;
	}

	if (SpreadNormal())
	{
		spreadTime = gpGlobals->time + RANDOM_LONG(2, 6);
		//heat -= 150;
		return;
	}
}

// Returns true if the fire should "stick" there
bool CFireVoxel::CheckWallStick(Vector pos)
{
	bool foundSolid = false, foundEmpty = false;
	
	const float radius = sv_firesize.value / 2; // pretty sure firesize is diameter and not radius already

	for (int i = 0; i < 8; i++)
	{
		int dx = (i & 4) ? 1 : -1;
		int dy = (i & 2) ? 1 : -1;
		int dz = (i & 1) ? 1 : -1;

		Vector corner;

		corner.x = pos.x + dx * radius;
		corner.y = pos.y + dy * radius;
		corner.z = pos.z + dz * radius;

		if (UTIL_PointContents(corner) != CONTENTS_EMPTY)
		{
			foundSolid = true;
			UTIL_DebugPoint(corner, Vector(255, 0, 0));
		}
		else
		{
			foundEmpty = true;
			UTIL_DebugPoint(corner, Vector(0, 255, 0));
		}
		
		if (foundSolid && foundEmpty)
			return true; // Does stick here
	}

	if (foundSolid)
		heat -= 100; // stuck in wall, kill

	return false; // Fall
}

bool CFireVoxel::SpreadNormal()
{
	// spreads in 8 directions
	Vector VecFireSpread = origin;
	VecFireSpread.x += sv_firesize.value * (RANDOM_LONG(0, 1) * 2 - 1);
	VecFireSpread.y += sv_firesize.value * (RANDOM_LONG(0, 1) * 2 - 1);

	if (UTIL_PointContents(VecFireSpread) == CONTENTS_SOLID)
		return false; // Not a good spot // TO-DO: this breaks spreading on walls

	if (activeCheckTime > 0 && !CheckWallStick(VecFireSpread))
		return false;

	FireManager->AddFire(VecFireSpread, 150);

	return true;
}

bool CFireVoxel::SpreadVertical()
{
	int RNG = RANDOM_LONG(0, 4);
	if (RNG == 2)
		return false;

	if (RNG < 2) // only do one or the other this check
	{
		Vector up = origin + Vector(0, 0, sv_firesize.value);
		if (CheckWallStick(up))
		{
			FireManager->AddFire(up, 150);
			return true;
		}
	}
	else
	{
		Vector down = origin - Vector(0, 0, sv_firesize.value);
		if (CheckWallStick(down))
		{
			FireManager->AddFire(down, 150);
			return true;
		}
	}

	return false;
}

bool FireRadiusDamage2(Vector vecSrc, float flDamage, float flRadius)
{
	bool didHit = false;
	CBaseEntity* pEntity = NULL;
	TraceResult tr;
	Vector vecSpot;

	// iterate on all entities in the vicinity.
	while ((pEntity = UTIL_FindEntityInSphere(pEntity, vecSrc, flRadius)) != NULL)
	{
		if (pEntity->pev->iuser4 == -16)
			continue;

		if (pEntity->pev->takedamage != DAMAGE_NO)
		{
			//if (pEntity->pev->deadflag == DEAD_NO && pEntity->pev->waterlevel == 0)
				//pEntity->pev->iuser4 += 33;

			pEntity->TakeDamage(FireManager->pev, FireManager->pev, flDamage, DMG_BURN);
			didHit = true;
		}
	}

	return didHit;
}

void CFireVoxel::DealDamage()
{
	if (dmgTime > gpGlobals->time)
		return;

	if (FireRadiusDamage2(origin, 5, sv_firesize.value * 0.75))
		dmgTime = gpGlobals->time + 0.5;
	else
		dmgTime = gpGlobals->time + RANDOM_FLOAT(1, 2);
}

const void CFireVoxel::SpawnParticles()
{	
	int size = sv_firesize.value * 0.5; // a little over the size!

	// Spawn visuals
	Vector VecflameOrg = origin + RANDOM_VECTOR(-size, size);
	if (UTIL_PointContents(VecflameOrg) == CONTENTS_SOLID)
	{
		VecflameOrg = VecflameOrg + Vector(0, 0, sv_firesize.value * 0.33);
	}

	//if (RANDOM_LONG(0, heat) < 50)
		//return;

	if (heat < 1000)
		PLAYBACK_EVENT_FULL(0, NULL, g_sParticleEvent, 0.0, VecflameOrg, g_vecZero, 0.0, 0.0, PE_FIRE, 0, 0, 0);
		//UTIL_DebugPoint(origin, Vector(255, 255, 0));
	else
	{
		heat = V_min(heat, 1250);
		PLAYBACK_EVENT_FULL(0, NULL, g_sParticleEvent, 0.0, VecflameOrg, g_vecZero, 0.0, 0.0, PE_FIRE, 0, 0, 1);
	}
}

bool CFireVoxel::CheckFall()
{
	if (activeCheckTime > 0)
		return false; // Don't fall when stuck on a wall

	Vector newOrigin = origin - Vector(0, 0, sv_firesize.value);
	
	const float radius = sv_firesize.value / 2; // pretty sure firesize is diameter and not radius already

	bool foundEmpty = false;
	for (int i = 0; i < 8; i++)
	{
		int dx = (i & 4) ? 1 : -1;
		int dy = (i & 2) ? 1 : -1;
		int dz = (i & 1) ? 1 : -1;

		Vector corner;

		corner.x = newOrigin.x + dx * radius;
		corner.y = newOrigin.y + dy * radius;
		corner.z = newOrigin.z + dz * radius;

		if (UTIL_PointContents(corner) == CONTENTS_EMPTY)
		{
			foundEmpty = true;
			break;
		}
	}

	if (!foundEmpty)
		return false;
	
	if (UTIL_PointContents(newOrigin) != CONTENTS_WATER)
		FireManager->AddFire(newOrigin, heat - 3); // falling is very bad
	
	// mark for death
	heat = 0;

	return true;
}

//=========================================================
#pragma endregion
#pragma region Projectile
//=========================================================

LINK_ENTITY_TO_CLASS(phys_fire, CFireProjectile);
void CFireProjectile::FireShoot(unsigned int BLDamnt, int heat, int BLDSpeed, Vector VecSpawnPos, Vector vecDir, float BLLTGravity, float spread)
{
	for (unsigned int i = 0; i < BLDamnt; i++) // Allows multishot
	{
		// Create a new entity with CFireProjectile private data
		CFireProjectile* pBlood = GetClassPtr((CFireProjectile*)NULL);
		pBlood->pev->classname = MAKE_STRING("phys_fire");
		pBlood->m_vecVel = BLDSpeed;
		pBlood->m_SpawnPos = VecSpawnPos;
		pBlood->m_vecDir = vecDir;
		pBlood->m_Spread = spread;
		pBlood->pev->gravity = BLLTGravity;
		pBlood->pev->dmg = heat;
		pBlood->Spawn();
	}
}

void CFireProjectile::Spawn()
{
	Precache();

	pev->movetype = MOVETYPE_TOSS; // makes it have gravity
	pev->solid = SOLID_BBOX;

	UTIL_SetSize(pev, Vector(0, 0, 0), Vector(0, 0, 0));
	UTIL_SetOrigin(pev, m_SpawnPos);

	// TO-DO: use radial spread, this is not the proper way to do spread
	pev->velocity = ((m_vecDir + RANDOM_VECTOR(-m_Spread, m_Spread)) * m_vecVel); // Applies spread and velocity
	pev->owner = NULL;

	SetTouch(&CFireProjectile::DropTouch);
	SetThink(&CFireProjectile::AirThink);
	pev->nextthink = gpGlobals->time;
}

void CFireProjectile::Precache()
{
}

void CFireProjectile::DropTouch(CBaseEntity* pOther)
{
	Vector org = UTIL_GetGlobalTrace().vecEndPos;
	translateToFireSpace(org);

	FireManager->AddFire(org, pev->dmg);

	UTIL_Remove(this);
}

void CFireProjectile::AirThink()
{
	pev->nextthink = gpGlobals->time + 0.1f;

	PLAYBACK_EVENT_FULL(0, edict(), g_sParticleEvent, 0.0, pev->origin + pev->velocity * 0.1, g_vecZero, 0.0, 0.0, PE_FIRE, 0, 0, 0);

	if (pev->waterlevel == 0)
		return;

	SetThink(&CFireProjectile::SUB_Remove);
	pev->nextthink = gpGlobals->time;
}
/*
int CFireProjectile::ShouldCollide(CBaseEntity* pentTouched)
{
	if (pentTouched->IsBSPModel())
		return 1;
	else
		return 0;
}
*/
#pragma endregion