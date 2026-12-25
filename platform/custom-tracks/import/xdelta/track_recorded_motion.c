/* Recorded motion blocks in an appended LEV. Convert once to ordinary
 * InstDefs and simulation poses. Never execute embedded overlay code. */
#include <platform/custom-tracks/native_track_motion.h>

enum
{
	RM_HEADER = 0x150, RM_DATA = 0x158, RM_SAMPLE = 14, RM_MATRIX = 24, RM_PAIR = 52,
	RM_PVS = 0x44, RM_MODEL_COUNT = 20, RM_MODELS = 24, RM_LIST = 36,
	RM_ROUTE_POINT = 12, RM_ONE = 4096
};

struct RecordedActor
{
	uint32_t model;
	struct NativeTrackMotion motion;
};

static uint32_t RecordedMotion_Model(const unsigned char *base, size_t size, const char *name, unsigned *ticks)
{
	uint32_t count = NativeBytes_ReadLE32(base + RM_MODEL_COUNT), list = NativeBytes_ReadLE32(base + RM_MODELS);
	if (count > PROP_MAX_MODELS || !NativeTrackValidate_Range(size, list, count, 4)) { return 0; }
	for (uint32_t i = 0; i < count; i++)
	{
		uint32_t model = NativeBytes_ReadLE32(base + list + i * 4);
		if (!NativeTrackValidate_Range(size, model, 1, 24) || strncmp((const char *)base + model, name, 16)) { continue; }
		uint32_t header = NativeBytes_ReadLE32(base + model + 20);
		if (NativeBytes_ReadLE16(base + model + 18) != 1 || !NativeTrackValidate_Range(size, header, 1, 64)) { return 0; }
		if (ticks)
		{
			uint32_t clips = NativeBytes_ReadLE32(base + header + 56);
			if (!NativeBytes_ReadLE32(base + header + 52) || !NativeTrackValidate_Range(size, clips, 1, 4)) { return 0; }
			uint32_t clip = NativeBytes_ReadLE32(base + clips);
			if (!NativeTrackValidate_Range(size, clip, 1, PROP_ANIM_HEADER)) { return 0; }
			*ticks = NativeBytes_ReadLE16(base + clip + 16) & PROP_TICK_MASK;
		}
		return model;
	}
	return 0;
}

/* Source quaternions are w,x,y,z in Q12, sampled every second tick.
 * Normalize the interpolated quaternion before constructing the basis. */
static bool RecordedMotion_Quaternion(struct NativeTrackPose *pose, const unsigned char *a, const unsigned char *b)
{
	int v[7];
	for (int i = 0; i < 7; i++)
	{
		v[i] = ((int16_t)NativeBytes_ReadLE16(a + i * 2) + (int16_t)NativeBytes_ReadLE16(b + i * 2)) / 2;
	}
	for (int i = 0; i < 3; i++) { pose->position[i] = (int16_t)v[i]; }
	double w = v[3], x = v[4], y = v[5], z = v[6];
	double norm = w*w + x*x + y*y + z*z;
	if (norm < 1) { return false; }
	double k = 2 * RM_ONE / norm;
	double matrix[3][3] = {
		{RM_ONE - k*(y*y + z*z), k*(x*y - w*z), k*(x*z + w*y)},
		{k*(x*y + w*z), RM_ONE - k*(x*x + z*z), k*(y*z - w*x)},
		{k*(x*z - w*y), k*(y*z + w*x), RM_ONE - k*(x*x + y*y)}
	};
	for (int i = 0; i < 3; i++)
	{
		for (int j = 0; j < 3; j++) { pose->rotation[i][j] = (int16_t)matrix[i][j]; }
	}
	return true;
}

/* The guide uses the overlay's 206 ordered waypoints. Each point has a
 * padded position and a cumulative distance. Reject ambiguous tables. */
enum { RM_ROUTE_COUNT = 206, RM_ROUTE_FIRST = 54, RM_ROUTE_LAST = 108 };
static const unsigned char *RecordedMotion_Route(const unsigned char *base, size_t size)
{
	const unsigned char *found = NULL;
	for (size_t at = 0; at + RM_ROUTE_COUNT * RM_ROUTE_POINT <= size; at += 4)
	{
		const unsigned char *p = base + at;
		if (NativeBytes_ReadLE32(p + 8) || NativeBytes_ReadLE16(p + 6) || !NativeBytes_ReadLE32(p + 20)) { continue; }
		unsigned i = 1;
		for (; i < RM_ROUTE_COUNT; i++)
		{
			const unsigned char *point = p + i * RM_ROUTE_POINT;
			uint32_t step = NativeBytes_ReadLE32(point + 8) - NativeBytes_ReadLE32(point - 4);
			if (!step || step > RM_ONE || NativeBytes_ReadLE16(point + 6)) { break; }
		}
		if (i != RM_ROUTE_COUNT) { continue; }
		if (found) { return NULL; }
		found = p;
	}
	return found;
}

static bool RecordedMotion_Poses(unsigned char *out, const struct RecordedActor *actors, const unsigned char *samples,
    const unsigned char *matrices, const unsigned char *pairs, unsigned takes, unsigned frames, const unsigned char *route)
{
	struct NativeTrackPose *world = (struct NativeTrackPose *)(out + actors[0].motion.offset);
	for (int i = 0; i < actors[0].motion.count; i++)
	{
		const unsigned char *a = samples + (i / 2) * RM_SAMPLE;
		if (!RecordedMotion_Quaternion(&world[i], a, a + (i % 2) * RM_SAMPLE)) { return false; }
	}
	for (int i = 0; i < actors[1].motion.count; i++)
	{
		memcpy(out + actors[1].motion.offset + i * sizeof(*world), matrices + i * RM_MATRIX, RM_MATRIX);
	}
	for (int channel = 0; channel < 2; channel++)
	{
		struct NativeTrackPose *poses = (struct NativeTrackPose *)(out + actors[2 + channel].motion.offset);
		unsigned span = actors[2 + channel].motion.count / takes;
		for (unsigned i = 0; i < takes * span; i++)
		{
			if (i % span >= frames) { poses[i].frame = -1; continue; }
			unsigned index = i / span * frames + i % span;
			memcpy(&poses[i], pairs + index * RM_PAIR + channel * sizeof(*poses), sizeof(*poses));
		}
	}
	if (route)
	{
		struct NativeTrackWaypoint *points = (struct NativeTrackWaypoint *)(out + actors[4].motion.offset);
		for (unsigned i = 0; i < RM_ROUTE_COUNT; i++)
		{
			memcpy(points[i].position, route + i * RM_ROUTE_POINT, sizeof(points[i].position));
			/* Overlay fades in and out in quarter-waypoint units. */
			if (i > RM_ROUTE_FIRST && i <= RM_ROUTE_LAST)
			{
				int phase = (int)i * 4;
				points[i].scale = SDL_min(RM_ONE, SDL_min((phase - 218) * 256, (435 - phase) * 195));
			}
		}
	}
	return true;
}

static bool RecordedMotion_Mapped(const unsigned char *map, uint32_t mapSize, uint32_t slot)
{
	uint32_t lo = 0, hi = mapSize / 4;
	while (lo < hi)
	{
		uint32_t mid = lo + (hi - lo) / 2;
		uint32_t value = NativeBytes_ReadLE32(map + mid * 4);
		if (value == slot) { return true; }
		if (value < slot) { lo = mid + 1; }
		else { hi = mid; }
	}
	return false;
}

/* A shared, empty visibility list is part of this layout. Replace it
 * without touching the collision BSP or creating additional draw paths. */
static bool RecordedMotion_Link(unsigned char *out, uint32_t length, uint32_t defs, uint32_t list,
    const unsigned char *map, uint32_t mapSize)
{
	uint32_t mesh = NativeBytes_ReadLE32(out);
	if (!NativeTrackValidate_Range(length, mesh, 1, LEV_MESH_BYTES)) { return false; }
	uint32_t blocks = NativeBytes_ReadLE32(out + mesh);
	uint32_t array = NativeBytes_ReadLE32(out + mesh + 12), empty = 0;
	if (!NativeTrackValidate_Range(length, array, blocks, LEV_QUADBLOCK_BYTES)) { return false; }
	if (!RecordedMotion_Mapped(map, mapSize, 16) || !RecordedMotion_Mapped(map, mapSize, RM_LIST) ||
	    !RecordedMotion_Mapped(map, mapSize, RM_DATA)) { return false; }
	for (uint32_t i = 0; i < blocks; i++)
	{
		uint32_t pvs = NativeBytes_ReadLE32(out + array + i * LEV_QUADBLOCK_BYTES + RM_PVS);
		if (!pvs || pvs % 4 || !NativeTrackValidate_Range(length, pvs, 1, PROP_PVS)) { return false; }
		uint32_t old = NativeBytes_ReadLE32(out + pvs + 8);
		if (old == list) { continue; }
		if (!RecordedMotion_Mapped(map, mapSize, pvs + 8) || !old || !NativeTrackValidate_Range(length, old, 1, 4) ||
		    NativeBytes_ReadLE32(out + old) || (empty && empty != old)) { return false; }
		empty = old;
		NativeBytes_WriteLE32(out + pvs + 8, list);
	}
	NativeBytes_WriteLE32(out + 16, defs);
	NativeBytes_WriteLE32(out + RM_LIST, list);
	return true;
}

/* The overlay loads two arrays of signed XYZ triples. Its race layout
 * uses four rows of four and three individual spawns from a preceding pool. */
enum { RM_ROW = 4, RM_MAIN = RM_ROW * RM_ROW, RM_POOL = 5, RM_EXTRA = 3, RM_ITEMS = RM_MAIN + RM_EXTRA,
       RM_BSP = 32, RM_HITS = 20, RM_RADIUS = 76, RM_CENTER = 46, RM_TOUCH = 0x4c0,
       RM_QUESTION = 8, RM_FRUIT = 7 };

static const unsigned char *RecordedMotion_Point(const unsigned char *row, unsigned index)
{
	if (index < RM_MAIN) { return row + index * RM_ROUTE_POINT; }
	return row - (RM_POOL - (index - RM_MAIN)) * RM_ROUTE_POINT;
}

static const unsigned char *RecordedMotion_Grid(const unsigned char *base, uint32_t length)
{
	enum { MIN_SPACING = 280, MAX_SPACING = 400 };
	const unsigned char *found = NULL;
	for (size_t i = RM_POOL * RM_ROUTE_POINT; i + RM_MAIN * RM_ROUTE_POINT <= length; i += 4)
	{
		const unsigned char *row = base + i;
		bool valid = true;
		for (unsigned j = 0; j < RM_ITEMS && valid; j++)
		{
			const unsigned char *p = RecordedMotion_Point(row, j);
			int distance = 0;
			for (int axis = 0; axis < 3; axis++, p += 4)
			{
				int32_t value = (int32_t)NativeBytes_ReadLE32(p);
				if (value < INT16_MIN + RM_RADIUS || value > INT16_MAX - RM_RADIUS - RM_CENTER) { valid = false; break; }
				if (j < RM_MAIN && j % RM_ROW)
				{
					int delta = value - (int32_t)NativeBytes_ReadLE32(p - RM_ROUTE_POINT);
					if (abs(delta) > MAX_SPACING) { valid = false; break; }
					if (axis != 1) { distance += delta * delta; }
				}
			}
			if (j < RM_MAIN && j % RM_ROW && (distance < MIN_SPACING * MIN_SPACING || distance > MAX_SPACING * MAX_SPACING)) { valid = false; }
		}
		if (valid)
		{
			if (found) { return NULL; }
			found = row;
		}
	}
	return found;
}

static void RecordedMotion_PickupActors(struct RecordedActor *items, uint32_t question, uint32_t fruit)
{
	/* Without a route the first pickup reuses the optional guide slot. */
	for (unsigned i = 0; i < RM_ITEMS; i++)
	{
		items[i] = (struct RecordedActor){.model = i == RM_ITEMS - 1 ? fruit : question};
	}
}

static void RecordedMotion_Pickup(unsigned char *def, unsigned char *hit, const unsigned char *point, unsigned id)
{
	NativeBytes_WriteLE32(def + PROP_FLAGS, 7);
	NativeBytes_WriteLE32(def + 60, id);
	NativeBytes_WriteLE16(hit, RM_TOUCH);
	for (int axis = 0; axis < 3; axis++)
	{
		int pos = (int32_t)NativeBytes_ReadLE32(point + axis * 4);
		NativeBytes_WriteLE16(def + PROP_POSITION + axis * 2, pos);
		int center = pos + (axis == 1 ? RM_CENTER : 0);
		NativeBytes_WriteLE16(hit + 4 + axis * 2, center - RM_RADIUS);
		NativeBytes_WriteLE16(hit + 10 + axis * 2, center + RM_RADIUS);
		NativeBytes_WriteLE16(hit + 16 + axis * 2, center);
	}
	NativeBytes_WriteLE16(hit + 22, RM_RADIUS);
	NativeBytes_WriteLE32(hit + 24, RM_RADIUS * RM_RADIUS);
}

/* Share a terminated list only between leaves intersecting a pickup. */
static bool RecordedMotion_LinkHits(unsigned char *out, uint32_t tree, uint32_t nodes, uint32_t hits,
    unsigned char *map, uint32_t *mapSize)
{
	for (uint32_t i = 0; i < nodes; i++)
	{
		uint32_t node = tree + i * RM_BSP;
		if (!(out[node] & 1)) { continue; }
		for (unsigned j = 0; j < RM_ITEMS; j++)
		{
			const unsigned char *hit = out + hits + j * RM_BSP;
			bool overlaps = true;
			for (int a = 4; a < 10; a += 2)
			{
				if ((int16_t)NativeBytes_ReadLE16(hit + a) > (int16_t)NativeBytes_ReadLE16(out + node + a + 6) ||
				    (int16_t)NativeBytes_ReadLE16(hit + a + 6) < (int16_t)NativeBytes_ReadLE16(out + node + a))
				{
					overlaps = false;
					break;
				}
			}
			if (!overlaps) { continue; }
			if (NativeBytes_ReadLE32(out + node + RM_HITS)) { return false; }
			NativeBytes_WriteLE32(out + node + RM_HITS, hits);
			NativeBytes_WriteLE32(map + *mapSize, node + RM_HITS);
			*mapSize += 4;
			break;
		}
	}
	return true;
}

static void RecordedMotion_Apply(unsigned char **lev, size_t *size)
{
	const unsigned char *base = *lev + 4;
	uint32_t length = NativeBytes_ReadLE32(*lev), mapSize = NativeBytes_ReadLE32(base + length);
	if (length < RM_DATA + 8 || memcmp(base + RM_HEADER, "RM18", 4) || NativeBytes_ReadLE32(base + 12) ||
	    NativeBytes_ReadLE32(base + RM_DATA + 4) != RM_SAMPLE) { return; }
	uint32_t start = NativeBytes_ReadLE32(base + RM_DATA), bytes = NativeBytes_ReadLE32(base + RM_HEADER + 4);
	if (bytes < RM_SAMPLE * 2 || bytes % RM_SAMPLE || !NativeTrackValidate_Range(length, start, 1, bytes)) { return; }
	uint32_t second = (start + bytes + 3) & ~3u;
	if (!NativeTrackValidate_Range(length, second, 1, 8) || memcmp(base + second, "RM20", 4)) { return; }
	uint32_t matrices = NativeBytes_ReadLE32(base + second + 4);
	if (!matrices || matrices > UINT16_MAX || !NativeTrackValidate_Range(length, second + 8, matrices, RM_MATRIX)) { return; }
	uint32_t third = second + 8 + matrices * RM_MATRIX;
	if (!NativeTrackValidate_Range(length, third, 1, 16) || memcmp(base + third, "RM21", 4)) { return; }
	uint32_t takes = NativeBytes_ReadLE32(base + third + 4), frames = NativeBytes_ReadLE32(base + third + 8);
	enum { REST = 90, WORLD_PERIOD = 400, FOLLOW_SCALE = 512 };
	unsigned ticks = (bytes / RM_SAMPLE - 1) * 2;
	if (ticks > WORLD_PERIOD || !takes || !frames || frames > UINT16_MAX || takes > UINT16_MAX / (frames + REST) ||
	    NativeBytes_ReadLE32(base + third + 12) != RM_PAIR ||
	    !NativeTrackValidate_Range(length, third + 16, takes * frames, RM_PAIR)) { return; }

	/* RM18 and RM21 use versioned model keys. Check both clip ranges
	 * before attaching frame selectors from the paired streams. */
	struct RecordedActor actors[5 + RM_ITEMS] = {0};
	unsigned limits[2] = {0};
	actors[0].model = RecordedMotion_Model(base, length, "r18_brio", NULL);
	actors[1].model = RecordedMotion_Model(base, length, "r18_robot", NULL);
	actors[2].model = RecordedMotion_Model(base, length, "r21_fish", &limits[0]);
	actors[3].model = RecordedMotion_Model(base, length, "r21_seal", &limits[1]);
	const unsigned char *pairs = base + third + 16;
	for (unsigned i = 0; i < takes * frames * 2; i++)
	{
		int frame = (int16_t)NativeBytes_ReadLE16(pairs + i * sizeof(struct NativeTrackPose) + RM_MATRIX);
		if (frame < -1 || frame >= (int)limits[i % 2]) { return; }
	}
	actors[4].model = RecordedMotion_Model(base, length, "r36_uka", NULL);
	const unsigned char *route = actors[4].model ? RecordedMotion_Route(base, length) : NULL;
	unsigned count = route ? 5 : 4;
	uint16_t loop = (uint16_t)(takes * (frames + REST));
	actors[0].motion = (struct NativeTrackMotion){.kind = TRACK_MOTION_WORLD, .count = ticks, .period = WORLD_PERIOD};
	actors[1].motion = (struct NativeTrackMotion){.kind = TRACK_MOTION_DRIVER, .count = matrices, .period = matrices};
	actors[2].motion = actors[3].motion = (struct NativeTrackMotion){.kind = TRACK_MOTION_WORLD, .count = loop, .period = loop};
	actors[4].motion = (struct NativeTrackMotion){.kind = TRACK_MOTION_GUIDE, .count = RM_ROUTE_COUNT, .period = RM_ROUTE_COUNT,
	    .speed = 112, .height = 480, .focus = 64, .sine = 3750, .cosine = 1648};

	unsigned animated = count;
	uint32_t mesh = NativeBytes_ReadLE32(base);
	if (!NativeTrackValidate_Range(length, mesh, 1, LEV_MESH_BYTES)) { return; }
	uint32_t tree = NativeBytes_ReadLE32(base + mesh + 24), nodes = NativeBytes_ReadLE32(base + mesh + 28);
	uint32_t question = RecordedMotion_Model(base, length, "crate_question", NULL);
	uint32_t fruit = RecordedMotion_Model(base, length, "crate_fruit", NULL);
	const unsigned char *grid = NULL;
	if (question && fruit && NativeBytes_ReadLE16(base + question + PROP_MODEL) == RM_QUESTION &&
	    NativeBytes_ReadLE16(base + fruit + PROP_MODEL) == RM_FRUIT && tree && nodes &&
	    NativeTrackValidate_Range(length, tree, nodes, RM_BSP))
	{
		grid = RecordedMotion_Grid(base, length);
	}
	if (grid)
	{
		RecordedMotion_PickupActors(actors + count, question, fruit);
		count += RM_ITEMS;
	}
	uint32_t defs = length, list = defs + count * PROP_DEF, channels = list + (count + 1) * 4;
	uint32_t end = channels + count * sizeof(struct NativeTrackMotion);
	for (unsigned i = 0; i < animated; i++)
	{
		if (!actors[i].model) { return; }
		actors[i].motion.offset = end;
		size_t stride = actors[i].motion.kind == TRACK_MOTION_GUIDE ? sizeof(struct NativeTrackWaypoint) : sizeof(struct NativeTrackPose);
		end += (actors[i].motion.count * stride + 3) & ~3u;
	}
	uint32_t hits = end;
	if (grid) { end += (RM_ITEMS + 1) * RM_BSP; }
	size_t capacity = end + 8 + mapSize + count * 8 + (grid ? (nodes + RM_ITEMS) * 4 : 0);
	if (capacity > PATCH_BIG_ENTRY_LIMIT) { return; }
	unsigned char *result = SDL_calloc(1, capacity);
	if (!result) { return; }
	unsigned char *out = result + 4, *map = out + end + 4;
	memcpy(out, base, length);
	memcpy(map, base + length + 4, mapSize);
	if (!RecordedMotion_Link(out, length, defs, list, map, mapSize) ||
	    !RecordedMotion_Poses(out, actors, base + start, base + second + 8, pairs, takes, frames, route))
	{
		SDL_free(result);
		return;
	}
	NativeBytes_WriteLE32(result, end);
	NativeBytes_WriteLE32(out + 12, count);
	NativeBytes_WriteLE32(out + RM_HEADER + 4, NATIVE_TRACK_MOTION_TAG);
	NativeBytes_WriteLE32(out + RM_DATA, channels);
	NativeBytes_WriteLE32(out + RM_DATA + 4, 0);
	for (unsigned i = 0; i < count; i++)
	{
		uint32_t def = defs + i * PROP_DEF;
		memcpy(out + def, base + actors[i].model, PROP_MODEL);
		NativeBytes_WriteLE32(out + def + PROP_MODEL, actors[i].model);
		unsigned scale = actors[i].motion.kind == TRACK_MOTION_DRIVER ? FOLLOW_SCALE : RM_ONE;
		for (int axis = 0; axis < 3; axis++) { NativeBytes_WriteLE16(out + def + PROP_SCALE + axis * 2, scale); }
		NativeBytes_WriteLE32(out + def + PROP_COLOR, 0x808080);
		NativeBytes_WriteLE32(out + def + PROP_FLAGS, PROP_VISIBLE | PROP_HIDDEN);
		NativeBytes_WriteLE32(out + def + 60, UINT32_MAX);
		NativeBytes_WriteLE32(out + list + i * 4, def);
		NativeBytes_WriteLE32(map + mapSize, def + PROP_MODEL);
		NativeBytes_WriteLE32(map + mapSize + 4, list + i * 4);
		mapSize += 8;
		if (i >= animated)
		{
			unsigned j = i - animated;
			uint32_t hit = hits + j * RM_BSP;
			RecordedMotion_Pickup(out + def, out + hit, RecordedMotion_Point(grid, j), i == count - 1 ? RM_FRUIT : RM_QUESTION);
			NativeBytes_WriteLE32(out + hit + 28, def);
			NativeBytes_WriteLE32(map + mapSize, hit + 28);
			mapSize += 4;
		}
		memcpy(out + channels + i * sizeof(struct NativeTrackMotion), &actors[i].motion, sizeof(struct NativeTrackMotion));
	}
	if (grid && !RecordedMotion_LinkHits(out, tree, nodes, hits, map, &mapSize))
	{
		SDL_free(result);
		return;
	}
	NativeBytes_WriteLE32(out + end, mapSize);
	size_t total = end + 8 + mapSize;
	if (!NativeTrackValidate_Lev(result, total)) { SDL_free(result); return; }
	SDL_free(*lev);
	*lev = result;
	*size = total;
}
