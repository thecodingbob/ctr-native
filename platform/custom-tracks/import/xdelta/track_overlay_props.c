/* A streamed scenery overlay stores packed placements just before an array
 * of absolute Model pointers and one scale per model. Resolve the table by
 * matching the level's own ordered model offsets, independent of file names. */
enum
{
	PROP_RECORD = 14, PROP_DEF = 64, PROP_MAX = 512, PROP_MAX_MODELS = 256,
	PROP_HIDDEN = 0x80, PROP_VISIBLE = 0xf, PROP_ANGLE_TURN = 4096,
	PROP_MODEL = 16, PROP_SCALE = 20, PROP_COLOR = 28, PROP_FLAGS = 32, PROP_POSITION = 48, PROP_YAW = 56
};

/* A single rest pose may be backed by an external animation or a set of fixed variants. */
struct PropBank
{
	unsigned char *data;
	uint32_t bytes, slot, ticks, maxSelector, period;
	uint32_t clips, header;
};

enum { PROP_HALF_STEPS = 0x8000, PROP_TICK_MASK = PROP_HALF_STEPS - 1,
       PROP_ANIM_HEADER = 24, PROP_FRAME_HEADER = 28, PROP_TICK_MS = 32 };

static uint32_t TrackProps_Frames(uint32_t ticks)
{
	return ticks & PROP_HALF_STEPS ? ((ticks & PROP_TICK_MASK) + 1) / 2 : ticks;
}

static uint32_t TrackProps_VertexCount(const unsigned char *base, size_t length, uint32_t header)
{
	uint32_t cmd = NativeBytes_ReadLE32(base + header + 32);
	if (!cmd || cmd >= length) { return 0; }
	uint32_t vertices = 0;
	for (size_t pos = cmd + 4; pos + 4 <= length; pos += 4)
	{
		if (NativeBytes_ReadLE32(base + pos) == UINT32_MAX) { return vertices; }
		if (!(base[pos + 3] & 4)) { vertices++; }
	}
	return 0;
}

static bool TrackProps_ReadBank(struct PropBank *bank, const unsigned char *data, size_t size, uint32_t vertices)
{
	if (size < PROP_ANIM_HEADER || !vertices) { return false; }
	uint32_t ticks = NativeBytes_ReadLE16(data + 16), stride = NativeBytes_ReadLE16(data + 18);
	uint32_t frames = TrackProps_Frames(ticks);
	if (frames < 2 || ((ticks & PROP_HALF_STEPS) && !(ticks & 1)) || stride <= PROP_FRAME_HEADER || stride % 4) { return false; }
	if (!NativeTrackValidate_Range(size, PROP_ANIM_HEADER, frames, stride)) { return false; }
	size_t delta = PROP_ANIM_HEADER + (size_t)frames * stride;
	bool packed = NativeBytes_ReadLE32(data + 20) != 0;
	if (packed && !NativeTrackValidate_Range(size, delta, vertices, 4)) { return false; }
	if (!packed && vertices > (stride - PROP_FRAME_HEADER) / 3) { return false; }
	for (uint32_t i = 0; i < frames; i++)
	{
		if (NativeBytes_ReadLE32(data + PROP_ANIM_HEADER + i * stride + 24) != PROP_FRAME_HEADER) { return false; }
	}
	uint32_t bits = 0;
	for (uint32_t i = 0; packed && i < vertices; i++)
	{
		uint32_t item = NativeBytes_ReadLE32(data + delta + i * 4);
		bits += 3 + (item & 7) + ((item >> 3) & 7) + ((item >> 6) & 7);
	}
	if (bits > (stride - PROP_FRAME_HEADER) * 8) { return false; }
	uint32_t bytes = (uint32_t)delta + (packed ? vertices * 4 : 0);
	unsigned char *copy = SDL_malloc(bytes);
	if (!copy) { return false; }
	memcpy(copy, data, bytes);
	NativeBytes_WriteLE32(copy + 20, packed ? (uint32_t)delta : 0);
	bank->data = copy;
	bank->bytes = bytes;
	bank->ticks = ticks;
	return true;
}

struct TrackProps
{
	const unsigned char *models, *base;
	struct PropBank banks[PROP_MAX_MODELS];
	/* One-based model chains by first byte of the animation name. */
	uint16_t firstBank[UINT8_MAX + 1], nextBank[PROP_MAX_MODELS];
	uint32_t length;
	uint32_t modelCount, reserved, pvs, blocks, array;
	unsigned char *overlay;
	size_t overlaySize;
	unsigned char channel[PROP_MAX];
	const unsigned char *records, *scales;
	uint32_t count, pendingBanks;
	SDL_AtomicInt *cancel;
};

static bool TrackProps_Level(struct TrackProps *props, const unsigned char *lev)
{
	size_t length = NativeBytes_ReadLE32(lev);
	const unsigned char *base = lev + 4;
	uint32_t instances = NativeBytes_ReadLE32(base + 12), defs = NativeBytes_ReadLE32(base + 16);
	uint32_t models = NativeBytes_ReadLE32(base + 24), count = NativeBytes_ReadLE32(base + 20);
	if (!instances || instances > PROP_MAX || !NativeTrackValidate_Range(length, defs, instances, PROP_DEF) ||
	    count < 2 || count > PROP_MAX_MODELS || !NativeTrackValidate_Range(length, models, count, 4)) { return false; }
	props->base = base;
	props->length = length;
	props->models = base + models;
	uint32_t first = NativeBytes_ReadLE32(props->models);
	for (uint32_t i = 0; i < instances; i++)
	{
		const unsigned char *def = base + defs + i * PROP_DEF;
		if (NativeBytes_ReadLE32(def + PROP_FLAGS) != PROP_HIDDEN || NativeBytes_ReadLE32(def + PROP_MODEL) != first) { break; }
		props->reserved++;
	}
	if (!props->reserved) { return false; }
	for (uint32_t i = 0; i < count; i++)
	{
		uint32_t model = NativeBytes_ReadLE32(props->models + i * 4);
		if (!NativeTrackValidate_Range(length, model, 1, 24)) { return false; }
		if (NativeBytes_ReadLE16(base + model + 16) != UINT16_MAX) { break; }
		props->modelCount++;
	}
	if (props->modelCount < 2) { return false; }
	uint32_t mesh = NativeBytes_ReadLE32(base);
	if (!NativeTrackValidate_Range(length, mesh, 1, LEV_MESH_BYTES)) { return false; }
	props->blocks = NativeBytes_ReadLE32(base + mesh);
	props->array = NativeBytes_ReadLE32(base + mesh + 12);
	if (!props->blocks || !NativeTrackValidate_Range(length, props->array, props->blocks, LEV_QUADBLOCK_BYTES)) { return false; }
	for (uint32_t i = 0; i < props->blocks; i++)
	{
		uint32_t pvs = NativeBytes_ReadLE32(base + props->array + i * LEV_QUADBLOCK_BYTES + 0x44);
		if (!pvs || (i && pvs != props->pvs) || !NativeTrackValidate_Range(length, pvs, 1, 16)) { return false; }
		props->pvs = pvs;
	}
	return true;
}

static bool TrackProps_Table(struct TrackProps *props, const unsigned char *data, size_t size)
{
	size_t bytes = props->modelCount * 4;
	for (size_t at = 4; at + bytes + props->modelCount * 2 <= size; at += 4)
	{
		const unsigned char *table = data + at;
		uint32_t load = NativeBytes_ReadLE32(table) - NativeBytes_ReadLE32(props->models);
		if (load >> 24 != 0x80 || load % LEV_LOAD_ALIGNMENT != 4) { continue; }
		uint32_t i = 0;
		for (; i < props->modelCount; i++)
		{
			if (NativeBytes_ReadLE32(table + i * 4) != load + NativeBytes_ReadLE32(props->models + i * 4) ||
			    !NativeBytes_ReadLE16(table + bytes + i * 2)) { break; }
		}
		if (i != props->modelCount || NativeBytes_ReadLE16(table - 2)) { continue; }
		const unsigned char *records = table - 2;
		uint32_t count = 0;
		while (records - data >= PROP_RECORD)
		{
			const unsigned char *row = records - PROP_RECORD;
			if (row[10] >= props->modelCount || row[11] > 1 || NativeBytes_ReadLE16(row + 12) > 1 ||
			    NativeBytes_ReadLE16(row + 6) >= PROP_ANGLE_TURN) { break; }
			records = row;
			count++;
		}
		if (count < props->reserved || count > PROP_MAX) { continue; }
		props->records = records;
		props->count = count;
		props->scales = table + bytes;
		props->overlaySize = size;
		return true;
	}
	return false;
}

/* The motion table follows the aligned scale array. Each entry repeats its
   placement and model indices. Only accept a common period for the entire
   set of direct-vertex poses, with one consecutive channel per placement. */
static uint32_t TrackProps_Period(struct TrackProps *props, uint32_t model, size_t *curves, uint32_t *channels)
{
	enum { MOTION_BYTES = 10 };
	size_t start = (props->scales - props->overlay + 2 * props->modelCount + 3) & ~(size_t)3;
	uint32_t period = 0, matched = 0, expected = 0, nextIndex = 0;
	for (uint32_t i = 0; i < props->count; i++)
	{
		if (props->records[i * PROP_RECORD + 10] == model) { expected++; }
	}
	size_t pos = start;
	for (; pos + MOTION_BYTES <= props->overlaySize; pos += MOTION_BYTES)
	{
		const unsigned char *entry = props->overlay + pos;
		uint32_t index = NativeBytes_ReadLE16(entry), id = NativeBytes_ReadLE16(entry + 2);
		if (index < nextIndex || index >= props->count || props->records[index * PROP_RECORD + 10] != id) { break; }
		nextIndex = index + 1;
		if (id != model) { continue; }
		uint32_t duration = NativeBytes_ReadLE16(entry + 4);
		if (!duration || (matched && duration != period) || NativeBytes_ReadLE16(entry + 6) ||
		    NativeBytes_ReadLE16(entry + 8) != matched) { return 0; }
		period = duration;
		if (matched > UINT8_MAX) { return 0; }
		props->channel[index] = matched++;
	}
	*curves = (pos + 3) & ~(size_t)3;
	*channels = matched;
	return matched == expected ? period : 0;
}

/* Sample the out-and-back motion once so retail ANIM_LOOP crosses the
   seam without jumping from the last keyframe to the first. */
static void TrackProps_BakeMotion(struct PropBank *bank, uint32_t period)
{
	uint32_t ticks = (period + PROP_TICK_MS / 2) / PROP_TICK_MS;
	uint32_t stride = NativeBytes_ReadLE16(bank->data + 18);
	if (ticks < 2 * (bank->ticks - 1) || ticks > (PATCH_BIG_ENTRY_LIMIT - PROP_ANIM_HEADER) / stride) { return; }
	uint32_t bytes = PROP_ANIM_HEADER + stride * ticks;
	unsigned char *data = SDL_malloc(bytes);
	if (!data) { return; }
	memcpy(data, bank->data, PROP_ANIM_HEADER);
	NativeBytes_WriteLE16(data + 16, ticks);
	for (uint32_t i = 0; i < ticks; i++)
	{
		uint32_t phase = SDL_min(i, ticks - i) * 2 * (bank->ticks - 1);
		uint32_t frame = phase / ticks, weight = phase % ticks;
		const unsigned char *a = bank->data + PROP_ANIM_HEADER + frame * stride;
		const unsigned char *b = a + stride;
		unsigned char *out = data + PROP_ANIM_HEADER + i * stride;
		memcpy(out, a, stride);
		if (!weight) { continue; }
		for (int axis = 0; axis < 6; axis += 2)
		{
			int x = (int16_t)NativeBytes_ReadLE16(a + axis), y = (int16_t)NativeBytes_ReadLE16(b + axis);
			int change = (y - x) * (int)weight;
			int half = (int)ticks / 2;
			NativeBytes_WriteLE16(out + axis, x + (change + (change < 0 ? -half : half)) / (int)ticks);
		}
		for (uint32_t j = PROP_FRAME_HEADER; j < stride; j++)
		{
			out[j] = (a[j] * (ticks - weight) + b[j] * weight + ticks / 2) / ticks;
		}
	}
	SDL_free(bank->data);
	bank->data = data;
	bank->bytes = bytes;
	bank->ticks = ticks;
	bank->period = period;
}

#include "track_overlay_motion.c"

static void TrackProps_FindBanks(struct TrackProps *props, const unsigned char *data, size_t size)
{
	const unsigned char *base = props->base;
	for (size_t pos = 0; props->pendingBanks && pos + PROP_ANIM_HEADER <= size; pos += 4)
	{
		if (pos % 4096 == 0 && props->cancel && SDL_GetAtomicInt(props->cancel)) { return; }
		for (unsigned link = props->firstBank[data[pos]]; link; link = props->nextBank[link - 1])
		{
			unsigned i = link - 1;
			struct PropBank *bank = &props->banks[i];
			if (bank->ticks) { continue; }
			uint32_t header = NativeBytes_ReadLE32(base + NativeBytes_ReadLE32(props->models + i * 4) + 20);
			if (!memcmp(data + pos, base + header, PROP_MODEL) &&
			    TrackProps_ReadBank(bank, data + pos, size - pos, TrackProps_VertexCount(base, props->length, header)))
			{
				if (!(bank->ticks & PROP_HALF_STEPS) && !NativeBytes_ReadLE32(bank->data + 20))
				{
					size_t curves = 0;
					uint32_t channels = 0, poses = bank->ticks;
					TrackProps_BakeMotion(bank, TrackProps_Period(props, i, &curves, &channels));
					if (bank->period)
					{
						TrackMotion_Apply(props, i, header, curves, channels, poses);
					}
				}
				props->pendingBanks--;
			}
		}
	}
}

static void TrackProps_PrepareBanks(struct TrackProps *props)
{
	const unsigned char *base = props->base;
	for (uint32_t i = 0; i < props->count; i++)
	{
		const unsigned char *row = props->records + i * PROP_RECORD;
		struct PropBank *bank = &props->banks[row[10]];
		uint32_t selector = NativeBytes_ReadLE16(row + 8);
		bank->maxSelector = SDL_max(bank->maxSelector, selector);
		if (bank->slot || bank->ticks) { continue; }
		uint32_t model = NativeBytes_ReadLE32(props->models + row[10] * 4);
		uint32_t header = NativeBytes_ReadLE32(base + model + 20);
		if (NativeBytes_ReadLE16(base + model + 18) != 1 || !NativeTrackValidate_Range(props->length, header, 1, 64) ||
		    NativeBytes_ReadLE32(base + header + 52) != 1) { continue; }
		uint32_t slot = NativeBytes_ReadLE32(base + header + 56);
		if (!slot || !NativeTrackValidate_Range(props->length, slot, 1, 4)) { continue; }
		uint32_t anim = NativeBytes_ReadLE32(base + slot);
		if (!anim || !NativeTrackValidate_Range(props->length, anim, 1, 24)) { continue; }
		uint32_t ticks = NativeBytes_ReadLE16(base + anim + 16);
		if (ticks == 1 && base[header])
		{
			bank->slot = slot;
			props->nextBank[row[10]] = props->firstBank[base[header]];
			props->firstBank[base[header]] = row[10] + 1;
			props->pendingBanks++;
		}
		else if (TrackProps_Frames(ticks) > 1) { bank->ticks = ticks; }
	}
}

static bool TrackProps_Visit(void *context, FILE *disc, const char *name, uint32_t lba, uint32_t size)
{
	struct TrackProps *props = context;
	if (SDL_GetAtomicInt(props->cancel)) { return false; }
	const char *extension = strrchr(name, '.');
	if (!extension || SDL_strcasecmp(extension, ".BIN;1") || !size || size > PATCH_EXE_LIMIT) { return true; }
	unsigned char *data = PatchDisc_LoadExtent(disc, lba, size, props->cancel);
	if (data && props->overlay)
	{
		TrackProps_FindBanks(props, data, size);
	}
	else if (data && TrackProps_Table(props, data, size))
	{
		props->overlay = data;
		return false;
	}
	SDL_free(data);
	return !props->overlay || props->pendingBanks != 0;
}

static void TrackProps_Define(unsigned char *def, const struct TrackProps *props, uint32_t index, const unsigned char *base)
{
	const unsigned char *row = props->records + index * PROP_RECORD;
	uint32_t model = NativeBytes_ReadLE32(props->models + row[10] * 4);
	uint16_t scale = NativeBytes_ReadLE16(props->scales + row[10] * 2);
	memset(def, 0, PROP_DEF);
	memcpy(def, base + model, PROP_MODEL);
	NativeBytes_WriteLE32(def + PROP_MODEL, model);
	uint32_t flags = PROP_VISIBLE;
	uint32_t header = NativeBytes_ReadLE32(base + model + 20);
	if (header && NativeTrackValidate_Range(props->length, header, 1, 64) && !(scale % 4))
	{
		/* Keep near and distant transforms in range of the signed Q12 matrix. */
		for (int axis = 0; axis < 3; axis++)
		{
			if ((uint32_t)NativeBytes_ReadLE16(base + header + 24 + axis * 2) * scale > INT16_MAX * 4096u)
			{
				scale /= 4;
				flags |= NATIVE_TRACK_DRAW_HUGE;
				break;
			}
		}
	}
	const struct PropBank *bank = &props->banks[row[10]];
	uint32_t selector = NativeBytes_ReadLE16(row + 8);
	uint32_t frames = TrackProps_Frames(bank->ticks);
	/* A model uses one convention across placements. In-range selectors pin
	   poses. Time offsets can exceed the bank and include a zero-phase copy. */
	if (frames > 1)
	{
		uint32_t tick = selector * (bank->ticks & PROP_HALF_STEPS ? 2 : 1);
		if (bank->period || bank->maxSelector >= frames || (!bank->maxSelector && bank->data))
		{
			enum { TICKS_PER_SECOND = 30, MS_PER_SECOND = 1000 };
			flags |= NATIVE_TRACK_ANIM_LOOP;
			tick = bank->period ? selector % bank->period * bank->ticks / bank->period :
			    selector * TICKS_PER_SECOND / MS_PER_SECOND % (bank->ticks & PROP_TICK_MASK);
		}
		if (bank->clips) { NativeBytes_WriteLE32(def + 40, NATIVE_TRACK_CLIP_TAG | props->channel[index]); }
		else if (tick) { NativeBytes_WriteLE32(def + 40, NATIVE_TRACK_FRAME_TAG | tick); }
	}
	for (int axis = 0; axis < 3; axis++) { NativeBytes_WriteLE16(def + PROP_SCALE + axis * 2, scale); }
	NativeBytes_WriteLE32(def + PROP_COLOR, 0x808080);
	NativeBytes_WriteLE32(def + PROP_FLAGS, flags);
	memcpy(def + PROP_POSITION, row, 6);
	memcpy(def + PROP_YAW, row + 6, 2);
	NativeBytes_WriteLE32(def + 60, UINT32_MAX);
}

enum { PROP_CELL_SIZE = 4096, PROP_AXIS = 65536 / PROP_CELL_SIZE, PROP_CELLS = PROP_AXIS * PROP_AXIS, PROP_PVS = 16 };

struct TrackPropDistance
{
	uint32_t index;
	uint64_t distance;
};

static int TrackProps_Nearest(const void *left, const void *right)
{
	const struct TrackPropDistance *a = left, *b = right;
	if (a->distance != b->distance) { return a->distance < b->distance ? -1 : 1; }
	return (int)a->index - (int)b->index;
}

static int TrackProps_Cell(const unsigned char *bounds)
{
	int centre = ((int16_t)NativeBytes_ReadLE16(bounds) + (int16_t)NativeBytes_ReadLE16(bounds + 6)) / 2;
	return (centre - INT16_MIN) / PROP_CELL_SIZE;
}

/* Bake the nearest placements per area once, retaining the overlay's pool
 * budget per view. The whole mesh previously shared one visibility record. */
static void TrackProps_Visibility(const struct TrackProps *props, unsigned char *out, uint32_t *end,
    unsigned char *map, uint32_t *mapSize, uint32_t oldCount)
{
	uint32_t cells[PROP_CELLS] = {0};
	struct TrackPropDistance order[PROP_MAX];
	uint32_t defs = NativeBytes_ReadLE32(out + 16);
	for (uint32_t block = 0; block < props->blocks; block++)
	{
		unsigned char *quad = out + props->array + block * LEV_QUADBLOCK_BYTES;
		int x = TrackProps_Cell(quad + 0x2c), z = TrackProps_Cell(quad + 0x30);
		uint32_t *cell = &cells[z * PROP_AXIS + x];
		if (!*cell)
		{
			for (uint32_t i = 0; i < props->count; i++)
			{
				const unsigned char *row = props->records + i * PROP_RECORD;
				int64_t dx = (int16_t)NativeBytes_ReadLE16(row) - (INT16_MIN + x * PROP_CELL_SIZE + PROP_CELL_SIZE / 2);
				int64_t dz = (int16_t)NativeBytes_ReadLE16(row + 4) - (INT16_MIN + z * PROP_CELL_SIZE + PROP_CELL_SIZE / 2);
				/* The final field gives landmarks priority over nearby decorations. */
				order[i].distance = row[12] ? 0 : dx * dx + dz * dz;
				order[i].index = i < props->reserved ? i : i - props->reserved + oldCount;
			}
			SDL_qsort(order, props->count, sizeof(*order), TrackProps_Nearest);
			*cell = *end;
			memcpy(out + *cell, out + props->pvs, PROP_PVS);
			NativeBytes_WriteLE32(out + *cell + 8, *cell + PROP_PVS);
			for (int field = 0; field < PROP_PVS; field += 4)
			{
				if (NativeBytes_ReadLE32(out + *cell + field))
				{
					NativeBytes_WriteLE32(map + *mapSize, *cell + field);
					*mapSize += 4;
				}
			}
			*end += PROP_PVS;
			for (uint32_t i = 0; i < oldCount; i++)
			{
				uint32_t index = i < props->reserved ? order[i].index : i;
				NativeBytes_WriteLE32(out + *end, defs + index * PROP_DEF);
				NativeBytes_WriteLE32(map + *mapSize, *end);
				*end += 4;
				*mapSize += 4;
			}
			*end += 4;
		}
		NativeBytes_WriteLE32(quad + 0x44, *cell);
	}
}

/* Materialize the pool as ordinary level instances. Preserve the indices
 * and links of existing race objects, including the time crates. */
static unsigned char *TrackProps_Expand(const struct TrackProps *props, const unsigned char *lev, size_t *size)
{
	const unsigned char *base = lev + 4;
	uint32_t length = NativeBytes_ReadLE32(lev), mapSize = NativeBytes_ReadLE32(base + length);
	uint32_t oldCount = NativeBytes_ReadLE32(base + 12), oldDefs = NativeBytes_ReadLE32(base + 16);
	uint32_t extra = props->count - props->reserved, count = oldCount + extra;
	uint32_t list = length + count * PROP_DEF, end = list + (count + 1) * 4;
	size_t capacity = end + PROP_CELLS * (PROP_PVS + (oldCount + 1) * 4);
	size_t total = capacity + 8 + mapSize + (extra + count) * 4 + PROP_CELLS * (PROP_PVS + oldCount * 4);
	for (uint32_t i = 0; i < props->modelCount; i++)
	{
		if (total > PATCH_BIG_ENTRY_LIMIT) { return NULL; }
		capacity += props->banks[i].bytes + props->banks[i].clips * 4;
		total += props->banks[i].bytes + props->banks[i].clips * 8 + 4;
	}
	if (total > PATCH_BIG_ENTRY_LIMIT) { return NULL; }
	unsigned char *result = SDL_calloc(1, total);
	if (!result) { return NULL; }
	unsigned char *out = result + 4, *map = out + capacity + 4;
	memcpy(out, base, length);
	memcpy(out + length, base + oldDefs, oldCount * PROP_DEF);
	bool hasList = false, hasDefs = false;
	uint32_t modelSlots = 0, visibilitySlots = 0;
	for (uint32_t i = 0; i < mapSize; i += 4)
	{
		uint32_t slot = NativeBytes_ReadLE32(base + length + 4 + i);
		uint32_t target = NativeBytes_ReadLE32(base + slot);
		if (slot - props->array < props->blocks * LEV_QUADBLOCK_BYTES && (slot - props->array) % LEV_QUADBLOCK_BYTES == 0x44)
		{
			visibilitySlots++;
		}
		if (slot - oldDefs < oldCount * PROP_DEF)
		{
			if ((slot - oldDefs) % PROP_DEF != PROP_MODEL) { SDL_free(result); return NULL; }
			modelSlots++;
			slot = length + (slot - oldDefs);
		}
		if (target - oldDefs < oldCount * PROP_DEF) { NativeBytes_WriteLE32(out + slot, length + (target - oldDefs)); }
		if (slot == 36) { hasList = true; }
		if (slot == 16) { hasDefs = true; }
		NativeBytes_WriteLE32(map + i, slot);
	}
	if (!hasList || !hasDefs || modelSlots != oldCount || visibilitySlots != props->blocks)
	{
		SDL_free(result);
		return NULL;
	}
	NativeBytes_WriteLE32(out + 12, count);
	NativeBytes_WriteLE32(out + 16, length);
	NativeBytes_WriteLE32(out + 36, list);
	for (uint32_t i = 0; i < count; i++)
	{
		uint32_t def = length + i * PROP_DEF;
		if (i < props->reserved || i >= oldCount)
		{
			TrackProps_Define(out + def, props, i < props->reserved ? i : i - oldCount + props->reserved, base);
		}
		if (i >= oldCount)
		{
			NativeBytes_WriteLE32(map + mapSize, def + PROP_MODEL);
			mapSize += 4;
		}
		NativeBytes_WriteLE32(out + list + i * 4, def);
		NativeBytes_WriteLE32(map + mapSize, list + i * 4);
		mapSize += 4;
	}
	for (uint32_t i = 0; i < props->modelCount; i++)
	{
		const struct PropBank *bank = &props->banks[i];
		if (!bank->data) { continue; }
		if (bank->clips)
		{
			NativeBytes_WriteLE32(out + bank->header + 52, bank->clips);
			NativeBytes_WriteLE32(out + bank->header + 56, end);
			uint32_t first = end + bank->clips * 4;
			for (uint32_t j = 0; j < bank->clips; j++)
			{
				NativeBytes_WriteLE32(out + end, first + j * (bank->bytes / bank->clips));
				NativeBytes_WriteLE32(map + mapSize, end);
				mapSize += 4;
				end += 4;
			}
		}
		else { NativeBytes_WriteLE32(out + bank->slot, end); }
		memcpy(out + end, bank->data, bank->bytes);
		uint32_t delta = NativeBytes_ReadLE32(bank->data + 20);
		if (delta)
		{
			NativeBytes_WriteLE32(out + end + 20, end + delta);
			NativeBytes_WriteLE32(map + mapSize, end + 20);
			mapSize += 4;
		}
		end += bank->bytes;
	}
	TrackProps_Visibility(props, out, &end, map, &mapSize, oldCount);
	NativeBytes_WriteLE32(result, end);
	NativeBytes_WriteLE32(out + end, mapSize);
	memmove(out + end + 4, map, mapSize);
	total = end + 8 + mapSize;
	if (!NativeTrackValidate_Lev(result, total)) { SDL_free(result); return NULL; }
	*size = total;
	return result;
}

static void TrackProps_Apply(const char *work, unsigned char **lev, size_t *size, SDL_AtomicInt *cancel)
{
	char path[PATCH_PATH_BYTES];
	struct TrackProps props = {.cancel = cancel};
	if (!TrackProps_Level(&props, *lev) || !ContentImport_Path(path, work, "patched.bin")) { return; }
	FILE *disc = fopen(path, "rb");
	if (!disc) { return; }
	PatchDisc_Walk(disc, "", NULL, NULL, TrackProps_Visit, &props);
	if (props.overlay)
	{
		TrackProps_PrepareBanks(&props);
		if (props.pendingBanks) { PatchDisc_Walk(disc, "", NULL, NULL, TrackProps_Visit, &props); }
	}
	fclose(disc);
	if (!props.overlay) { return; }
	unsigned char *expanded = TrackProps_Expand(&props, *lev, size);
	for (uint32_t i = 0; i < props.modelCount; i++) { SDL_free(props.banks[i].data); }
	SDL_free(props.overlay);
	if (expanded)
	{
		SDL_free(*lev);
		*lev = expanded;
	}
}
