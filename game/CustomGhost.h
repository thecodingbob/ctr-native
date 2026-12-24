#ifndef CTR_CUSTOM_GHOST_H
#define CTR_CUSTOM_GHOST_H

#include <platform/custom-tracks/native_track_records.h>

// Snapshot for one visit to the ghost menu. Missing files leave gaps on disk,
// while the menu presents occupied rows followed by one empty row.
struct CustomGhostSlots
{
	struct NativeTrackRecordKey key;
	int levelID;
	int count;
	int slot[SELECT_PROFILE_GHOST_SLOT_COUNT];
	struct GhostProfile profiles[SELECT_PROFILE_GHOST_SLOT_COUNT];
	uint64_t characters[SELECT_PROFILE_GHOST_SLOT_COUNT];
};

bool GAMEPROG_ListCustomGhosts(struct CustomGhostSlots *list, int levelID, bool saving);
bool GAMEPROG_CustomLoadGhost(const struct CustomGhostSlots *list, int row, struct GhostHeader *ghost);
bool GAMEPROG_CustomSaveGhost(const struct CustomGhostSlots *list, int row, const struct GhostHeader *ghost);
int SelectProfile_PreviewCustomGhosts(int levelID);

#endif
