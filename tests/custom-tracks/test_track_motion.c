#include <shared/ctr_test.h>
#include <common.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <game/MAIN/TrackMotion.h>

struct Data data;
#include <game/MATH/MATH_0_Sin.c>
#include <game/MATH/MATH_1_Cos.c>

int main(void)
{
	static struct GameTracker game;
	static struct Driver driver;
	static struct Instance instances[3], kart;
	static struct InstDef definitions[3];
	static struct Fixture
	{
		struct Level level;
		struct NativeTrackPose poses[2];
		struct NativeTrackWaypoint points[3];
	} fixture;
	struct NativeTrackMotion channels[] = {
		{.kind = TRACK_MOTION_WORLD, .offset = offsetof(struct Fixture, poses), .count = 2, .period = 3},
		{.kind = TRACK_MOTION_DRIVER, .offset = offsetof(struct Fixture, poses), .count = 1, .period = 1},
		{.kind = TRACK_MOTION_GUIDE, .offset = offsetof(struct Fixture, points), .count = 3, .period = 3,
		 .speed = 10, .height = 50, .cosine = FP_ONE}
	};
	game.level1 = &fixture.level;
	fixture.level.motionTag = NATIVE_TRACK_MOTION_TAG;
	fixture.level.motions = channels;
	fixture.level.ptrInstDefs = definitions;
	fixture.level.numInstances = len(channels);
	for (int i = 0; i < (int)len(channels); i++)
	{
		definitions[i].ptrInstance = &instances[i];
		instances[i].instDef = &definitions[i];
		instances[i].flags = HIDE_MODEL;
	}
	fixture.poses[0].position[0] = 100;
	fixture.poses[0].rotation[0][0] = FP_ONE;
	fixture.poses[0].frame = 7;
	fixture.poses[1].frame = -1;
	TrackMotion_Tick(&game);
	CTR_TEST_CHECK(!fixture.level.motionTick, "retail levels ignore extension fields");
	game.levelID = NATIVE_TRACK_CUSTOM_ID_BASE;
	TrackMotion_Tick(&game);
	CTR_TEST_CHECK(instances[0].animFrame == 7 && instances[0].matrix.t[0] == 100 &&
	               instances[0].matrix.m[0][0] == FP_ONE && !(instances[0].flags & HIDE_MODEL), "world pose and clip frame");
	CTR_TEST_CHECK((instances[1].flags & instances[2].flags & HIDE_MODEL), "relative tracks wait for a driver");
	game.drivers[0] = &driver;
	driver.instSelf = &kart;
	driver.angle = ANG_HALF_PI;
	CTR_WriteU32LE(data.trigApprox, FP_ONE << 16);
	kart.matrix.t[0] = 200;
	fixture.points[1].position[0] = 200;
	fixture.points[2].position[0] = 400;
	fixture.points[1].scale = fixture.points[2].scale = FP_ONE;
	TrackMotion_Tick(&game);
	CTR_TEST_CHECK(instances[0].flags & HIDE_MODEL, "negative frame hides the actor");
	CTR_TEST_CHECK(instances[1].matrix.t[0] == 300, "relative pose follows the kart");
	CTR_TEST_CHECK(instances[2].matrix.t[0] == 400 && instances[2].matrix.t[1] == 50 &&
	               !(instances[2].flags & HIDE_MODEL), "guide targets the next waypoint");
	kart.matrix.t[0] = 0;
	TrackMotion_Tick(&game);
	CTR_TEST_CHECK(instances[0].flags & instances[2].flags & HIDE_MODEL, "rest interval and inactive route");
	TrackMotion_Tick(&game);
	CTR_TEST_CHECK(!(instances[0].flags & HIDE_MODEL), "loop resumes on the first frame");
	return CtrTest_Summary();
}
