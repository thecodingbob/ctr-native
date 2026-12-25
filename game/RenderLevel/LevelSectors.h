#ifndef CTR_LEVEL_SECTORS_H
#define CTR_LEVEL_SECTORS_H

#include "LevelFaces.h"
#include <platform/native_task.h>

struct LevelSurfaceResult
{
	u16 farthest;
	bool first, second, outside;
};

struct LevelSectorResult
{
	struct LevelSurfaceResult surface;
	struct LevelSurfaceResult faces[len(sDrawLevelOvr1PGridFaceIndices)];
	u16 depth[len(((struct QuadBlock *)0)->index)];
	u16 minimum;
	bool gridPrepared;
};

struct LevelSectorJob
{
	struct LevelSurfaceView view;
	size_t count;
	const struct LevelMesh *mesh;
	const struct LevVertex *vertices;
	MATRIX matrix;
	int threshold, bspThreshold;
	struct LevelSectorResult *results;
};

static inline s64 LevelSectors_Depth(const MATRIX *matrix, const SVec3 *v)
{
	const s16 *row = matrix->m[2];
	const s64 z = (s64)row[0] * v->x + (s64)row[1] * v->y + (s64)row[2] * v->z;
	return matrix->t[2] + (z >> 12);
}

static inline struct LevelSurfaceResult LevelSectors_Face(const struct LevelSurface *surface, int face,
                                                           const struct LevVertex *vertices, const u16 *indices,
                                                           const double *eye, const u16 *depth, bool both)
{
	const int *corners = sDrawLevelOvr1PGridFaceIndices[face];
	const SVec3 *anchor = &vertices[indices[corners[1]]].pos;
	struct LevelSurfaceResult result = {
		.first = both || LevelSurface_Front(surface->gridNormal[face][0], eye, anchor),
		.second = both || LevelSurface_Front(surface->gridNormal[face][1], eye, anchor),
	};
	for (int i = 0; i < 4; i++)
	{
		if (depth[corners[i]] > result.farthest)
		{
			result.farthest = depth[corners[i]];
		}
	}
	return result;
}

static inline u16 LevelSectors_GridDepth(s64 depth)
{
	return depth > 0 && depth <= UINT16_MAX ? (u16)depth : 0;
}

static inline bool LevelSectors_NeedsGrid(struct LevelSurfaceResult result, enum LevelRepeat repeat)
{
	return !result.outside && (!result.farthest || repeat == LEVEL_REPEAT_GRID ||
	                           (repeat != LEVEL_REPEAT_NONE && result.first != result.second));
}

static inline struct LevelSurfaceResult LevelSectors_Project(const struct LevelSectorJob *job, size_t number, struct LevelSectorResult *grid)
{
	const struct LevelSurface *surface = &job->mesh->surfaces[number];
	const struct LevelSurfaceView *view = &job->view;
	if (LevelSurface_Outside(surface, view))
	{
		return (struct LevelSurfaceResult){.outside = true};
	}

	const u16 *indices = job->mesh->indices[number];
	int farthest = 0;
	bool coarse = true;
	const bool detailed = grid && surface->directGrid;
	struct LevelSurfaceResult result = {0};
	u16 minimum = UINT16_MAX;
	for (int i = 0; i < 4; i++)
	{
		const s64 depth = LevelSectors_Depth(&job->matrix, &job->vertices[indices[i]].pos);
		if (detailed)
		{
			grid->depth[i] = LevelSectors_GridDepth(depth);
			if (grid->depth[i] < minimum) { minimum = grid->depth[i]; }
		}
		if (depth < job->threshold || depth <= 0)
		{
			if (!detailed) { return result; }
			coarse = false;
		}
		if (depth > farthest) { farthest = depth > UINT16_MAX ? UINT16_MAX : (int)depth; }
	}
	if (coarse)
	{
		const SVec3 *anchor = &job->vertices[indices[1]].pos;
		result.farthest = farthest;
		result.first = surface->doubleSided || LevelSurface_Front(surface->normal[0], view->eye, anchor);
		result.second = surface->doubleSided || LevelSurface_Front(surface->normal[1], view->eye, anchor);
	}
	if (!detailed) { return result; }
	// Extended draw distance keeps BSP grids beyond the rectangle LOD.
	grid->gridPrepared = minimum <= job->bspThreshold || LevelSectors_NeedsGrid(result, surface->repeat);
	if (!grid->gridPrepared) { return result; }
	grid->minimum = minimum;
	for (int i = 4; i < (int)len(grid->depth); i++)
	{
		const s64 depth = LevelSectors_Depth(&job->matrix, &job->vertices[indices[i]].pos);
		grid->depth[i] = LevelSectors_GridDepth(depth);
		if (grid->depth[i] < grid->minimum) { grid->minimum = grid->depth[i]; }
		if (!grid->minimum) { return result; }
	}
	for (int i = 0; i < (int)len(grid->faces); i++)
	{
		grid->faces[i] = LevelSectors_Face(surface, i, job->vertices, indices, view->eye, grid->depth, surface->doubleSided);
	}
	return result;
}

static void LevelSectors_Prepare(void *context)
{
	const struct LevelSectorJob *job = context;
	for (size_t number = 0; number < job->count; number++)
	{
		if (!job->mesh->animated[number])
		{
			struct LevelSectorResult *result = &job->results[number];
			result->surface = LevelSectors_Project(job, number, result);
		}
	}
}

static inline bool LevelSectors_Matches(const struct LevelSectorJob *job, const struct LevelSurfaceView *view,
                                        const MATRIX *matrix, int threshold)
{
	return job->threshold == threshold && job->matrix.t[2] == matrix->t[2] &&
	       !memcmp(job->matrix.m[2], matrix->m[2], sizeof(matrix->m[2])) &&
	       !memcmp(&job->view, view, sizeof(*view));
}

#endif
