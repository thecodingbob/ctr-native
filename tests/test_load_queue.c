#include <shared/ctr_test.h>
#include <common.h>
#include <race_field.h>
#include <game/LOAD/LOAD_BotModels.c>
#include <game/LOAD/LOAD_Queue.c>

struct sData sdata_static;
struct Data data;

static struct LoadBotModelSlot s_botModelArena[RACE_FIELD_CONFIG_MAX_RACERS];
static s32 s_botAllocationSize;

// The queue test exercises dispatch order, not disc, track or arena I/O.
const struct NativeTrackRegistry *NativeTrackLibrary_Current(void) { return NULL; }
struct NativeTrackFile *NativeTrackFile_Open(const struct NativeTrackRegistry *registry, int levelID, enum NativeTrackFileRole role)
{
	(void)registry; (void)levelID; (void)role; return NULL;
}
size_t NativeTrackFile_Size(const struct NativeTrackFile *file) { (void)file; return 0; }
size_t NativeTrackFile_SectorBytes(const struct NativeTrackFile *file) { (void)file; return 0; }
int NativeTrackFile_Read(struct NativeTrackFile *file, void *destination, size_t capacity)
{
	(void)file; (void)destination; (void)capacity; return 0;
}
void NativeTrackFile_Close(struct NativeTrackFile *file) { (void)file; }
s32 MEMPACK_GetFreeBytes(void) { return 0; }
s32 MEMPACK_PushState(void) { return 0; }
static int s_mempackPops;
void MEMPACK_PopState(void) { s_mempackPops++; }
void *MEMPACK_AllocMem(s32 size, const char *name)
{
	(void)name;
	s_botAllocationSize = size;
	if (size <= 0 || (size_t)size > sizeof(s_botModelArena))
	{
		CtrTest_Bail("bot model request must fit the test arena");
	}
	return s_botModelArena;
}
void *MEMPACK_ReallocMem(s32 size) { (void)size; return NULL; }
void LOAD_DramFileCallback(struct LoadQueueSlot *slot) { (void)slot; }
void LOAD_VramFileCallback(struct LoadQueueSlot *slot) { (void)slot; }
void MainRaceTrack_RequestLoad(s16 levelID) { (void)levelID; }
void *LOAD_ReadFile_ex(struct BigHeader *bigfile, u32 type, int index, void *destination, u32 *size,
                       void (*callback)(struct LoadQueueSlot *))
{
	(void)bigfile; (void)type; (void)index; (void)size; (void)callback; return destination;
}
void *LOAD_DramFile(void *bigfile, int index, void *destination, u32 *size, int callback)
{
	(void)bigfile; (void)index; (void)size; (void)callback; return destination;
}
void *LOAD_VramFile(void *bigfile, int index, void *destination, u32 *size, int callback)
{
	(void)bigfile; (void)index; (void)size; (void)callback; return destination;
}

static void QueueCallback(struct LoadQueueSlot *slot)
{
	(void)slot;
}

static void TestStandaloneBotModels(void)
{
	CTR_TEST_SECTION("standalone bots allocate only queued destinations and leave room for the shared pack");
	s16 ids[RACE_FIELD_CONFIG_MAX_RACERS - 1];
	for (int i = 0; i < (int)len(ids); i++)
	{
		ids[i] = i + 1;
	}
	sdata->queueLength = 0;
	LOAD_QueueExtraCharacterModels(NULL, ids, 0, BI_RACERMODELHI);
	CTR_TEST_CHECK(s_botAllocationSize == 0 && sdata->standaloneBotModels == NULL, "empty batches do not allocate");

	const int prefix = LOAD_QUEUE_EXISTING_BATCH_BUDGET + 1;
	for (int i = 0; i < prefix; i++)
	{
		LOAD_AppendQueue(NULL, LT_GETADDR, i, NULL, QueueCallback);
	}
	CTR_TEST_CHECK_EQ(LOAD_QueueExtraCharacterModels(NULL, ids, len(ids), BI_RACERMODELHI), len(ids),
	                  "the caller can admit all requested bots when the batch fits");
	CTR_TEST_CHECK_EQ(s_botAllocationSize, sizeof(*s_botModelArena) * len(ids), "metadata allocation tracks the number of requested files");
	CTR_TEST_CHECK_EQ(sdata->standaloneBotModelCount, len(ids), "every bot fits after pending requests and one human model");
	for (int i = 0; i < (int)len(ids); i++)
	{
		const struct LoadQueueSlot *request = &sdata->queueSlots[prefix + i];
		CTR_TEST_CHECK(request->subfileIndex == (u32)(BI_RACERMODELHI + ids[i]) &&
		                   request->ptrDestination == &s_botModelArena[i].asset.fileBase &&
		                   request->callbackFuncPtr == LOAD_QUEUE_CALLBACK_SET_POINTER,
		               "each bot request writes to its own MEMPACK slot");
	}
	LOAD_AppendQueue(NULL, LT_GETADDR, BI_1PARCADEPACK, NULL, QueueCallback);
	CTR_TEST_CHECK_EQ(sdata->queueSlots[LOAD_QUEUE_SLOT_COUNT - 1].subfileIndex, BI_1PARCADEPACK, "the shared pack is queued last");

	char modelName[] = "last bot";
	GAME_CHARACTER_METADATA[ids[len(ids) - 1]].name_Debug = modelName;
	for (int i = 0; i < (int)len(ids) - 1; i++)
	{
		GAME_CHARACTER_METADATA[ids[i]].name_Debug = "other bot";
	}
	_Alignas(struct Model) u8 file[LOAD_MODEL_FILE_HEADER_BYTES + sizeof(struct Model)];
	void **lastDestination = sdata->queueSlots[prefix + len(ids) - 1].ptrDestination;
	*lastDestination = file;
	LOAD_FinalizeExtraCharacterModels();
	CTR_TEST_CHECK((void *)LOAD_GetExtraCharacterModelByName(modelName) == file + LOAD_MODEL_FILE_HEADER_BYTES,
	               "model lookup finds a finalized slot beyond the old eight-slot limit");
	CTR_TEST_CHECK(LOAD_GetExtraCharacterModelByName("other bot") == NULL, "an unloaded slot remains empty");
	LOAD_ResetExtraCharacterModels();
	CTR_TEST_CHECK(sdata->standaloneBotModels == NULL && sdata->standaloneBotModelCount == 0 &&
	                   LOAD_GetExtraCharacterModelByName(modelName) == NULL,
	               "the next level cannot see the old allocation");

	sdata->queueLength = LOAD_QUEUE_SLOT_COUNT - 2;
	CTR_TEST_CHECK_EQ(LOAD_QueueExtraCharacterModels(NULL, ids, len(ids), BI_RACERMODELHI), 1,
	                  "the caller is told how many requests survived queue pressure");
	CTR_TEST_CHECK_EQ(s_botAllocationSize, sizeof(*s_botModelArena), "a crowded queue allocates only the slot it can use");
	CTR_TEST_CHECK_EQ(sdata->queueLength, LOAD_QUEUE_SLOT_COUNT - 1, "the pack retains its place even when bot requests have to be capped");
}

static void TestImmediateVramFinish(void)
{
	CTR_TEST_SECTION("a finished upload can release the queue without waiting for vblanks");
	sdata->queueReady = 0;
	sdata->frameFinishedVRAM = 0;
	s_mempackPops = 0;
	LOAD_FinishVramUploadNow();
	CTR_TEST_CHECK(sdata->queueReady == 0 && s_mempackPops == 0, "nothing is released without a pending upload");

	data.currSlot = (struct LoadQueueSlot){.flags = LT_MEMPACK};
	sdata->frameFinishedVRAM = 1;
	LOAD_FinishVramUploadNow();
	CTR_TEST_CHECK(sdata->queueReady == 1 && sdata->frameFinishedVRAM == 0, "the pending upload releases the queue");
	CTR_TEST_CHECK_EQ(s_mempackPops, 1, "its temporary buffer is freed once");
}

static void TestTrackCamera(void)
{
	CTR_TEST_SECTION("checkpoint visibility in the fly-in slot");
	struct
	{
		struct Level level;
		struct mesh_info mesh;
		struct SpawnType1 spawn;
		void *slots[ST1_CREDITS + 1];
		u16 values[(142 + 150) * 3];
		struct QuadBlock blocks[10];
		struct Skybox sky;
		struct ShortVertex vertex;
		struct TrackSkyArea areas[TRACK_SKY_AREAS];
		u8 indices[10];
	} file = {0};
	file.level.ptr_mesh_info = &file.mesh;
	file.mesh.numQuadBlock = 10;
	file.level.cnt_restart_points = 2;
	file.level.ptrSpawnType1 = &file.spawn;
	file.spawn.count = ST1_CAMERA_PATH + 1;
	file.slots[ST1_CAMERA_PATH] = file.values;
	file.values[0] = 3;
	file.values[1] = 7;
	file.values[500] = 1;
	LOAD_ResolveTrackCamera(&file.level, sizeof(file));
	CTR_TEST_CHECK(file.slots[ST1_CAMERA_PATH] == file.values, "a populated camera path is retained");
	file.values[500] = 0;
	LOAD_ResolveTrackCamera(&file.level, sizeof(file));
	CTR_TEST_CHECK(!file.slots[ST1_CAMERA_PATH], "a quad index table skips the fly-in");
	CTR_TEST_CHECK(!(file.level.configFlags & TRACK_SKY_VALID), "a checkpoint list alone does not enable sky changes");
	file.spawn.count = ST1_CREDITS + 1;
	file.mesh.ptrQuadBlockArray = file.blocks;
	file.slots[ST1_CREDITS] = file.areas;
	file.sky.ptrVertex = &file.vertex;
	file.sky.numVertex = 1;
	for (int i = 0; i < TRACK_SKY_AREAS; i++)
	{
		file.areas[i].end = (i + 1) * 10 / TRACK_SKY_AREAS;
	}
	file.areas[1].sky = &file.sky;
	file.areas[1].flags = TRACK_SKY_GLOW;
	file.indices[0] = TRACK_SKY_AREAS;
	CTR_TEST_CHECK(!LOAD_TrackSkyValid(&file.level, sizeof(file)), "invalid area indices reject the sky table");
	file.indices[0] = 1;
	file.slots[ST1_CAMERA_PATH] = file.values;
	LOAD_ResolveTrackCamera(&file.level, sizeof(file));
	static struct GameTracker game;
	game.numPlyrCurrGame = 1;
	struct Driver driver = {0};
	driver.underDriver = file.blocks;
	TrackSky_Update(&game, &file.level, &driver);
	CTR_TEST_CHECK(file.level.ptr_skybox == &file.sky && (file.level.configFlags & TRACK_SKY_GLOW),
	               "a transition quad selects its explicit sky and glow");
	driver.underDriver = file.blocks + 1;
	TrackSky_Update(&game, &file.level, &driver);
	CTR_TEST_CHECK(!file.level.ptr_skybox && !(file.level.configFlags & TRACK_SKY_GLOW),
	               "leaving the area restores the local background");

	CTR_TEST_SECTION("Native visibility follows the area table for each driver");
	const struct TrackSkyTable *table = TrackSky_Table(&file.level);
	if (!table) { CtrTest_Bail("missing validated area table"); }
	for (int i = 0; i < 10; i++) { file.blocks[i].blockID = 31 - i; }
	file.indices[3] = 1;
	file.indices[6] = 1;
	file.indices[8] = 2;
	file.indices[9] = 3;
	int masks[TRACK_AREA_OUTPUT + 2] = {0};
	masks[TRACK_AREA_MISSING] = 0x36;
	masks[TRACK_AREA_MISSING + 1] = 0x89;
	masks[TRACK_AREA_MISSING + 2] = 0x100;
	masks[TRACK_AREA_MISSING + 3] = 0x200;
	TrackSky_SplitFaces(&file.level, table, masks, 1);
	CTR_TEST_CHECK(masks[1] == 0xbe && masks[2] == 0x89,
	               "the two areas share only their crossing quads and omit invisible faces");
	CTR_TEST_CHECK(masks[3] == 0x100 && masks[4] == 0x200, "other areas retain their own visible geometry");
	int passage = 0x141, empty = 0;
	const int *left = TrackSky_ViewFaces(masks, 1, 0, 0, &passage, true);
	const int *right = TrackSky_ViewFaces(masks, 1, 2, 1, &empty, true);
	CTR_TEST_CHECK(*left == 0x1bf && *right == 0x100, "local passage faces stay visible only in the requesting view");
	left = TrackSky_ViewFaces(masks, 1, 0, 0, &passage, false);
	CTR_TEST_CHECK(*left == 0x189, "standard distance only adds faces missing from every local area list");
	struct Driver second = {0};
	second.underDriver = file.blocks + 8;
	CTR_TEST_CHECK(TrackSky_Area(&file.level, table, &driver) == 0 && TrackSky_Area(&file.level, table, &second) == 2,
	               "two views can select different areas at the same time");
	driver.underDriver = NULL;
	driver.checkpoint.currentIndex = 0;
	CTR_TEST_CHECK(TrackSky_Area(&file.level, table, &driver) == 1, "an airborne driver uses the checkpoint area");
	driver.checkpoint.currentIndex = 1;
	CTR_TEST_CHECK(TrackSky_Area(&file.level, table, &driver) == 0, "the next checkpoint can cross an area boundary");
	struct CameraDC camera = {0};
	struct Instance *objects[2] = {0};
	struct PVS start = {.visInstSrc = objects};
	file.blocks[7].pvs = &start;
	TrackSky_InitObjects(&file.level, &driver, &camera);
	CTR_TEST_CHECK(camera.visInstSrc == objects, "the grid uses checkpoint objects before the first contact");
	camera.visInstSrc = objects + 1;
	TrackSky_InitObjects(&file.level, &driver, &camera);
	CTR_TEST_CHECK(camera.visInstSrc == objects + 1, "the checkpoint never replaces an established object list");
}

static void TestMotionBounds(void)
{
	struct MotionFixture
	{
		struct Level level;
		struct InstDef definition;
		struct NativeTrackMotion channel;
		struct NativeTrackPose sample;
	} fixture = {0};
	fixture.level.numInstances = 1;
	fixture.level.ptrInstDefs = &fixture.definition;
	fixture.level.motions = &fixture.channel;
	CTR_TEST_CHECK(LOAD_TrackMotionsValid(&fixture.level, sizeof(fixture)), "static pickups have no playback channel");
	fixture.channel = (struct NativeTrackMotion){.kind = TRACK_MOTION_WORLD, .offset = offsetof(struct MotionFixture, sample),
	                                             .count = 1, .period = 1};
	CTR_TEST_CHECK(LOAD_TrackMotionsValid(&fixture.level, sizeof(fixture)), "motion records fit the resident payload");
	fixture.channel.period = 0;
	CTR_TEST_CHECK(!LOAD_TrackMotionsValid(&fixture.level, sizeof(fixture)), "a zero period cannot reach playback");
	fixture.channel.period = 1;
	fixture.channel.offset = sizeof(fixture) - 4;
	CTR_TEST_CHECK(!LOAD_TrackMotionsValid(&fixture.level, sizeof(fixture)), "truncated poses are rejected");
}

int main(void)
{
	TestMotionBounds();
	int destinations[LOAD_QUEUE_SLOT_COUNT];

	CTR_TEST_SECTION("extended queue preserves order and request fields");
	CTR_TEST_CHECK((int)LOAD_QUEUE_RACER_MODEL_BUDGET >= (int)RACE_FIELD_CONFIG_MAX_RACERS,
	               "the model budget covers every configured racer");
	CTR_TEST_CHECK(LOAD_QUEUE_SLOT_COUNT >= RACE_FIELD_CONFIG_MAX_RACERS + LOAD_QUEUE_RACER_PACK_BUDGET + LOAD_QUEUE_EXISTING_BATCH_BUDGET,
	               "the queue fits sixteen models, their pack and a pending podium-sized batch");
	for (int i = 0; i < LOAD_QUEUE_SLOT_COUNT; i++)
	{
		LOAD_AppendQueue(NULL, LT_GETADDR, i, &destinations[i], QueueCallback);
	}
	CTR_TEST_CHECK_EQ(sdata->queueLength, LOAD_QUEUE_SLOT_COUNT, "all queue slots accept requests");
	for (int i = 0; i < LOAD_QUEUE_SLOT_COUNT; i++)
	{
		struct LoadQueueSlot *slot = &sdata->queueSlots[i];
		CTR_TEST_CHECK_EQ(slot->subfileIndex, (u32)i, "each request stays in insertion order");
		CTR_TEST_CHECK(slot->ptrDestination == &destinations[i] && slot->callbackFuncPtr == QueueCallback,
		               "each request retains its destination and callback");
	}
	LOAD_AppendQueue(NULL, LT_GETADDR, 999, NULL, NULL);
	CTR_TEST_CHECK_EQ(sdata->queueLength, LOAD_QUEUE_SLOT_COUNT, "a full queue does not overflow");
	CTR_TEST_CHECK_EQ(sdata->queueSlots[LOAD_QUEUE_SLOT_COUNT - 1].subfileIndex, LOAD_QUEUE_SLOT_COUNT - 1,
	                  "a rejected request does not overwrite the last slot");

	CTR_TEST_SECTION("pending requests shift across the retail boundary");
	for (int removed = 0; removed < LOAD_QUEUE_SLOT_COUNT; removed++)
	{
		CTR_TEST_CHECK_EQ(sdata->queueSlots[0].subfileIndex, (u32)removed, "the next request is the oldest pending request");
		sdata->queueReady = 1;
		LOAD_NextQueuedFile();
		CTR_TEST_CHECK_EQ(data.currSlot.subfileIndex, (u32)removed, "dispatch selects the oldest request");
	}
	CTR_TEST_CHECK_EQ(sdata->queueLength, 0, "all requests can be removed");
	LOAD_AppendQueue(NULL, LT_GETADDR, 123, NULL, QueueCallback);
	CTR_TEST_CHECK_EQ(sdata->queueSlots[0].subfileIndex, 123, "a drained queue can be reused");
	TestStandaloneBotModels();
	TestImmediateVramFinish();
	TestTrackCamera();
	return CtrTest_Summary();
}
