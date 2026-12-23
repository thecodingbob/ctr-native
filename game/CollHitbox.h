#pragma once

#include <common.h>
#include <string.h>

static inline u8 Coll_BspHitboxClass(const struct BSP *bsp)
{
	// NOTE(aalhendi): Retail reads the hitbox kind with lbu +0x1, not BSP.id.
	return (u8)(bsp->flag >> 8);
}

static inline bool Coll_SameHitbox(const struct BSP *a, const struct BSP *b)
{
	// Custom tracks can copy a pickup into several BSP leaves. Each copy
	// would otherwise consume another iteration of the same movement step.
	return a == b ||
	       (Coll_BspHitboxClass(a) == BSP_HITBOX_CLASS_TOUCH &&
	        a->data.hitbox.instDef != NULL && a->data.hitbox.instDef == b->data.hitbox.instDef &&
	        memcmp(a, b, sizeof(*a)) == 0);
}
