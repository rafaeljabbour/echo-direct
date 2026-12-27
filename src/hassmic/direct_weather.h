/* The weather, from open-meteo.com: free and without a key (direct_weather.c) */
#ifndef DIRECT_WEATHER_H
#define DIRECT_WEATHER_H
#include "direct_buf.h"
#include "direct_limit.h"
#include "json.h"
/* The tool get_weather (direct_tools.c): the arguments ARGS of A, HOME: where the Echo is, "" unknown.  What came of it goes into B as JSON, and onto a screen as a card.
 * Any thread, no lock held; it waits for the network, L at most */
void get_weather(const struct json *a, int args, const char *home, const struct limit *l, struct buf *b);
#endif
