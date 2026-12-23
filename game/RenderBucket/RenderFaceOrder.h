#pragma once

#include <common.h>
#include <stdlib.h>
#include <platform/graphics/native_order.h>
#include <platform/graphics/native_model_stream.h>

// The OT selects the high bits of AVSZ3. The next seven distinguish
// consecutive vertex-depth sums (one step is FP_ONE / 3).
enum { FACE_OT_SHIFT = 17, FACE_FINE_BITS = 7, FACE_FINE_COUNT = 1 << FACE_FINE_BITS };

static inline int RenderFaceOrder_Average(int sum)
{
	return sum * (FP_ONE / 3);
}

static inline unsigned RenderFaceOrder_FineDepth(u32 depth)
{
	return (depth >> (FACE_OT_SHIFT - FACE_FINE_BITS)) & (FACE_FINE_COUNT - 1);
}

struct RenderFaceLink
{
	u32 *slot, *prim;
	size_t next;
};

struct RenderFaceOrder
{
	struct RenderFaceLink *links;
	size_t count, capacity;
	size_t first[FACE_FINE_COUNT], last[FACE_FINE_COUNT];
};

static inline void RenderFaceOrder_Queue(struct RenderFaceOrder *order, u32 *slot, u32 *prim, u32 depth)
{
	if (order->count == order->capacity)
	{
		size_t capacity = order->capacity ? order->capacity * 2 : FACE_FINE_COUNT;
		struct RenderFaceLink *links = realloc(order->links, capacity * sizeof(*links));
		if (!links)
		{
			abort();
		}
		order->links = links;
		order->capacity = capacity;
	}
	const unsigned bin = RenderFaceOrder_FineDepth(depth);
	order->links[order->count++] = (struct RenderFaceLink){.slot = slot, .prim = prim};
	if (order->first[bin])
	{
		order->links[order->last[bin] - 1].next = order->count;
	}
	else
	{
		order->first[bin] = order->count;
	}
	order->last[bin] = order->count;
}

static inline void RenderFaceOrder_Link(u32 *slot, u32 *prim, unsigned bin)
{
	if (sceneOrder.root)
	{
		SceneOrder_InsertByDepth(slot, prim, bin);
	}
	else
	{
		AddPrim(slot, prim);
	}
}

// The shader clamps close vertices to the same depth. Use the guarded
// lower bound of the model OT to keep fine ordering for the whole model.
static inline bool RenderFaceOrder_CanUseDepth(int firstSlot, float scale)
{
	return firstSlot * ((1 << FACE_OT_SHIFT) / FP_ONE) * scale > NATIVE_DEPTH_NEAR;
}

// Wheel sprites are inserted after the model. Keep the kart's opaque faces
// in the same sorted chain so a nearer fender can still cover the wheel.
static inline bool RenderFaceOrder_InterleaveWheels(const struct Instance *inst)
{
	if (!inst->thread)
	{
		return false;
	}
	const int bucket = inst->thread->flags & 0xff;
	return bucket == PLAYER || bucket == ROBOT;
}

// Once the wheels have split the sorted chain, batch depth-writing faces
// within each segment. Keep the order of blended faces and never cross a sprite.
static inline void RenderFaceOrder_GroupOpaque(u32 *slot, int firstSlot)
{
	u32 *opaque = slot;
	while (*slot)
	{
		const u32 index = *slot;
		struct SceneEntry *entry = &sceneOrder.entries[index - 1];
		const struct NativeModelCommand *cmd = (const struct NativeModelCommand *)entry->command;
		if (entry->rangeEnd || cmd->link != NativeCommand_Header(NATIVE_MODEL_WORDS) ||
		    (cmd->code & ~(NATIVE_MODEL_BLEND | NATIVE_MODEL_TEXTURE)) != NATIVE_MODEL_TRI)
		{
			slot = opaque = &entry->previous;
			continue;
		}
		const struct NativeModelTriangle *triangle = NativeModels_Get(cmd);
		const struct NativeModelStream *stream = &nativeModels[(cmd->index[2] & (NATIVE_MODEL_SAMPLE >> 16)) != 0];
		if (!triangle || !triangle->transform || triangle->transform > stream->transformCount ||
		    !RenderFaceOrder_CanUseDepth(firstSlot, stream->transforms[triangle->transform - 1].lens[3]))
		{
			slot = opaque = &entry->previous;
			continue;
		}
		if (cmd->code & NATIVE_MODEL_BLEND)
		{
			slot = &entry->previous;
			continue;
		}
		if (opaque != slot)
		{
			*slot = entry->previous;
			entry->previous = *opaque;
			*opaque = index;
		}
		else
		{
			slot = &entry->previous;
		}
		opaque = &entry->previous;
	}
}

// Submit near to far so sorted faces prepend in constant time.
static inline void RenderFaceOrder_Flush(struct RenderFaceOrder *order)
{
	for (unsigned bin = 0; bin < FACE_FINE_COUNT; bin++)
	{
		for (size_t i = order->first[bin]; i; i = order->links[i - 1].next)
		{
			const struct RenderFaceLink *link = &order->links[i - 1];
			RenderFaceOrder_Link(link->slot, link->prim, bin);
		}
		order->first[bin] = 0;
	}
	order->count = 0;
}

static inline void RenderFaceOrder_Release(struct RenderFaceOrder *order)
{
	free(order->links);
	*order = (struct RenderFaceOrder){0};
}
