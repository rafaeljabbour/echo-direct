/* The Tests of the services (direct_try.c); direct_try(), which asks for one, is in direct.h */
#ifndef DIRECT_TRY_H
#define DIRECT_TRY_H
#include "direct_health.h"

void try_changed(use_id *old, int nold);    /* after a save, with the new settings loaded: what is not in OLD is tried */
int  try_waits(const use_id id);            /* its Test is under way or waits; tried_lock held */
#endif
