/* The weather, from open-meteo.com: free and without a key (direct_weather.c) */
#ifndef DIRECT_WEATHER_H
#define DIRECT_WEATHER_H
#include "direct_call.h"
/* The tool get_weather (direct_tools.c); onto a screen it goes as a card.  Any thread, no lock held; it waits for the network */
tool_fn get_weather;
#endif
