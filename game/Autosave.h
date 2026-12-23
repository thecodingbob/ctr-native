#ifndef AUTOSAVE_H
#define AUTOSAVE_H

// Defer the save until the hub finishes loading.
void Autosave_EnterHub(void);
// Return false to show the usual cup save prompt.
bool Autosave_CupProgress(bool newArena);
bool Autosave_IsWriting(void);
void Autosave_Update(struct GameTracker *gGT);
void Autosave_DrawNotice(struct GameTracker *gGT);

#endif
