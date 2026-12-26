#pragma once

// A packed rejection is only provisional. The precise camera and subdivision
// positions can put a corner back inside the viewport, especially near the lens.
static bool DrawLevelOvr1P_IsOffscreen(const struct DrawLevelOvr1PScratchVertex *projected, const int *indices, int count,
                                       const struct NativeQuadPoint *clipped)
{
	const u32 window = DrawLevelOvr1P_Scratch()->clipWindowPacked;
	u32 packedAnd = UINT32_MAX;
	u32 packedSubOr = 0;
	for (int i = 0; i < count; i++)
	{
		const u32 xy = CTR_ReadU32LE(projected[indices[i]].posScreen);
		packedAnd &= xy;
		packedSubOr |= xy - window;
	}

	const u32 reject = ~packedSubOr | packedAnd;
	if ((s32)reject >= 0 && (s16)reject >= 0)
	{
		return false;
	}
	if (!NativeProjection_Enabled())
	{
		return true;
	}

	const int width = (u16)window;
	const int height = window >> 16;
	bool left = true, right = true, top = true, bottom = true;
	for (int i = 0; i < count; i++)
	{
		const s16 *xy = projected[indices[i]].posScreen;
		NativeProjectionVertex v;
		if (NATIVE_PGXP_ACTIVE())
		{
			if (!NativePgxp_Lookup(xy, CTR_ReadU32LE(xy), &v))
			{
				v = (NativeProjectionVertex){xy[0], xy[1], 0, 0};
			}
		}
		else if (clipped)
		{
			v = (NativeProjectionVertex){clipped[i].x, clipped[i].y, clipped[i].w, 0};
		}
		else
		{
			v = LevelScreen_Read(xy);
		}
		// A saturated projection cannot bound the edge after near clipping.
		if (!clipped && v.w <= 0 && projected[indices[i]].depth < DrawLevelOvr1P_Scratch()->depthClipThreshold)
		{
			return false;
		}
		left &= v.x < 0;
		right &= v.x >= width;
		top &= v.y < 0;
		bottom &= v.y >= height;
	}
	return left || right || top || bottom;
}
