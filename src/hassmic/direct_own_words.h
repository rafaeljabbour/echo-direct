/* Every sentence that the Echo says by itself in direct mode, in English: the one place for them (direct_own.c says how they are spoken in another language).
 * OWN(key, sentence).  A sentence is whole, since other languages order and bend their words otherwise: none is put together from parts.  What only the
 * moment knows goes into a {place}, at most two different ones, whose names tell the translator what comes there (direct_own.c own_task).  No other { or },
 * and no %.  A changed sentence is translated anew by itself */
/* no answer from an AI: {name} is what the user calls it */
OWN(AI_REACH, "Sorry, I can't reach {name} right now.")
OWN(AI_CERT, "{name} shows a certificate that I can't check, so I didn't send it anything. My settings page says more.")
OWN(AI_KEY, "{name} doesn't accept its key. Please check it on my settings page.")
OWN(AI_CREDIT, "{name} has no credit left, or has reached its spending limit. Please check its billing page.")
OWN(AI_BUSY, "{name} is getting too many requests. Please try again in a minute.")
OWN(AI_MODEL, "{name} doesn't know the model I ask it for. Please check it on my settings page.")
OWN(AI_DOWN, "{name} is having trouble right now. Please try again later.")
OWN(AI_SLOW, "{name} took too long to answer. Please try again.")
OWN(AI_REFUSED, "{name} didn't take that request. My settings page says why.")
OWN(AI_ODD, "I didn't understand the answer from {name}.")
OWN(AI_ROOM, "{name} ran out of room before it had an answer. My settings page says what helps.")
OWN(AI_BROKE_OFF, "Sorry, the connection to {name} broke off.")
/* said after the answer of an AI that stood in for another one, and before what is wrong with that one: one of those above */
OWN(AI_INSTEAD, "This answer came from {name}.")
/* the same of the service that turns speech into words: it has no name, and where an article stands differs */
OWN(HEAR_REACH, "Sorry, I can't reach the speech recognition right now.")
OWN(HEAR_CERT, "The speech recognition shows a certificate that I can't check, so I didn't send it anything. My settings page says more.")
OWN(HEAR_KEY, "The speech recognition doesn't accept its key. Please check it on my settings page.")
OWN(HEAR_CREDIT, "The speech recognition has no credit left, or has reached its spending limit. Please check its billing page.")
OWN(HEAR_BUSY, "The speech recognition is getting too many requests. Please try again in a minute.")
OWN(HEAR_MODEL, "The speech recognition doesn't know the model I ask it for. Please check it on my settings page.")
OWN(HEAR_DOWN, "The speech recognition is having trouble right now. Please try again later.")
OWN(HEAR_SLOW, "The speech recognition took too long to answer. Please try again.")
OWN(HEAR_REFUSED, "The speech recognition didn't take that request. My settings page says why.")
OWN(HEAR_ODD, "I didn't understand the answer from the speech recognition.")
/* of any service */
OWN(CLOCK, "I don't know what time it is yet, and without it I can't connect safely. Please try again in a minute.")
/* said from kept sound, where no voice can say why there is no answer (direct_kept.c).  No place in them, and true whichever service it was: with one key for
 * everything the voice is the service that failed */
OWN(ALONE_REACH, "Sorry, I can't reach my AI services right now.")
OWN(ALONE_CREDIT, "My AI service has no credit left, or has reached its spending limit. Please check its billing page.")
OWN(ALONE_KEY, "My AI service doesn't accept its key. Please check it on my settings page.")
OWN(ALONE_OTHER, "Sorry, I can't answer right now. My settings page says why.")
/* an answer */
OWN(NO_HELP, "Sorry, I can't help with that.")
OWN(MORE, "There is more, but I stop here. Ask me to go on.")
OWN(HALF_DONE, "I started on that, but couldn't finish.")
/* a live conversation */
OWN(LIVE_ENDING, "Sorry, not now: the last conversation is still ending.")
OWN(LIVE_IN_CALL, "Sorry, not now: I'm in a call.")
OWN(LIVE_TAKEN, "Sorry, not now: the speaker is taken.")
/* what has a time */
OWN(TIMER_DONE, "Your {timer} timer is done.")
OWN(ALARM_NAME, "Your alarm: {alarm}.")
OWN(ALARM_MISSED, "Sorry, I missed your alarm at {time}. I was off then, or did not know the time.")
OWN(REMINDER, "Here's your reminder: {reminder}. Again: {reminder}.")
OWN(REMINDER_LATE, "Your reminder from {time}: {reminder}. Again: {reminder}.")
OWN(PLANNED, "You had planned for now: {request}")
OWN(PLANNED_LEFT, "I couldn't do all that you had planned for {time}: {request}")
/* told unasked, and on the phone.  "may have": the detector is mistaken now and then, and nothing checks it */
OWN(TWICE, "{message} Again: {message}")
OWN(SMOKE, "I may have heard a smoke or carbon monoxide alarm. Please check.")
OWN(GLASS, "I may have heard glass breaking. Please check.")
OWN(MOTION, "You asked me to tell you when something moves: I just noticed movement.")
/* on the phone alone: {names} is what the user called the alarm or the timer, or several, as in "pasta, 5 min" */
OWN(RANG_OUT, "It rang, and nobody stopped it: {names}.")
OWN(NOT_DONE, "I reminded you several times, and nobody said it is done: {reminder}.")
/* never said: what people say to it to end a ring, besides "stop" (direct_own.c own_ends).  Several, with commas between them */
OWN(RING_ENDS, "be quiet, quiet, silence, enough, off, turn it off, shut up, stop it, stop the timer, stop the alarm")
/* from another Echo */
OWN(FROM_ROOM, "From {room}: {message}")
OWN(FROM_HOME, "Announcement: {message}")
/* on the screen of an Echo Show, a word or two: the weather of a day, the calendar's title, and that there is nothing */
OWN(CARD_CLEAR, "Sunny")
OWN(CARD_CLOUDS, "Cloudy")
OWN(CARD_FOG, "Fog")
OWN(CARD_RAIN, "Rain")
OWN(CARD_SNOW, "Snow")
OWN(CARD_THUNDER, "Thunderstorm")
OWN(CARD_CALENDAR, "Calendar")
OWN(CARD_NOTHING, "Nothing there")
/* the line under its clock (direct_now.c) */
OWN(NOW_WAITS, "{project} waits for you")
OWN(NOW_WAIT, "{project} and {number} more wait for you")
OWN(NOW_WORKS, "{project} is working")
OWN(NOW_WORK, "{number} are working")
/* on the phone */
OWN(PHONE_RING, "Here I am! Your Echo is looking for this phone.")
OWN(PHONE_WORKS, "It works: your Echo can send messages to this phone.")
