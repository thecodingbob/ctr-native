#ifndef CTR_LEVEL_MESH_H
#define CTR_LEVEL_MESH_H

#include <common.h>
#include "LevelSurface.h"
#include <platform/graphics/native_level_faces.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Keep the source block number as the lookup key for visibility lists.
typedef u16 LevelBlockIndices[len(((struct QuadBlock *)0)->index)];

struct LevelMesh
{
	struct NativeLevelTexture pages[NATIVE_LEVEL_PAGES];
	LevelBlockIndices *indices;
	int *extendedFaces;
	const struct TrackSkyTable *areaTable;
	bool *animated;
	bool joinedFloors;
	struct LevelSurface *surfaces;
	struct LevelSurfaceView surfaceView;
#if defined(CTR_DIAGNOSTICS)
	unsigned surfaceDraws, gridDraws, surfaceCulls, tileGrids;
	unsigned orientedGrids, animatedGrids, animatedTextures, waterGrids;
	int animatedBlocks;
#endif
};

static inline void LevelMesh_Free(struct LevelMesh *mesh)
{
	free(mesh->indices);
	free(mesh->extendedFaces);
	free(mesh->animated);
	free(mesh->surfaces);
	*mesh = (struct LevelMesh){0};
}

static inline bool LevelMesh_MarkAnimation(const struct Level *level, const struct mesh_info *source, bool *animated)
{
	const bool scenery = (level->configFlags & 4) != 0;
	const int count = scenery ? level->numSCVert : level->numWaterVertices;
	if (count < 0 || (count && (scenery ? !level->ptrSCVert : !level->ptr_water)))
	{
		return false;
	}
	for (int i = 0; i < count; i++)
	{
		const struct LevVertex *vertex = scenery ? level->ptrSCVert[i].v : level->ptr_water[i].v;
		uintptr_t offset = (uintptr_t)vertex - (uintptr_t)source->ptrVertexArray;
		size_t index = offset / sizeof(*vertex);
		if (!vertex || offset % sizeof(*vertex) || index >= (size_t)source->numVertex)
		{
			return false;
		}
		animated[index] = true;
	}
	return true;
}

// Trigger grids may be rotated or offset slightly on a slope. Compare all
// nine points relative to the center, allowing for rounding and tilt.
static inline bool LevelMesh_IsPadOverlay(const struct LevVertex *vertices, const u16 *pad, const u16 *trigger)
{
	enum { CENTER = 6, MAX_SHIFT = 4, ROUNDING = 1, MAX_TILT = 5 };
	const SVec3 *p = &vertices[pad[CENTER]].pos;
	const SVec3 *t = &vertices[trigger[CENTER]].pos;
	const int dx = t->x - p->x, dy = t->y - p->y, dz = t->z - p->z;
	if (abs(dx) > MAX_SHIFT || abs(dz) > MAX_SHIFT)
	{
		return false;
	}

	bool matched[len(((struct QuadBlock *)0)->index)] = {0};
	for (size_t i = 0; i < len(matched); i++)
	{
		const SVec3 *a = &vertices[pad[i]].pos;
		size_t j = 0;
		for (; j < len(matched); j++)
		{
			const SVec3 *b = &vertices[trigger[j]].pos;
			if (!matched[j] && abs(b->x - a->x - dx) <= ROUNDING &&
			    abs(b->z - a->z - dz) <= ROUNDING && abs(b->y - a->y - dy) <= MAX_TILT)
			{
				matched[j] = true;
				break;
			}
		}
		if (j == len(matched))
		{
			return false;
		}
	}
	return true;
}

// Keep the pad at its true depth against karts. Include road blocks sharing
// an edge because the road can extend slightly above the pad at that edge.
static inline void LevelMesh_MarkPadGround(struct LevelMesh *mesh, const struct mesh_info *source, const struct LevelSurface *pad)
{
	for (int k = 0; k < source->numQuadBlock; k++)
	{
		const struct QuadBlock *block = &source->ptrQuadBlockArray[k];
		if ((s8)block->draw_order_low <= 0 || mesh->animated[k] || (block->quadFlags & (QUADBLOCK_FLAG_TRIGGER | QUADBLOCK_FLAG_COLLISION_SURFACE)))
		{
			continue;
		}
		struct LevelSurface *road = &mesh->surfaces[k];
		if (!road->turboPad && road->bounds[0][0] <= pad->bounds[1][0] && road->bounds[1][0] >= pad->bounds[0][0] &&
		    road->bounds[0][2] <= pad->bounds[1][2] && road->bounds[1][2] >= pad->bounds[0][2] &&
		    road->bounds[0][1] <= pad->bounds[1][1] && road->bounds[1][1] >= pad->bounds[0][1])
		{
			road->behindOverlay = true;
		}
	}
}

static inline void LevelMesh_FindPads(struct LevelMesh *mesh, const struct mesh_info *source, const struct Level *level)
{
	// Hub warp pads are instances. Their origin can sit on a shared floor corner.
	for (u32 i = 0; i < level->numInstances; i++)
	{
		const struct InstDef *def = &level->ptrInstDefs[i];
		if (def->modelID == STATIC_WARPPAD)
		{
			const SVec3 p = def->pos;
			const struct LevelSurface origin = {.bounds = {{p.x, p.y, p.z}, {p.x, p.y, p.z}}};
			LevelMesh_MarkPadGround(mesh, source, &origin);
		}
	}
	for (int i = 0; i < source->numQuadBlock; i++)
	{
		const struct QuadBlock *trigger = &source->ptrQuadBlockArray[i];
		if (!(trigger->quadFlags & QUADBLOCK_FLAG_TRIGGER) || !(trigger->terrain_type & COLL_STEP_TRIGGER_TURBO_PAD_MASK) || mesh->animated[i])
		{
			continue;
		}
		for (int k = 0; k < source->numQuadBlock; k++)
		{
			const struct QuadBlock *pad = &source->ptrQuadBlockArray[k];
			// A visible pad can itself be driveable ground (Cortex Castle).
			if (!mesh->animated[k] && !(pad->quadFlags & (QUADBLOCK_FLAG_TRIGGER | QUADBLOCK_FLAG_COLLISION_SURFACE)) &&
			    LevelMesh_IsPadOverlay(source->ptrVertexArray, pad->index, trigger->index))
			{
				// Sewer Speedway gives the pad and road the same positive order.
				mesh->surfaces[k].turboPad = true;
				mesh->surfaces[k].behindOverlay = false;
				LevelMesh_MarkPadGround(mesh, source, &mesh->surfaces[k]);
				break;
			}
		}
	}
}

// A sign can have neutral order when its supporting wall carries the
// positive order. Require a common plane and a strict inset on both axes.
static inline void LevelMesh_FindWallOverlays(struct LevelMesh *mesh, const struct mesh_info *source)
{
	for (int i = 0; i < source->numQuadBlock; i++)
	{
		const struct QuadBlock *block = &source->ptrQuadBlockArray[i];
		const int order = (s8)block->draw_order_low;
		if (mesh->animated[i] || order <= 0 || (block->draw_order_low & QUADBLOCK_DRAW_ORDER_LOW_DOUBLE_SIDED) ||
		    block->draw_order_high != order * 0x01010101u)
		{
			continue;
		}
		struct LevelSurface *wall = &mesh->surfaces[i];
		const int axis = wall->bounds[0][0] == wall->bounds[1][0] ? 0 : 2;
		const int width = 2 - axis;
		const int plane = wall->bounds[0][axis];
		if (wall->bounds[1][axis] != plane)
		{
			continue;
		}
		for (int j = 0; j < source->numQuadBlock; j++)
		{
			const struct LevelSurface *sign = &mesh->surfaces[j];
			if (sign->bounds[0][axis] != plane || sign->bounds[1][axis] != plane || mesh->animated[j])
			{
				continue;
			}
			const struct QuadBlock *panel = &source->ptrQuadBlockArray[j];
			if (!(s8)panel->draw_order_low && !panel->draw_order_high &&
			    sign->bounds[0][width] < sign->bounds[1][width] && sign->bounds[0][1] < sign->bounds[1][1] &&
			    wall->bounds[0][width] < sign->bounds[0][width] && wall->bounds[1][width] > sign->bounds[1][width] &&
			    wall->bounds[0][1] < sign->bounds[0][1] && wall->bounds[1][1] > sign->bounds[1][1])
			{
				wall->behindOverlay = true;
				break;
			}
		}
	}
}

static const int levelMeshEdges[][3] = {{0, 4, 1}, {2, 8, 3}, {0, 5, 2}, {1, 7, 3}};

static inline bool LevelMesh_WallShape(const struct LevelSurface *surface, const struct QuadBlock *block)
{
	if (block->quadFlags & (QUADBLOCK_FLAG_GROUND | QUADBLOCK_FLAG_TRIGGER | QUADBLOCK_FLAG_KILL_PLANE |
	                        QUADBLOCK_FLAG_DOOR | QUADBLOCK_FLAG_NO_COLLISION_RESPONSE))
	{
		return false;
	}
	// A curved wall can straddle 45 degrees. Require one steep triangle
	// and reject any triangle at or below 30 degrees from horizontal.
	bool steep = false;
	for (size_t t = 0; t < len(surface->normal); t++)
	{
		const float *n = surface->normal[t];
		const float horizontal = n[0] * n[0] + n[2] * n[2];
		const float vertical = n[1] * n[1];
		if (3 * horizontal <= vertical)
		{
			return false;
		}
		steep |= horizontal > vertical;
	}
	return steep;
}

// A tunnel can continue above its collision wall. Only extend across a
// shared upright edge, never through a chain of decorative panels.
static inline void LevelMesh_FindStructuralWalls(struct LevelMesh *mesh, const struct mesh_info *source)
{
	struct WallEdge { u16 low, high; };
	struct WallEdge *edges = calloc(source->numVertex, sizeof(*edges));
	for (int pass = 0; pass < 2; pass++)
	{
		for (int i = 0; i < source->numQuadBlock; i++)
		{
			const struct QuadBlock *block = &source->ptrQuadBlockArray[i];
			const bool solid = (block->quadFlags & QUADBLOCK_FLAG_COLLISION_SURFACE) != 0;
			struct LevelSurface *surface = &mesh->surfaces[i];
			if (solid != (pass == 0) || mesh->animated[i] || !LevelMesh_WallShape(surface, block))
			{
				continue;
			}
			surface->structuralWall = solid;
			if (!edges)
			{
				continue;
			}
			for (size_t j = 0; j < len(levelMeshEdges); j++)
			{
				const int *edge = levelMeshEdges[j];
				const u16 a = block->index[edge[0]], b = block->index[edge[2]];
				const SVec3 p = source->ptrVertexArray[a].pos, q = source->ptrVertexArray[b].pos;
				if (abs(q.y - p.y) <= abs(q.x - p.x) || abs(q.y - p.y) <= abs(q.z - p.z))
				{
					continue;
				}
				struct WallEdge *match = &edges[block->index[edge[1]]];
				const u16 low = p.y < q.y ? a : b, high = p.y < q.y ? b : a;
				if (solid)
				{
					*match = (struct WallEdge){low, high};
				}
				else if (match->low == low && match->high == high)
				{
					surface->structuralWall = true;
					break;
				}
			}
		}
	}
	free(edges);
}

static inline bool LevelMesh_FlatGround(const struct LevelMesh *mesh, const struct mesh_info *source, int i)
{
	const struct LevelSurface *surface = &mesh->surfaces[i];
	return !mesh->animated[i] && (source->ptrQuadBlockArray[i].quadFlags & QUADBLOCK_FLAG_GROUND) &&
	       surface->bounds[0][1] == surface->bounds[1][1];
}

// A fine edge can span half a neighbouring block's edge. Project its extra
// vertex onto that segment to prevent coplanar overlap or a gap at the junction.
static inline bool LevelMesh_AlignEdge(const struct LevVertex *original, struct LevVertex *vertices,
                                       const u16 *indices, const int *edge, u16 neighborCenter)
{
	const SVec3 p = original[indices[edge[0]]].pos, q = original[indices[edge[2]]].pos;
	const SVec3 c = original[indices[6]].pos, d = original[neighborCenter].pos;
	const double dx = q.x - p.x, dz = q.z - p.z;
	// Only join blocks on opposite sides of the common edge.
	if (((c.x - p.x) * dz - (c.z - p.z) * dx) * ((d.x - p.x) * dz - (d.z - p.z) * dx) >= 0)
	{
		return false;
	}
	const u16 mid = indices[edge[1]];
	const SVec3 m = original[mid].pos;
	const double length2 = dx * dx + dz * dz;
	const double dot = (m.x - p.x) * dx + (m.z - p.z) * dz;
	if (dot <= 0 || dot >= length2)
	{
		return false;
	}
	const int x = lround(p.x + dx * dot / length2);
	const int z = lround(p.z + dz * dot / length2);
	if (x == m.x && z == m.z)
	{
		return false;
	}
	vertices[mid].pos.x = x;
	vertices[mid].pos.z = z;
	return true;
}

static inline void LevelMesh_JoinFloorEdges(struct LevelMesh *mesh, const struct mesh_info *source, struct LevVertex *vertices)
{
	// Index undirected half-edges by their smaller vertex ID once at upload.
	struct HalfEdge
	{
		int next;
		u16 end, center;
	};
	enum { halvesPerBlock = 2 * len(levelMeshEdges) };
	int *heads = calloc(source->numVertex, sizeof(*heads));
	struct HalfEdge *edges = malloc(source->numQuadBlock * halvesPerBlock * sizeof(*edges));
	if (!heads || !edges)
	{
		free(heads);
		free(edges);
		return;
	}
	int count = 0;
	for (int i = 0; i < source->numQuadBlock; i++)
	{
		if (!LevelMesh_FlatGround(mesh, source, i))
		{
			continue;
		}
		const u16 *indices = mesh->indices[i];
		for (size_t j = 0; j < len(levelMeshEdges); j++)
		{
			const int *edge = levelMeshEdges[j];
			const u16 a = indices[edge[1]];
			for (int k = 0; k <= 2; k += 2)
			{
				const u16 b = indices[edge[k]];
				const u16 start = a < b ? a : b;
				edges[count] = (struct HalfEdge){heads[start], a < b ? b : a, indices[6]};
				heads[start] = ++count;
			}
		}
	}
	for (int i = 0; i < source->numQuadBlock; i++)
	{
		if (!LevelMesh_FlatGround(mesh, source, i))
		{
			continue;
		}
		const u16 *indices = mesh->indices[i];
		for (size_t j = 0; j < len(levelMeshEdges); j++)
		{
			const int *edge = levelMeshEdges[j];
			const u16 a = indices[edge[0]], b = indices[edge[2]];
			for (int n = heads[a < b ? a : b]; n; n = edges[n - 1].next)
			{
				const struct HalfEdge *half = &edges[n - 1];
				if (half->end == (a < b ? b : a) &&
				    LevelMesh_AlignEdge(source->ptrVertexArray, vertices, indices, edge, half->center))
				{
					mesh->joinedFloors = true;
					break;
				}
			}
		}
	}
	free(edges);
	free(heads);
}

static inline bool LevelMesh_MatchingEdge(const struct LevVertex *vertices, const u16 *ramp, const int *a,
                                          const u16 *floor, const int *b, bool reverse)
{
	for (int k = 0; k < 3; k++)
	{
		const SVec3 p = vertices[ramp[a[k]]].pos;
		const SVec3 q = vertices[floor[b[reverse ? 2 - k : k]]].pos;
		if (p.y + 1 != q.y || abs(p.x - q.x) > 1 || abs(p.z - q.z) > 1)
		{
			return false;
		}
	}
	return true;
}

// The dark backing of a hub ramp can end one unit below the adjoining floor.
// Match the complete edge, including its subdivision point, in the render copy.
static inline void LevelMesh_JoinHubFloors(struct LevelMesh *mesh, const struct mesh_info *source, struct LevVertex *vertices)
{
	for (int i = 0; i < source->numQuadBlock; i++)
	{
		const struct QuadBlock *ramp = &source->ptrQuadBlockArray[i];
		if (mesh->animated[i] || !(ramp->quadFlags & QUADBLOCK_FLAG_GROUND) ||
		    mesh->surfaces[i].bounds[0][1] == mesh->surfaces[i].bounds[1][1] ||
		    !(ramp->draw_order_low & QUADBLOCK_DRAW_ORDER_LOW_DOUBLE_SIDED) || (s8)ramp->draw_order_low <= 0)
		{
			continue;
		}
		const int height = mesh->surfaces[i].bounds[0][1] + 1;
		for (int j = 0; j < source->numQuadBlock; j++)
		{
			const struct QuadBlock *floor = &source->ptrQuadBlockArray[j];
			const struct LevelSurface *surface = &mesh->surfaces[j];
			if (mesh->animated[j] || !(floor->quadFlags & QUADBLOCK_FLAG_GROUND) || (s8)floor->draw_order_low ||
			    surface->bounds[0][1] != height || surface->bounds[1][1] != height)
			{
				continue;
			}
			for (size_t a = 0; a < len(levelMeshEdges); a++)
			{
				const u16 *r = ramp->index;
				if (source->ptrVertexArray[r[levelMeshEdges[a][1]]].pos.y != height - 1)
				{
					continue;
				}
				for (size_t b = 0; b < len(levelMeshEdges); b++)
				{
					const u16 *f = floor->index;
					if (!LevelMesh_MatchingEdge(source->ptrVertexArray, r, levelMeshEdges[a], f, levelMeshEdges[b], false) &&
					    !LevelMesh_MatchingEdge(source->ptrVertexArray, r, levelMeshEdges[a], f, levelMeshEdges[b], true))
					{
						continue;
					}
					for (int k = 0; k < 3; k++)
					{
						vertices[r[levelMeshEdges[a][k]]].pos.y = height;
					}
					mesh->joinedFloors = true;
				}
			}
		}
	}
}

static inline bool LevelMesh_Build(struct LevelMesh *mesh, const struct Level *level, const struct mesh_info *source)
{
	if ((level->numInstances && !level->ptrInstDefs) || !source->ptrVertexArray || !source->ptrQuadBlockArray ||
	    source->numVertex <= 0 || source->numQuadBlock <= 0 ||
	    (size_t)source->numVertex > INT_MAX / sizeof(struct LevVertex) ||
	    (size_t)source->numQuadBlock > INT_MAX / sizeof(struct QuadBlock))
	{
		return false;
	}
	bool *animated = calloc(source->numVertex, sizeof(*animated));
	if (!animated || !LevelMesh_MarkAnimation(level, source, animated))
	{
		free(animated);
		return false;
	}
	struct LevelMesh result = {0};
	result.indices = malloc(source->numQuadBlock * sizeof(*result.indices));
	result.animated = calloc(source->numQuadBlock, sizeof(*result.animated));
	result.surfaces = calloc(source->numQuadBlock, sizeof(*result.surfaces));
	bool valid = result.indices && result.animated && result.surfaces;
	for (int i = 0; valid && i < source->numQuadBlock; i++)
	{
		const struct QuadBlock *block = &source->ptrQuadBlockArray[i];
		for (size_t j = 0; j < len(block->index); j++)
		{
			u16 index = block->index[j];
			if (index >= source->numVertex)
			{
				valid = false;
				break;
			}
			result.indices[i][j] = index;
			result.animated[i] |= animated[index];
		}
#if defined(CTR_DIAGNOSTICS)
		result.animatedBlocks += result.animated[i];
#endif
		result.surfaces[i].doubleSided = (s32)block->draw_order_low < 0;
		if (valid && !result.animated[i])
		{
			LevelSurface_Build(&result.surfaces[i], source->ptrVertexArray, result.indices[i]);
		}
	}
	free(animated);
	if (!valid)
	{
		LevelMesh_Free(&result);
		return false;
	}
	LevelMesh_FindPads(&result, source, level);

	LevelMesh_FindWallOverlays(&result, source);
	LevelMesh_FindStructuralWalls(&result, source);
	*mesh = result;
	return true;
}

#endif
