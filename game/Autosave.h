#ifndef AUTOSAVE_H
#define AUTOSAVE_H

// Saves progress to the memory card without a menu and tells the player about it. The
// profile menu owns what is written; this owns when.

// The adventure is saved once the hub has loaded, if there is anything new to save.
void Autosave_EnterHub(void);
// Saves a cup won outside Adventure. False when the player has to be asked instead.
bool Autosave_CupProgress(bool newArena);
// Runs on every tick that also runs the memory card.
void Autosave_Update(struct GameTracker *gGT);
void Autosave_DrawNotice(struct GameTracker *gGT);

#endif
