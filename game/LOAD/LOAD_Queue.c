#include <common.h>
#include <platform/custom-tracks/native_track_file.h>
#include <platform/custom-tracks/native_track_library.h>
#include <platform/custom-tracks/native_track_validate.h>
#include <platform/custom-tracks/native_track_motion.h>
#include "../RenderLevel/TrackSky.h"
#include <stdio.h>

CTR_STATIC_ASSERT(NATIVE_TRACK_LEV_HEADER_MIN_BYTES == offsetof(struct Level, visMem) + sizeof(((struct Level *)0)->visMem));

static bool LOAD_TrackRange(const struct Level *level, size_t length, const void *ptr, size_t count, size_t stride)
{
	size_t offset = (uintptr_t)ptr - (uintptr_t)level;
	return !(offset & 3) && offset <= length && count <= (length - offset) / stride;
}

static bool LOAD_TrackSkyValid(const struct Level *level, size_t length)
{
	const struct SpawnType1 *spawn = level->ptrSpawnType1;
	if (spawn->count <= ST1_CREDITS || !LOAD_TrackRange(level, length, spawn, ST1_CREDITS + 2, sizeof(void *))) { return false; }
	const struct TrackSkyTable *table = (ST1_GETPOINTERS(spawn))[ST1_CREDITS];
	const u32 blocks = level->ptr_mesh_info->numQuadBlock;
	if (blocks > length || !LOAD_TrackRange(level, length - blocks, table, 1, sizeof(*table))) { return false; }
	u32 end = 0;
	for (int i = 0; i < TRACK_SKY_AREAS; i++)
	{
		const struct TrackSkyArea *area = &table->areas[i];
		if (area->end <= end || area->end > blocks || area->flags > TRACK_SKY_GLOW) { return false; }
		end = area->end;
		const struct Skybox *sky = area->sky;
		if (!sky) { continue; }
		if (!LOAD_TrackRange(level, length, sky, 1, sizeof(*sky)) ||
		    !LOAD_TrackRange(level, length, sky->ptrVertex, sky->numVertex, sizeof(struct ShortVertex))) { return false; }
		size_t bytes = sky->numVertex * sizeof(struct ShortVertex);
		for (int j = 0; j < NUM_SKYBOX_SEGMENTS; j++)
		{
			if (!sky->numFaces[j]) { continue; }
			if (!LOAD_TrackRange(level, length, sky->ptrFaces[j], sky->numFaces[j], sizeof(struct SkyboxFace))) { return false; }
			for (int k = 0; k < sky->numFaces[j]; k++)
			{
				const struct SkyboxFace *face = &sky->ptrFaces[j][k];
				if (face->A >= bytes || face->B >= bytes || face->C >= bytes || face->D ||
				    face->A % sizeof(struct ShortVertex) || face->B % sizeof(struct ShortVertex) || face->C % sizeof(struct ShortVertex)) { return false; }
			}
		}
	}
	if (end != blocks) { return false; }
	for (u32 i = 0; i < blocks; i++)
	{
		if (table->indices[i] >= TRACK_SKY_AREAS) { return false; }
	}
	return true;
}

/* Some courses reuse the fly-in slot for one visibility quad per checkpoint.
   The remaining camera samples are blank. Keep these sectors independent. */
static void LOAD_ResolveTrackCamera(struct Level *level, size_t length)
{
	level->configFlags &= ~TRACK_SKY_VALID;
	struct SpawnType1 *spawn = level->ptrSpawnType1;
	const size_t tableBytes = sizeof(*spawn) + (ST1_CAMERA_PATH + 1) * sizeof(void *);
	if (length < sizeof(*level) || (uintptr_t)spawn - (uintptr_t)level > length - tableBytes ||
	    spawn->count <= ST1_CAMERA_PATH) { return; }
	void **slots = ST1_GETPOINTERS(spawn);
	const u16 *indices = slots[ST1_CAMERA_PATH];
	enum { CAMERA_VALUES = (142 + 150) * 3 };
	int count = level->cnt_restart_points;
	if (!indices || count <= 0 || count >= CAMERA_VALUES ||
	    (uintptr_t)level->ptr_mesh_info - (uintptr_t)level > length - sizeof(struct mesh_info) ||
	    length < CAMERA_VALUES * sizeof(u16) || (uintptr_t)indices - (uintptr_t)level > length - CAMERA_VALUES * sizeof(u16)) { return; }
	for (int i = 0; i < CAMERA_VALUES; i++)
	{
		if (i < count ? indices[i] >= level->ptr_mesh_info->numQuadBlock : indices[i] != 0) { return; }
	}
	slots[ST1_CAMERA_PATH] = NULL;
	if (LOAD_TrackSkyValid(level, length))
	{
		level->checkpointQuads = indices;
		level->configFlags |= TRACK_SKY_VALID;
	}
}

static bool LOAD_TrackMotionsValid(const struct Level *level, size_t length)
{
	if (!level->numInstances ||
	    !LOAD_TrackRange(level, length, level->ptrInstDefs, level->numInstances, sizeof(struct InstDef)) ||
	    !LOAD_TrackRange(level, length, level->motions, level->numInstances, sizeof(*level->motions))) { return false; }
	for (u32 i = 0; i < level->numInstances; i++)
	{
		const struct NativeTrackMotion *motion = &level->motions[i];
		if (!motion->kind) { continue; }
		size_t stride = motion->kind == TRACK_MOTION_GUIDE ? sizeof(struct NativeTrackWaypoint) : sizeof(struct NativeTrackPose);
		if (!motion->count || motion->period < motion->count || motion->offset >= length ||
		    !LOAD_TrackRange(level, length, (const u8 *)level + motion->offset, motion->count, stride)) { return false; }
		if (motion->kind == TRACK_MOTION_GUIDE)
		{
			if (!motion->speed) { return false; }
		}
		else if (motion->kind != TRACK_MOTION_WORLD && motion->kind != TRACK_MOTION_DRIVER) { return false; }
	}
	return true;
}

static int LOAD_NativeTrackFile(struct LoadQueueSlot *slot)
{
	int vram = slot->type_UNUSED == LT_NATIVE_TRACK_VRM;
	enum NativeTrackFileRole role = vram ? NATIVE_TRACK_FILE_VRM : NATIVE_TRACK_FILE_LEV;
	struct NativeTrackFile *file = NativeTrackFile_Open(NativeTrackLibrary_Current(), slot->subfileIndex, role);
	if (file == NULL)
	{
		return 0;
	}

	size_t bytes = NativeTrackFile_SectorBytes(file);
	size_t size = NativeTrackFile_Size(file);
	if (bytes > (size_t)MEMPACK_GetFreeBytes())
	{
		NativeTrackFile_Close(file);
		return 0;
	}
	if (MEMPACK_PushState() >= MEMPACK_BOOKMARK_COUNT)
	{
		NativeTrackFile_Close(file);
		return 0;
	}
	void *buffer = MEMPACK_AllocMem((int)bytes, NULL);
	int ok = buffer != NULL && NativeTrackFile_Read(file, buffer, bytes);
	NativeTrackFile_Close(file);
	if (!ok)
	{
		MEMPACK_PopState();
		return 0;
	}

	if (!vram)
	{
		// Keep the LEV allocation while removing the temporary rollback bookmark.
		MEMPACK_PopState();
		buffer = MEMPACK_AllocMem((int)bytes, NULL);
		MEMPACK_ReallocMem((int)size);
	}
	slot->flags |= LT_MEMPACK;
	slot->ptrDestination = buffer;
	slot->size_UNUSED = (u32)size;
	if (vram)
	{
		LOAD_VramFileCallback(slot);
	}
	else
	{
		size_t length = *(u32 *)buffer;
		LOAD_DramFileCallback(slot);
		struct Level *level = slot->ptrDestination;
		LOAD_ResolveTrackCamera(level, length);
		if (level->motionTag == NATIVE_TRACK_MOTION_TAG && !LOAD_TrackMotionsValid(level, length)) { level->motionTag = 0; }
	}
	return 1;
}

void LOAD_AppendQueue(struct BigHeader *bigfile, int type, int fileIndex, void *destinationPtr, void (*callback)(struct LoadQueueSlot *))
{
	if (sdata->queueLength >= LOAD_QUEUE_SLOT_COUNT)
	{
		return;
	}

	struct LoadQueueSlot *lqs = &sdata->queueSlots[(s32)sdata->queueLength];
	lqs->ptrBigfileCdPos_UNUSED = bigfile;
	lqs->flags = 0;
	lqs->type_UNUSED = type;
	lqs->subfileIndex = fileIndex;
	lqs->ptrDestination = destinationPtr;
	lqs->size_UNUSED = 0;
	lqs->callbackFuncPtr = callback;

	sdata->queueLength++;
}

void LOAD_CDRequestCallback(struct LoadQueueSlot *lqs)
{
	if (lqs->callbackFuncPtr != NULL)
	{
		lqs->callbackFuncPtr(lqs);
	}

	sdata->queueReady = 1;
}

// The upload is complete: run the slot's callback and release the queue.
static void LOAD_FinishVramUpload(void)
{
	struct LoadQueueSlot *curr = &data.currSlot;

	if (curr->callbackFuncPtr != NULL)
	{
		curr->callbackFuncPtr(curr);
	}

	sdata->frameFinishedVRAM = 0;

	// Mempack allocations are marked with a host-only flag
	// where the retail path uses LT_SETADDR for the same ownership.
	if ((curr->flags & (LT_SETADDR | LT_MEMPACK)) != 0)
	{
		MEMPACK_PopState();
	}

	sdata->queueReady = 1;
}

// Native uploads are done when LoadImage returns; the delay only paces them.
void LOAD_FinishVramUploadNow(void)
{
	if (sdata->frameFinishedVRAM != 0)
	{
		LOAD_FinishVramUpload();
	}
}

void LOAD_NextQueuedFile()
{
	struct LoadQueueSlot *curr = &data.currSlot;

	if ((sdata->queueReady != 0) && (sdata->XA_State == 0) && (sdata->queueLength != 0))
	{
		sdata->queueReady = 0;

		if (sdata->queueRetry != 0)
		{
			sdata->queueRetry = 0;
		}
		else
		{
			*curr = sdata->queueSlots[0];

			for (int i = LOAD_QUEUE_FIRST_PENDING_SLOT; i < sdata->queueLength; i++)
			{
				sdata->queueSlots[i - 1] = sdata->queueSlots[i];
			}
		}

		switch (curr->type_UNUSED)
		{
		case LT_RAW:
			curr->ptrDestination = LOAD_ReadFile_ex(curr->ptrBigfileCdPos_UNUSED, LT_SETADDR, curr->subfileIndex, curr->ptrDestination, &curr->size_UNUSED,
			                                        LOAD_CDRequestCallback);
			break;

		case LT_DRAM:
			curr->ptrDestination =
			    LOAD_DramFile(curr->ptrBigfileCdPos_UNUSED, curr->subfileIndex, curr->ptrDestination, &curr->size_UNUSED, (int)(s32)curr->callbackFuncPtr);
			break;

		case LT_VRAM:
			curr->ptrDestination =
			    LOAD_VramFile(curr->ptrBigfileCdPos_UNUSED, curr->subfileIndex, curr->ptrDestination, &curr->size_UNUSED, (int)(s32)curr->callbackFuncPtr);
			break;

		case LT_NATIVE_TRACK_LEV:
		case LT_NATIVE_TRACK_VRM:
			if (!LOAD_NativeTrackFile(curr))
			{
				fprintf(stderr, "Could not load custom track %d (%s)\n", curr->subfileIndex,
				        curr->type_UNUSED == LT_NATIVE_TRACK_VRM ? "VRM" : "LEV");
				// Discard pending level files and return through the normal menu load.
				sdata->queueLength = 1;
				sdata->queueReady = 1;
				sdata->load_inProgress = 0;
				sdata->mainMenuState = MAIN_MENU_TRACK_SELECT;
				sdata->Loading.OnBegin.AddBitsConfig0 |= MAIN_MENU;
				MainRaceTrack_RequestLoad(MAIN_MENU_LEVEL);
			}
			break;
		}

		sdata->queueLength--;
	}

	if (sdata->frameFinishedVRAM != 0 &&
	    (u32)(sdata->gGT->frameTimer_VsyncCallback - sdata->frameFinishedVRAM) >= LOAD_QUEUE_VRAM_CALLBACK_DELAY_FRAMES)
	{
		LOAD_FinishVramUpload();
	}
}
