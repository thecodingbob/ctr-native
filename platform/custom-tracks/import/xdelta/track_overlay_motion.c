/* Optional weighted motion following an overlay's placement channels.
   Each channel has one height curve per pose. All channels share vertex
   weights. Bake into ordinary model animations, leaving the renderer alone. */
enum { MOTION_SAMPLES = 64, MOTION_Q12 = 4096, MOTION_AXES = 3, MOTION_TURNS = 3 };

struct TrackMotion
{
	const unsigned char *curves, *weights;
	uint32_t poses, vertices;
	int swing, divisor;
};

/* Confirm both table references and read the overlay's turn modulation and
   height divisor. A call followed by li/mult precedes the curve address.
   The weight lookup uses a split lui/addiu after the fixed-point divide. */
static bool TrackMotion_Parameters(struct TrackMotion *motion, const struct TrackProps *props)
{
	enum { MIPS_JAL = 3, MIPS_MULT = 24, MIPS_DIV = 26 };
	struct PatchMusicBytes code = {props->overlay, (size_t)(props->records - props->overlay)};
	uint32_t curveAddress = 0;
	for (size_t pos = 16; pos + 8 <= code.size; pos += 4)
	{
		uint32_t address;
		if (!PatchAdvc_Address(&code, pos, &address) ||
		    (uint16_t)address != (uint16_t)(motion->curves - props->overlay)) { continue; }
		uint32_t amount = PatchAdvc_Word(&code, pos - 8), mul = PatchAdvc_Word(&code, pos - 4);
		if (PatchAdvc_Op(PatchAdvc_Word(&code, pos - 16)) != MIPS_JAL ||
		    PatchAdvc_Op(amount) != ADVC_MIPS_ADDIU || PatchAdvc_Rs(amount) ||
		    !PatchAdvc_Special(mul, MIPS_MULT) || PatchAdvc_Rt(mul) != PatchAdvc_Rt(amount)) { continue; }
		curveAddress = address;
		motion->swing = (int16_t)amount;
		break;
	}
	if (!curveAddress) { return false; }
	for (size_t pos = 24; pos + 12 <= code.size; pos += 4)
	{
		uint32_t hi = PatchAdvc_Word(&code, pos), lo = PatchAdvc_Word(&code, pos + 8);
		if (PatchAdvc_Op(hi) != ADVC_MIPS_LUI || PatchAdvc_Op(lo) != ADVC_MIPS_ADDIU ||
		    PatchAdvc_Rt(hi) != PatchAdvc_Rs(lo) || PatchAdvc_Rt(hi) != PatchAdvc_Rt(lo) ||
		    PatchAdvc_Join(hi, lo) != curveAddress + (uint32_t)(motion->weights - motion->curves)) { continue; }
		uint32_t scale = PatchAdvc_Word(&code, pos - 24), divide = PatchAdvc_Word(&code, pos - 16);
		if (PatchAdvc_Op(scale) != ADVC_MIPS_ADDIU || PatchAdvc_Rs(scale) ||
		    !PatchAdvc_Special(divide, MIPS_DIV) || PatchAdvc_Rt(divide) != PatchAdvc_Rt(scale)) { continue; }
		motion->divisor = (int16_t)scale;
		return motion->divisor > 0;
	}
	return false;
}

static int TrackMotion_Height(const unsigned char *curve, uint32_t yaw)
{
	const uint32_t step = PROP_ANGLE_TURN / MOTION_SAMPLES;
	uint32_t sample = yaw / step, next = (sample + 1) % MOTION_SAMPLES;
	int a = (int16_t)NativeBytes_ReadLE16(curve + sample * 2);
	int b = (int16_t)NativeBytes_ReadLE16(curve + next * 2);
	return a + ((b - a) * (int)(yaw % step) >> 6);
}

/* Model vertices store X,Z,Y as unsigned bytes relative to a signed origin.
   Recenter each axis after rotating so no vertex wraps at the byte boundary. */
static bool TrackMotion_Frame(const struct TrackMotion *motion, const unsigned char *src, unsigned char *out,
    uint32_t phase, uint32_t yaw, int *coords)
{
	const double radians = 2 * SDL_PI_D / PROP_ANGLE_TURN;
	int turn = MOTION_TURNS * (int)phase - (int)SDL_floor(motion->swing * SDL_sin(phase * radians));
	double cosine = SDL_cos(turn * radians), sine = SDL_sin(turn * radians);
	yaw = (yaw + turn) & (PROP_ANGLE_TURN - 1);
	uint32_t position = SDL_min(phase, PROP_ANGLE_TURN - phase) * 2 * (motion->poses - 1);
	uint32_t a = position / PROP_ANGLE_TURN, b = SDL_min(a + 1, motion->poses - 1);
	int blend = position % PROP_ANGLE_TURN;
	int low = TrackMotion_Height(motion->curves + a * MOTION_SAMPLES * 2, yaw);
	int high = TrackMotion_Height(motion->curves + b * MOTION_SAMPLES * 2, yaw);
	int height = low + ((high - low) * blend >> 12);
	int displacement = height * MOTION_Q12 / motion->divisor;
	int minimum[MOTION_AXES] = {INT_MAX, INT_MAX, INT_MAX};
	for (uint32_t i = 0; i < motion->vertices; i++)
	{
		const unsigned char *v = src + PROP_FRAME_HEADER + i * MOTION_AXES;
		int x = (int16_t)NativeBytes_ReadLE16(src) + v[0];
		int z = (int16_t)NativeBytes_ReadLE16(src + 4) + v[1];
		int y = (int16_t)NativeBytes_ReadLE16(src + 2) + v[2];
		int w = motion->weights[a * motion->vertices + i];
		w += ((motion->weights[b * motion->vertices + i] - w) * blend >> 12);
		int *vertex = coords + i * MOTION_AXES;
		vertex[0] = (int)SDL_round(x * cosine + z * sine);
		vertex[1] = (int)SDL_round(z * cosine - x * sine);
		vertex[2] = y + (int)((int64_t)w * displacement / UINT8_MAX);
		for (int axis = 0; axis < MOTION_AXES; axis++) { minimum[axis] = SDL_min(minimum[axis], vertex[axis]); }
	}
	memcpy(out, src, PROP_FRAME_HEADER);
	const int origin[] = {0, 4, 2};
	for (int axis = 0; axis < MOTION_AXES; axis++)
	{
		if (minimum[axis] < INT16_MIN || minimum[axis] > INT16_MAX) { return false; }
		NativeBytes_WriteLE16(out + origin[axis], minimum[axis]);
	}
	for (uint32_t i = 0; i < motion->vertices * MOTION_AXES; i++)
	{
		int value = coords[i] - minimum[i % MOTION_AXES];
		if (value > UINT8_MAX) { return false; }
		out[PROP_FRAME_HEADER + i] = value;
	}
	return true;
}

static void TrackMotion_Apply(struct TrackProps *props, uint32_t model, uint32_t header,
    size_t curves, uint32_t channels, uint32_t poses)
{
	struct PropBank *bank = &props->banks[model];
	if (!channels || bank->bytes > PATCH_BIG_ENTRY_LIMIT / channels ||
	    NativeBytes_ReadLE16(props->base + header + 24) != NativeBytes_ReadLE16(props->base + header + 28)) { return; }
	uint32_t stride = NativeBytes_ReadLE16(bank->data + 18);
	uint32_t vertices = TrackProps_VertexCount(props->base, props->length, header);
	size_t curveSize = poses * MOTION_SAMPLES * 2;
	if (!vertices || vertices > (stride - PROP_FRAME_HEADER) / MOTION_AXES ||
	    !NativeTrackValidate_Range(props->overlaySize, curves, channels, curveSize)) { return; }
	size_t weights = curves + channels * curveSize;
	if (!NativeTrackValidate_Range(props->overlaySize, weights, poses, vertices)) { return; }
	struct TrackMotion motion = {props->overlay + curves, props->overlay + weights, poses, vertices, 0, 0};
	if (!TrackMotion_Parameters(&motion, props)) { return; }
	unsigned char *clips = SDL_calloc(channels, bank->bytes);
	int *coords = SDL_malloc(vertices * MOTION_AXES * sizeof(int));
	bool valid = clips && coords;
	for (uint32_t i = 0; valid && i < props->count; i++)
	{
		const unsigned char *row = props->records + i * PROP_RECORD;
		if (row[10] != model) { continue; }
		unsigned char *clip = clips + props->channel[i] * bank->bytes;
		motion.curves = props->overlay + curves + props->channel[i] * curveSize;
		memcpy(clip, bank->data, PROP_ANIM_HEADER);
		uint32_t offset = NativeBytes_ReadLE16(row + 8);
		for (uint32_t tick = 0; valid && tick < bank->ticks; tick++)
		{
			uint32_t time = (tick * PROP_TICK_MS + offset) % bank->period;
			uint32_t phase = time * PROP_ANGLE_TURN / bank->period;
			uint32_t frame = time * bank->ticks / bank->period;
			valid = TrackMotion_Frame(&motion, bank->data + PROP_ANIM_HEADER + frame * stride,
			    clip + PROP_ANIM_HEADER + tick * stride, phase, NativeBytes_ReadLE16(row + 6), coords);
		}
	}
	SDL_free(coords);
	if (!valid) { SDL_free(clips); return; }
	SDL_free(bank->data);
	bank->data = clips;
	bank->bytes *= channels;
	bank->clips = channels;
	bank->header = header;
}
