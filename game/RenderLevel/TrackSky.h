#pragma once

#include <common.h>

/* Multi-area races reuse the credits slot for four sky descriptions
   followed by one area index per quad. The limits describe the source
   meshes, but transition quads can belong to a different area. */
enum { TRACK_SKY_AREAS = 4, TRACK_SKY_GLOW = 1, TRACK_SKY_VALID = 1 << 29 };

struct TrackSkyArea
{
	u32 end;
	struct Skybox *sky;
	struct SkyboxGlowGradient glow[3];
	u32 flags;
	u8 clear[12];
	u32 background;
};

struct TrackSkyTable
{
	struct TrackSkyArea areas[TRACK_SKY_AREAS];
	u8 indices[];
};

CTR_STATIC_ASSERT(sizeof(struct TrackSkyArea) == 64);

static inline const struct TrackSkyTable *TrackSky_Table(const struct Level *level)
{
	if (!(level->configFlags & TRACK_SKY_VALID)) { return NULL; }
	return (ST1_GETPOINTERS(level->ptrSpawnType1))[ST1_CREDITS];
}

static inline u16 TrackSky_CheckpointQuad(const struct Level *level, const struct Driver *driver)
{
	int checkpoint = driver ? driver->checkpoint.currentIndex : 0;
	if (checkpoint >= level->cnt_restart_points) { checkpoint = 0; }
	return level->checkpointQuads[checkpoint];
}

static inline void TrackSky_InitObjects(const struct Level *level, const struct Driver *driver, struct CameraDC *camera)
{
	// The countdown can start before either the camera or the kart has a contact quad.
	if (camera->visInstSrc || camera->ptrQuadBlock || driver->underDriver) { return; }
	const struct QuadBlock *blocks = level->ptr_mesh_info->ptrQuadBlockArray;
	const struct PVS *pvs = blocks[TrackSky_CheckpointQuad(level, driver)].pvs;
	if (pvs) { camera->visInstSrc = pvs->visInstSrc; }
}

static inline unsigned TrackSky_Area(const struct Level *level, const struct TrackSkyTable *table, const struct Driver *driver)
{
	const struct mesh_info *mesh = level->ptr_mesh_info;
	const struct QuadBlock *quad = driver ? driver->underDriver : NULL;
	uintptr_t offset = (uintptr_t)quad - (uintptr_t)mesh->ptrQuadBlockArray;
	if (quad && offset < mesh->numQuadBlock * sizeof(*quad) && offset % sizeof(*quad) == 0)
	{
		return table->indices[offset / sizeof(*quad)];
	}
	// An airborne driver may temporarily have no contact quad.
	return table->indices[TrackSky_CheckpointQuad(level, driver)];
}

// One allocation holds the global union, area masks, missing faces and view outputs.
enum
{
	TRACK_AREA_MASK = 1,
	TRACK_AREA_MISSING = TRACK_AREA_MASK + TRACK_SKY_AREAS,
	TRACK_AREA_OUTPUT = TRACK_AREA_MISSING + TRACK_SKY_AREAS
};

static inline void TrackSky_AddFace(int *faces, int words, unsigned area, u16 id)
{
	int word = id >> 5;
	if (word >= words) { return; }
	// The first mask is the Native union. Never admit collision-only faces.
	faces[(TRACK_AREA_MASK + area) * words + word] |= (u32)faces[word] & (0x80000000u >> (id & 31));
}

static inline void TrackSky_SplitFaces(const struct Level *level, const struct TrackSkyTable *table, int *faces, int words)
{
	const struct mesh_info *mesh = level->ptr_mesh_info;
	const struct QuadBlock *blocks = mesh->ptrQuadBlockArray;
	// Each source PVS was decoded into its own area. Recover the usual Native union.
	for (int i = 0; i < TRACK_SKY_AREAS * words; i++)
	{
		faces[i % words] |= faces[TRACK_AREA_MISSING * words + i];
	}
	for (int i = 0; i < mesh->numQuadBlock; i++)
	{
		TrackSky_AddFace(faces, words, table->indices[i], blocks[i].blockID);
	}
	// Both views of a transition need the road on either side of the join.
	const u16 *route = level->checkpointQuads;
	u16 from = route[level->cnt_restart_points - 1];
	for (int i = 0; i < level->cnt_restart_points; i++)
	{
		u16 to = route[i];
		if (table->indices[from] != table->indices[to])
		{
			TrackSky_AddFace(faces, words, table->indices[from], blocks[to].blockID);
			TrackSky_AddFace(faces, words, table->indices[to], blocks[from].blockID);
		}
		from = to;
	}
	// Some road sections are only referenced from the opposite side of a join.
	for (int i = 0; i < TRACK_SKY_AREAS * words; i++)
	{
		int *seen = &faces[TRACK_AREA_MISSING * words + i];
		*seen = faces[TRACK_AREA_MASK * words + i] & ~*seen;
	}
}

// Keep the passage walls and approach visible only where the local PVS
// requests them. Each viewport owns a separate output mask after the areas.
static inline const int *TrackSky_ViewFaces(int *faces, int words, unsigned area, int player, const int *local, bool extended)
{
	const int *active = faces + ((extended ? TRACK_AREA_MASK : TRACK_AREA_MISSING) + area) * words;
	int *out = faces + (TRACK_AREA_OUTPUT + player) * words;
	for (int i = 0; i < words; i++)
	{
		out[i] = active[i] | (local[i] & faces[i]);
	}
	return out;
}

static inline void TrackSky_Update(struct GameTracker *game, struct Level *level, const struct Driver *driver)
{
	const struct TrackSkyTable *table = TrackSky_Table(level);
	if (!table || game->numPlyrCurrGame != 1) { return; }
	const struct TrackSkyArea *area = &table->areas[TrackSky_Area(level, table, driver)];
	if (level->ptr_skybox == area->sky && level->clearColorRGBA == area->background &&
	    (level->configFlags & TRACK_SKY_GLOW) == area->flags &&
	    !memcmp(level->glowGradient, area->glow, sizeof(area->glow)) &&
	    !memcmp(level->clearColor, area->clear, sizeof(area->clear))) { return; }
	level->ptr_skybox = area->sky;
	level->configFlags = (level->configFlags & ~TRACK_SKY_GLOW) | area->flags;
	memcpy(level->glowGradient, area->glow, sizeof(area->glow));
	memcpy(level->clearColor, area->clear, sizeof(area->clear));
	level->clearColorRGBA = area->background;
	for (size_t i = 0; i < len(game->db); i++)
	{
		CTR_WriteU32LE(&game->db[i].drawEnv.isbg, (area->background << 8) | !(level->clearColor[0].enable && level->clearColor[1].enable));
	}
}
