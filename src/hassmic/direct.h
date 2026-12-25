/* Direct mode: the Echo answers with cloud (or local) AI services by itself.  See proto_direct.c, docs/direct.md. */
#ifndef DIRECT_H
#define DIRECT_H
void direct_start(void);        /* -P direct, once the settings are loaded; no lock held */
#endif
