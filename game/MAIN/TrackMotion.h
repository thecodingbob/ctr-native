#ifndef CTR_TRACK_MOTION_H
#define CTR_TRACK_MOTION_H

#include <math.h>
#include <platform/custom-tracks/native_track_motion.h>

static void TrackMotion_Follow(struct Instance *inst, const struct NativeTrackPose *pose, const struct Driver *driver)
{
	int yaw = driver->angle;
	if (!(inst->flags & HIDE_MODEL) && driver->kartState != KS_ENGINE_REVVING && driver->kartState != KS_MASK_GRABBED)
	{
		int previous = inst->instDef->rot.y;
		int delta = ANG_MODULO_TWO_PI(yaw - previous + ANG_PI) - ANG_PI;
		yaw = ANG_MODULO_TWO_PI(previous + delta / 8);
	}
	inst->instDef->rot.y = yaw;
	int sine = MATH_Sin(yaw - ANG_HALF_PI), cosine = MATH_Cos(yaw - ANG_HALF_PI);
	for (int j = 0; j < 3; j++)
	{
		int x = pose->rotation[0][j], z = pose->rotation[2][j];
		inst->matrix.m[0][j] = (x * cosine + z * sine) >> FRACTIONAL_BITS;
		inst->matrix.m[1][j] = pose->rotation[1][j];
		inst->matrix.m[2][j] = (z * cosine - x * sine) >> FRACTIONAL_BITS;
	}
	int x = pose->position[0], z = pose->position[2];
	const MATRIX *kart = &driver->instSelf->matrix;
	inst->matrix.t[0] = kart->t[0] + ((x * cosine + z * sine) >> FRACTIONAL_BITS);
	inst->matrix.t[1] = kart->t[1] + pose->position[1];
	inst->matrix.t[2] = kart->t[2] + ((z * cosine - x * sine) >> FRACTIONAL_BITS);
}

/* Follow the next waypoint over the active part of the route. The model
 * faces the kart, with a fixed local yaw supplied by the imported pose. */
static bool TrackMotion_Guide(struct Instance *inst, const struct NativeTrackMotion *motion,
    const struct NativeTrackWaypoint *points, const struct Driver *driver)
{
	const MATRIX *kart = &driver->instSelf->matrix;
	int nearest = 0;
	double best = INFINITY;
	for (int i = 0; i < motion->count; i++)
	{
		double distance = 0;
		for (int j = 0; j < 3; j++)
		{
			double delta = (double)points[i].position[j] - kart->t[j];
			distance += delta * delta;
		}
		if (distance < best) { best = distance; nearest = i; }
	}
	int scale = points[nearest].scale;
	if (scale <= 0) { return false; }
	int next = nearest + 1;
	const struct NativeTrackWaypoint *target = &points[next < motion->count && points[next].scale > 0 ? next : nearest];
	double delta[3], distance = 0;
	for (int j = 0; j < 3; j++)
	{
		delta[j] = target->position[j] + (j == 1 ? motion->height : 0) - (double)inst->matrix.t[j];
		distance += delta[j] * delta[j];
	}
	double step = 1;
	if (!(inst->flags & HIDE_MODEL) && distance > (double)motion->speed * motion->speed)
	{
		step = motion->speed / sqrt(distance);
	}
	for (int j = 0; j < 3; j++) { inst->matrix.t[j] += (int)(delta[j] * step); }
	/* Build a look-at basis, then apply the model's local yaw. */
	double x = (double)kart->t[0] - inst->matrix.t[0];
	double y = (double)kart->t[1] + motion->focus - inst->matrix.t[1];
	double z = (double)kart->t[2] - inst->matrix.t[2];
	double horizontal = sqrt(x * x + z * z);
	if (horizontal < 1) { return false; }
	double length = sqrt(horizontal * horizontal + y * y);
	double forward[3] = {x / length, y / length, z / length};
	double right[3] = {z / horizontal, 0, -x / horizontal};
	double up[3] = {forward[1] * right[2], horizontal / length, -forward[1] * right[0]};
	for (int j = 0; j < 3; j++)
	{
		inst->matrix.m[j][0] = (s16)(right[j] * motion->cosine - forward[j] * motion->sine);
		inst->matrix.m[j][1] = (s16)(up[j] * FP_ONE);
		inst->matrix.m[j][2] = (s16)(right[j] * motion->sine + forward[j] * motion->cosine);
	}
	inst->scale.x = inst->scale.y = inst->scale.z = scale;
	return true;
}

static void TrackMotion_Tick(struct GameTracker *game)
{
	struct Level *level = game->level1;
	if (game->levelID < NATIVE_TRACK_CUSTOM_ID_BASE || !level || level->motionTag != NATIVE_TRACK_MOTION_TAG) { return; }
	const struct Driver *driver = game->drivers[0];
	for (u32 i = 0; i < level->numInstances; i++)
	{
		struct Instance *inst = level->ptrInstDefs[i].ptrInstance;
		if (!inst) { continue; }
		const struct NativeTrackMotion *motion = &level->motions[i];
		if (!motion->kind) { continue; }
		const void *samples = (const u8 *)level + motion->offset;
		const struct NativeTrackPose *poses = samples;
		u32 tick = level->motionTick % motion->period;
		bool visible = true;
		if (motion->kind == TRACK_MOTION_GUIDE)
		{
			visible = driver && driver->instSelf && TrackMotion_Guide(inst, motion, samples, driver);
		}
		else if (tick >= motion->count || poses[tick].frame < 0) { visible = false; }
		else if (motion->kind == TRACK_MOTION_DRIVER)
		{
			visible = driver && driver->instSelf;
			if (visible) { TrackMotion_Follow(inst, &poses[tick], driver); }
		}
		else
		{
			const struct NativeTrackPose *pose = &poses[tick];
			for (int j = 0; j < 3; j++) { inst->matrix.t[j] = pose->position[j]; }
			memcpy(inst->matrix.m, pose->rotation, sizeof(pose->rotation));
			inst->animFrame = pose->frame;
		}
		if (visible) { inst->flags &= ~HIDE_MODEL; }
		else { inst->flags |= HIDE_MODEL; }
	}
	level->motionTick++;
}

#endif
