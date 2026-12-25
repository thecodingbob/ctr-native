#include <common.h>
#include <platform/custom-tracks/native_track_library.h>

// NOTE(aalhendi): These lists alternate between InstDef* and Instance* in place.
// Both records keep their peer at 0x2c.
// Alias-qualified slots and byte-safe peer reads support either declared type.
typedef void *LevInstDefLink CTR_MAY_ALIAS;
CTR_STATIC_ASSERT(offsetof(struct InstDef, ptrInstance) == offsetof(struct Instance, instDef));

static inline void *LevInstDef_Peer(const void *record)
{
	return (void *)CTR_ReadU32AlignedLE((const u8 *)record + offsetof(struct InstDef, ptrInstance));
}

static bool LevInstDef_IsDefinition(const struct Level *level, const void *record)
{
	return (uintptr_t)record - (uintptr_t)level->ptrInstDefs < level->numInstances * sizeof(struct InstDef);
}

/* Retail toggles each reference. Custom levels can share a visibility list
   across any number of blocks, so convert each slot only in the requested direction. */
static void LevInstDef_ConvertVisibility(struct mesh_info *mesh, struct Level *level, bool unpack, bool custom)
{
	const void *previous = NULL;
	for (int i = 0; i < mesh->numQuadBlock; i++)
	{
		struct PVS *pvs = mesh->ptrQuadBlockArray[i].pvs;
		if (!pvs || !pvs->visInstSrc) { continue; }
		// Retail toggles each reference. Only custom conversions are directional.
		if (custom && previous == pvs->visInstSrc) { continue; }
		previous = pvs->visInstSrc;
		for (LevInstDefLink *slot = (LevInstDefLink *)pvs->visInstSrc; *slot; slot++)
		{
			if (!custom || LevInstDef_IsDefinition(level, *slot) == unpack) { *slot = LevInstDef_Peer(*slot); }
		}
	}
}

void LevInstDef_UnPack(struct mesh_info *ptr_mesh_info)
{
	struct Level *level1 = GAME_TRACKER->level1;
	bool custom = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), GAME_TRACKER->levelID) != NULL;
	LevInstDef_ConvertVisibility(ptr_mesh_info, level1, true, custom);
	LevInstDefLink *visInstSrc = (LevInstDefLink *)level1->ptrInstDefPtrArray;

	if (visInstSrc != NULL)
	{
		// loop through all instDef pointers in the LEV
		for (; visInstSrc[0] != 0; visInstSrc++)
		{
			if (!custom || LevInstDef_IsDefinition(level1, *visInstSrc)) { *visInstSrc = LevInstDef_Peer(*visInstSrc); }
		}
	}
}


void LevInstDef_RePack(struct mesh_info *ptr_mesh_info, b32 boolAdvHub)
{
	struct Level *level1 = GAME_TRACKER->level1;
	bool custom = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), GAME_TRACKER->levelID) != NULL;
	LevInstDef_ConvertVisibility(ptr_mesh_info, level1, false, custom);
	LevInstDefLink *visInstSrc = (LevInstDefLink *)level1->ptrInstDefPtrArray;

	if (visInstSrc != NULL)
	{
		// loop through all instDef pointers in the LEV
		for (; visInstSrc[0] != NULL; visInstSrc++)
		{
			if (custom && LevInstDef_IsDefinition(level1, *visInstSrc)) { continue; }
			struct Instance *inst = visInstSrc[0];
			struct InstDef *instDef = inst->instDef;

			// if on adv hub
			if (boolAdvHub != 0)
			{
				struct Thread *th = inst->thread;
				if (th != 0)
				{
					th->flags |= THREAD_FLAG_DEAD;
				}

				// Return the level-owned instance to the free pool.
				RenderHistory_Forget(inst);
				LIST_AddFront(&GAME_TRACKER->JitPools.instance.free, (struct Item *)visInstSrc[0]);
			}

			// go back to instDef
			visInstSrc[0] = instDef;
		}
	}

	PROC_CheckAllForDead();
}
