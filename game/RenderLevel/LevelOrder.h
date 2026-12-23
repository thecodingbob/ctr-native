#pragma once

#include <platform/graphics/native_order.h>
#include <platform/graphics/native_level_faces.h>

// The extended visibility union admits geometry hidden from the current camera.
// Keep its depth order, but let the camera's own surfaces occlude it.
struct LevelOrder
{
	const int *visible;
	size_t words;
	u32 slots[SCENE_VIEW_WORDS];
};

static struct LevelOrder levelOrder[len(((struct GameTracker *)0)->pushBuffer)];

static inline void LevelOrder_Begin(unsigned view, const int *visible, size_t blocks)
{
	struct LevelOrder *order = &levelOrder[view];
	order->visible = sceneOrder.root ? visible : NULL;
	if (order->visible)
	{
		order->words = (blocks + 31) / 32;
		SceneOrder_Clear(order->slots, len(order->slots));
	}
}

static inline bool LevelOrder_Extended(const struct QuadBlock *block)
{
	const struct LevelOrder *order = &levelOrder[nativeLevelFaces.currentView];
	if (!order->visible || !block)
	{
		return false;
	}
	// Visibility words use the same MSB-first block IDs as the BSP reader.
	const u16 id = block->blockID;
	return (id >> 5) < order->words && !((u32)order->visible[id >> 5] & (0x80000000u >> (id & 31)));
}

// Extended visibility can expose the outside of a one-sided tunnel.
static inline bool LevelOrder_Exterior(const struct QuadBlock *block)
{
	return LevelOrder_Extended(block) && !(block->quadFlags & QUADBLOCK_FLAG_GROUND);
}

static inline u32 *LevelOrder_Slot(struct PushBuffer *pb, const struct QuadBlock *block, int depth)
{
	struct LevelOrder *order = &levelOrder[nativeLevelFaces.currentView];
	if ((unsigned)depth < len(order->slots) && LevelOrder_Extended(block))
	{
		return &order->slots[depth];
	}
	return &pb->ptrOT[depth];
}

static inline void LevelOrder_End(unsigned view, u32 *ot, unsigned starDepth)
{
	struct LevelOrder *order = &levelOrder[view];
	if (order->visible)
	{
		// Stars are already queued. DrawSky will prepend at the farthest slot.
		const unsigned back = starDepth && starDepth < SCENE_VIEW_WORDS ? starDepth - 1 : SCENE_VIEW_WORDS - 1;
		SceneOrder_PrependSlots(&ot[back], order->slots, len(order->slots));
		order->visible = NULL;
	}
}
