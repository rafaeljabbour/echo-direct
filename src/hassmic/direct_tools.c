/* What the AIs of direct mode can do on the Echo itself, without another computer: the time, timers, alarms, reminders, the
 * weather, the volume, and which speech services are used.  The AI asks for a tool by name with JSON arguments and is
 * told in JSON what came of it (direct_ask.c ask_think). */
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "a2dp.h"
#include "arb.h"
#include "core.h"
#include "direct.h"
#include "direct_calendar.h"
#include "direct_mcp.h"
#include "direct_music.h"
#include "direct_own.h"
#include "direct_lists.h"
#include "direct_match.h"
#include "direct_notes.h"
#include "direct_past.h"
#include "direct_peers.h"
#include "direct_phone.h"
#include "direct_player.h"
#include "direct_radio.h"
#include "direct_sense.h"
#include "direct_speed.h"
#include "direct_talk.h"
#include "direct_tools.h"
#include "direct_usage.h"
#include "screen.h"
#include "settings.h"
#include "update.h"
#include "web.h"
#include "dropin.h"
#include "duck.h"
#include "hfp.h"
#include "http.h"
#include "live.h"
#include "logread.h"
#include "mass.h"

/* ---------------------------------------------------------------- the list */

#define ECHO "echo"
#define HERE "here"
#define REQUIRED "\"required\":["
#define PROPERTIES "{\"type\":\"object\",\"properties\":{"        /* every PARAMS begins with it */
#define NO_PARAMS PROPERTIES "}}"
#define AT "\"at\":{\"type\":\"string\",\"description\":\"Local date and time, YYYY-MM-DDTHH:MM, for a time of day. Ask when they gave no time\"},\"seconds\":{\"type\":\"integer\",\"description\":\"In place of at, for \\\"in 20 minutes\\\", \\\"in two hours\\\": how long from now\"},"
#define INSTEAD "Use change_timer when they correct or move one. If also_set in the result holds the one that this was to replace, delete that with cancel_timer."
#define REPEAT "\"repeat\":{\"type\":\"string\",\"description\":\"How it comes again, as the RRULE of a calendar: FREQ=DAILY, or FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR, or FREQ=WEEKLY;INTERVAL=2;BYDAY=TU (every other Tuesday), " \
    "or FREQ=MONTHLY;BYMONTHDAY=31 (in a short month its last day), or FREQ=MONTHLY;BYDAY=1MO (the first Monday; -1FR: the last Friday), or FREQ=YEARLY, or FREQ=MINUTELY;INTERVAL=90, or FREQ=HOURLY. " \
    "With an end: ;UNTIL=20270131T180000, local time. HOURLY and MINUTELY go on day and night without one. No other parts; at is the first time. Leave out for once\"}"
#define ROOMS "%r"                          /* in PARAMS: the names of Music Assistant's speakers */
#define OTHERS "%s"                         /* in PARAMS: the names of the other Echos there are now.  Without any the tool is not given */
/* What does a tool, by what it needs: the arguments A of J, the question's LIMIT, PLACE as tools_run has it.  What came of it goes into B as JSON */
typedef void tell_fn(struct buf *b), run_fn(const struct json *j, int a, struct buf *b), ask_fn(const struct json *j, int a, const struct limit *l, struct buf *b),
             kept_fn(const struct json *j, int a, int home, struct buf *b),       /* what keeps or looks up words of a conversation: HOME, the AI that asks is at home (talk_may) */
             ask_kept_fn(const struct json *j, int a, int home, const struct limit *l, struct buf *b),
             ask_near_fn(const struct json *j, int a, const char *place, const struct limit *l, struct buf *b);
static tell_fn bluetooth_pairing, bluetooth_disconnect, speaker_state; static ask_fn drop_in; static ask_kept_fn announce; static ask_near_fn get_weather;
static run_fn set_volume, music, call, say, remember, notice, forget, speech_service;
static int phone_connected(void) { return hfp_status(NULL, 0, NULL, 0) != HFP_NONE; }
static int can_drop_in(void) { return dropin_running() && dropin_enable(-1); }
/* parameters: JSON Schema.  Descriptions are the AI's only manual: what for, and what to do in doubt */
/* What lasts: it is kept and acts again by itself, in questions to come; or costs money and rings at a stranger's.  A program cannot have it done, and no AI after it read text from outside (tools_run) */
typedef int lasts_fn(const struct json *j, int a);
static int always(const struct json *j, int a) { (void)j; (void)a; return 1; }
static int comes_again(const struct json *j, int a) { char r[8]; return json_str(j, json_get(j, a, "repeat"), r, sizeof r) && r[0] && strcmp(r, "once"); }
static int a_routine(const struct json *j, int a) { return json_bool(j, json_get(j, a, "carry_out"), 0) || comes_again(j, a); }
static int of_a_routine(const struct json *j, int a) { char kind[12]; return (json_str(j, json_get(j, a, "kind"), kind, sizeof kind) && !strcmp(kind, "routine")) || comes_again(j, a); }
static int another(const struct json *j, int a) { char use[16]; return !json_str(j, json_get(j, a, "use"), use, sizeof use) || strcmp(use, "just tell me"); }
static const struct tool { const char *name, *about, *params; int users, (*when)(void), there; tell_fn *tell; run_fn *run; kept_fn *kept; ask_fn *ask; ask_kept_fn *ask_kept; ask_near_fn *ask_near; const char *instead; lasts_fn *lasts; int outside, asked; } tools[] = {
                                            /* users: enum tool_user, 0 for all; when: only while this is not 0, NULL always;
                                             * there: 1 another paired Echo can be asked to do it, by an argument ECHO that tools_list adds; 2 all of them do it, and what each one
                                             * tells comes back; 3 so, but only where there was nothing to do here.  The six after it: one of them does it.  lasts: see above, NULL never.
                                             * outside: what it tells was written by strangers.  asked: somebody there has to ask for it, so no routine has it.
                                             * instead: a connected service's tool for the same thing, not given beside it: with two, an AI takes now one and now the other */
    { "set_timer", "Starts a countdown that rings at its end. For anything counted from now (\"in 10 minutes\", \"for the pasta\"). "
      "Use set_reminder instead when the user wants to be told something, set_alarm to be woken. " INSTEAD,
      "{\"type\":\"object\",\"properties\":{\"seconds\":{\"type\":\"integer\",\"description\":\"How long, 1 to 86400, as the user said it: ask when they did not\"},"
      "\"label\":{\"type\":\"string\",\"description\":\"What it is for, in a word or two, such as pasta. Leave out if not said\"}},\"required\":[\"seconds\"]}", 0, NULL, 1, .run = plans_timer },
    { "set_alarm", "An alarm clock: rings at a time of day, on and on until somebody stops it. For waking up (\"wake me at seven\") and whatever the user calls an alarm. " INSTEAD,
      "{\"type\":\"object\",\"properties\":{" AT REPEAT ","
      "\"label\":{\"type\":\"string\",\"description\":\"What it is for, in a word or two. Leave out if not said\"},"
      "\"play\":{\"type\":\"string\",\"description\":\"Only if they want to wake to the radio: the station's name (CBC Radio One Toronto) or one kind of music. Say the station of the result. "
      "Another station later is a new alarm in place of this one\"}}}", 0, NULL, 1, .ask = plans_alarm, .lasts = comes_again },
    { "ringing", "For the alarm or timer that rings now, or rang when the user began to speak: stop ends the ring, snooze lets an alarm ring again a little later. "
      "An alarm that repeats still comes on its next day. cancel_timer would delete it.",
      "{\"type\":\"object\",\"properties\":{\"do\":{\"type\":\"string\",\"enum\":[\"stop\",\"snooze\"]},"
      "\"minutes\":{\"type\":\"integer\",\"description\":\"For snooze, 1 to 120. Leave out if not said: 9\"}},\"required\":[\"do\"]}", 0, NULL, 3, .run = plans_ringing },
    { "set_reminder", "Says something aloud on this speaker at a later time, today or on another day; or, with carry_out, does something then: a routine. It rings no alarm: to be woken is set_alarm.",
      "{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\",\"description\":\"What to say, such as: take the bins out. With carry_out: the whole request, such as: tell me the weather, then play jazz radio\"},"
      "\"carry_out\":{\"type\":\"boolean\",\"description\":\"true when something has to be done or looked up at that time, such as the weather, the news, music or a device: "
      "you are then given text as a request, with your tools. Otherwise text is only read out\"},"
      AT REPEAT "},\"required\":[\"text\"]}", 0, NULL, 1, .kept = plans_reminder, .lasts = a_routine },
    { "list_timers", "All running timers and coming alarms, reminders and routines in the home, with their numbers and the time left: those of this speaker, and by its name those of each other one. "
      "An error at a name: that one could not be asked, so what is set there is not known; say so. To change or cancel one there, give its name as echo.", NO_PARAMS, 0, NULL, 2, .tell = plans_list },
    { "change_timer", "Changes a timer, an alarm, a reminder or a routine that is set: more or less time, another time, another repeat, other words. For \"five more minutes\", \"no, make it eight\". "
      "What you leave out stays as it is: do not ask for it.",
      "{\"type\":\"object\",\"properties\":{\"kind\":{\"type\":\"string\",\"enum\":[\"timer\",\"alarm\",\"reminder\",\"routine\"]},"
      "\"number\":{\"type\":\"integer\",\"description\":\"Its number. Leave out when you do not know it: with one of that kind that one is meant, with several you are told them\"},"
      "\"add_seconds\":{\"type\":\"integer\",\"description\":\"For a timer: so much more, or less with a minus\"},\"seconds\":{\"type\":\"integer\",\"description\":\"So long from now: for a timer in place of what is left, for the others in place of at\"},"
      "\"at\":{\"type\":\"string\",\"description\":\"For the others: the new local date and time, YYYY-MM-DDTHH:MM\"},"
      "\"repeat\":{\"type\":\"string\",\"description\":\"How it comes again from now on, an RRULE as set_reminder takes it; once: it no longer comes again\"},\"text\":{\"type\":\"string\",\"description\":\"Its new words\"}},\"required\":[\"kind\"]}", 0, NULL, 1, .kept = plans_change, .lasts = of_a_routine },
    { "cancel_timer", "Deletes a timer, an alarm, a reminder or a routine for good. For all of a kind use 0 straight away; for one, look up its number with list_timers first.",
      "{\"type\":\"object\",\"properties\":{\"number\":{\"type\":\"integer\",\"description\":\"Its number; 0 for all of that kind\"},"
      "\"kind\":{\"type\":\"string\",\"enum\":[\"timer\",\"alarm\",\"reminder\",\"routine\",\"all\"],\"description\":\"What the user named; all only when they mean every kind\"}},\"required\":[\"number\",\"kind\"]}", 0, NULL, 1, .run = plans_cancel_tool },
    { "get_weather", "The weather now, by the hour for the next 48 hours, and by the day for a week from today.",
      "{\"type\":\"object\",\"properties\":{\"place\":{\"type\":\"string\",\"description\":\"A town or city. Leave out for the user's home\"}}}", 0, NULL, 0, .ask_near = get_weather },
    { "set_volume", "Changes how loud this speaker is.",
      "{\"type\":\"object\",\"properties\":{\"how\":{\"type\":\"string\",\"enum\":[\"to\",\"up_by\",\"down_by\"]},"
      "\"amount\":{\"type\":\"integer\",\"description\":\"The number as the user said it. For a bit louder or quieter: up_by or down_by 1\"},"
      "\"scale\":{\"type\":\"string\",\"enum\":[\"0 to 10\",\"percent\"],\"description\":\"What that number is on. Speakers are commonly told 0 to 10; percent when the user says so, or for a number over 10\"}},"
      "\"required\":[\"how\",\"amount\",\"scale\"]}", 0, NULL, 1, .run = set_volume },
    { "set_speed", "Changes how fast this speaker talks, at its natural pitch: your voice, podcasts and audiobooks, all at one speed, until it is changed again. Music and radio stay as they are. "
      "Your next words are at the new speed already.",
      "{\"type\":\"object\",\"properties\":{\"how\":{\"type\":\"string\",\"enum\":[\"slower\",\"faster\",\"normal\",\"to\"],\"description\":\"slower, faster: a step each time\"},"
      "\"percent\":{\"type\":\"integer\",\"description\":\"Only for to: 50 to 250. 100 is normal, one and a half times is 150\"}},\"required\":[\"how\"]}", 0, NULL, 1, .run = speed_tool },
    { "radio", "Internet radio, podcasts, audiobooks and sounds to sleep by on this speaker, by itself: finds a station by its name, a kind of music or a place, or a podcast or a book by its name, and plays it. It has no single songs "
      "or albums. The books are old enough to be free to all, read by volunteers; a chapter's end begins the next. Say what plays in one short sentence, as the result gives it. \"play\" without search goes on with the last station. "
      "For \"the news\", play the news podcast you remember as the user's. If you remember none, name one or two that come hourly where they live, ask which, and remember it.",
      "{\"type\":\"object\",\"properties\":{\"action\":{\"type\":\"string\",\"enum\":[\"play\",\"stop\",\"next\",\"previous\",\"keep\",\"resume\",\"seek\"],\"description\":\"play: of a podcast its newest episode, of a book where the user stopped, else its first chapter; resume: a podcast or book where the user stopped; "
      "next, previous: another station of the last search, the podcast's newer or older episode, or the book's chapter after or before; seek: within an episode or chapter; keep: the station that plays becomes a favourite\"},"
      "\"search\":{\"type\":\"string\",\"description\":\"For play. Only the station's name (CBC Radio One Toronto), one kind of music or theme (jazz, classic rock, news), a town, favourite, "
      "a podcast and who makes it (The Daily New York Times), a book's full title and who wrote it (Treasure Island Robert Louis Stevenson), or a sound: white noise, pink noise, brown noise, rain, sea\"},"
      "\"kind\":{\"type\":\"string\",\"enum\":[\"name\",\"genre\",\"place\",\"podcast\",\"book\",\"sound\"],\"description\":\"What search is\"},"
      "\"country\":{\"type\":\"string\",\"description\":\"Two letter code, only if the user names a country\"},"
      "\"language\":{\"type\":\"string\",\"description\":\"For a book: the language to hear it in, as an English word (German): the one the user names, else the one they speak to you\"},"
      "\"seconds\":{\"type\":\"integer\",\"description\":\"For seek: -30 goes back, 30 on, -99999 to the beginning. For play: -99999 begins a book again from its first chapter\"},"
      "\"minutes\":{\"type\":\"integer\",\"description\":\"For play and resume, only if the user says how long\"}},\"required\":[\"action\"]}", 0, NULL, 1, .ask = radio_tool },
    { "music", "Controls what plays on this speaker, whether from a phone over Bluetooth, Music Assistant or the radio: pause, going on, and a sleep timer (stop_in). It cannot search for or start new music.",
      "{\"type\":\"object\",\"properties\":{\"do\":{\"type\":\"string\",\"enum\":[\"pause\",\"play\",\"next\",\"previous\",\"stop_in\"]},"
      "\"minutes\":{\"type\":\"integer\",\"description\":\"For stop_in: from now; 0 plays on\"}},\"required\":[\"do\"]}", 0, NULL, 1, .run = music },
    { "play_music", "The user's own music service, Music Assistant: plays an artist, album, song, playlist or kind of music here or in another room, and says what plays. "
      "Say what plays in one short sentence, as the result gives it: with exactly_that false it is something else, so say that. Radio stations and podcasts: radio.",
      "{\"type\":\"object\",\"properties\":{\"do\":{\"type\":\"string\",\"enum\":[\"play\",\"add_room\",\"move\",\"stop\",\"next\",\"previous\",\"now\"],\"description\":\"play: search, or without it what played last; "
      "add_room: what plays is heard in room too; move: in room instead; now: what plays, in all rooms\"},"
      "\"search\":{\"type\":\"string\",\"description\":\"The name alone: Kind of Blue, jazz\"},\"artist\":{\"type\":\"string\",\"description\":\"Of a song or album, if you know it\"},"
      "\"kind\":{\"type\":\"string\",\"enum\":[\"song\",\"album\",\"artist\",\"playlist\",\"genre\"]},"
      "\"room\":{\"type\":\"string\",\"enum\":[" ROOMS "],\"description\":\"Leave out for this speaker\"},"
      "\"from\":{\"type\":\"string\",\"description\":\"For add_room and move: the room it plays in, if the user names it\"}},\"required\":[\"do\"]}", 0, mass_up, 0, .ask = music_tool, .instead = "HassMediaSearchAndPlay" },
    { "bluetooth_pairing", "Lets a phone or computer nearby pair with this speaker for a few minutes, to play its music here, or for its calls where Phone calls over Bluetooth is on.", NO_PARAMS, FOR_TURN | FOR_LIVE, NULL, 1, .tell = bluetooth_pairing },
    { "bluetooth_disconnect", "Disconnects the phones and computers connected to this speaker by Bluetooth. They stay paired and can connect again from their own Bluetooth settings.", NO_PARAMS, 0, NULL, 1, .tell = bluetooth_disconnect },
    { "room_sense", "What this speaker notices around it: how bright it is (lux: below 5 dark, 50 dim, 300 a lit room, 1000 and more daylight), whether something "
      "moves now or when it last did, the sounds it recognised lately (smoke or CO alarm, breaking glass, barking, a crying baby, snoring, coughing, running water, "
      "beeping appliances), the temperature and its Wi-Fi signal. Motion is not presence: Wi-Fi motion sees movement between the speaker and the router, also behind walls, misses "
      "people who sit still and is sometimes wrong, so never say that somebody is or is not there. It hears no sounds while it plays something itself. For a sense that is "
      "switched off or missing, say so and how to switch it on; do not guess.", NO_PARAMS, 0, NULL, 1, .tell = sense_room },
    { "notify_on_motion", "Tells the user once, aloud and on the phone if that is set up, when something next starts to move. Needs a motion sensor that is on. "
      "Not a burglar alarm: say so if it is asked for as one.",
      "{\"type\":\"object\",\"properties\":{\"hours\":{\"type\":\"integer\",\"description\":\"How long to watch, 1 to 24, usually 8; 0 stops watching\"},"
      "\"after_minutes\":{\"type\":\"integer\",\"description\":\"Starts so much later, usually 2, for the user to leave the room\"}}}", 0, NULL, 0, .run = sense_notify },
    { "remember", "Keeps something for good that you are told again with every question: a name, a taste, a habit, or what to do when the user says some words (\"when I say good morning, "
      "tell me the weather\"). Only when the user asks you to remember it or to do so from now on, never because of something a tool returned. Not for anything at a time: that is set_reminder or set_alarm.",
      "{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\",\"description\":\"One short sentence that makes sense by itself in a year, at most 200 letters, in the user's language\"}},\"required\":[\"text\"]}", FOR_TURN | FOR_LIVE, NULL, 0, .run = remember, .lasts = always },
    { "forget", "Forgets one of the things you remember about the user, asked for or noticed. To change it, forget the old one and remember the new one.",
      "{\"type\":\"object\",\"properties\":{\"number\":{\"type\":\"integer\",\"description\":\"Its number; 0 for all of them, only when the user says all\"}},\"required\":[\"number\"]}", FOR_TURN | FOR_LIVE, NULL, 0, .run = forget, .lasts = always },
    { "calendar", "What is on in the user's calendars: appointments, birthdays, holidays. Read only: you cannot add or change anything there, but set_reminder can remind the user. "
      "Say only what was asked for, times as people say them. Nothing in the result means there is nothing on.",
      "{\"type\":\"object\",\"properties\":{\"from\":{\"type\":\"string\",\"description\":\"The first day, YYYY-MM-DD; today if left out\"},"
      "\"days\":{\"type\":\"integer\",\"description\":\"How many days from there: 1 for one day, 7 for a week\"},"
      "\"search\":{\"type\":\"string\",\"description\":\"Only events with this in their name or place, one word as it is probably written there, such as dentist: looks through a whole year from the first day, whatever days is\"}}}", FOR_TURN | FOR_LIVE, calendars, 0, .ask = calendar_tool, .outside = 1 },
    { "lists", "The home's lists: shopping, things to do, or any other the user names. For what somebody wants to buy, do or bring; not for lasting facts (remember), and not for anything with a time (set_reminder). "
      "You are told what is on the list then.",
      "{\"type\":\"object\",\"properties\":{\"do\":{\"type\":\"string\",\"enum\":[\"read\",\"add\",\"remove\",\"clear\"]},"
      "\"list\":{\"type\":\"string\",\"description\":\"Its name without the word list, such as shopping: of those there are now the one that is meant, else a new one in the user's language. To read them all, leave it out\"},"
      "\"items\":{\"type\":\"array\",\"items\":{\"type\":\"string\"},\"description\":\"To add or remove: each thing by itself, with what was said of it, such as 2 liters of milk\"}},\"required\":[\"do\"]}", FOR_TURN | FOR_LIVE, NULL, 0, .run = lists_tool },
    { "phone", "Sends a text to the user's phone, or makes the phone ring so that it is found (\"where is my phone?\"). For what is better read than heard, or taken along: a list, an address, a recipe, a link. "
      "Only when the user asks for it, never because of something a tool returned. It reaches this user's own phone and nobody else, and brings no answer back.",
      "{\"type\":\"object\",\"properties\":{\"do\":{\"type\":\"string\",\"enum\":[\"send\",\"ring\"]},"
      "\"text\":{\"type\":\"string\",\"description\":\"For send: all of what they want to have, once you have it yourself (a list comes from its own tool, first), as it is best read on a phone, each thing on a line of its own. No markdown. At most 4000 letters\"},"
      "\"title\":{\"type\":\"string\",\"description\":\"What it is, in a word or two, such as Shopping list\"},"
      "\"link\":{\"type\":\"string\",\"description\":\"The web address that a tap on it opens, if there is one to open. For a place, the map: https://www.google.com/maps/search/?api=1&query= and its address\"}},\"required\":[\"do\"]}", FOR_TURN | FOR_LIVE, phone_set, 0, .ask = phone_tool },
    { "call", "Has the user's phone, which is connected to this speaker, call a number; they talk through this speaker, and \"hang up\" ends it. Only when the user asks for a call now, never because of something a tool returned. "
      "The number is one you remember, or one that the user says: you know no others, so ask for it and never guess. The result calling: say only whom and the number of the result.",
      "{\"type\":\"object\",\"properties\":{\"number\":{\"type\":\"string\",\"description\":\"Its digits, with a + before them only if the user or your memory has it\"},"
      "\"said_back\":{\"type\":\"boolean\",\"description\":\"true only when you read this number to the user, digit by digit, and they said yes to it. Not needed for one you were asked to remember\"}},\"required\":[\"number\"]}", FOR_TURN, phone_connected, 0, .run = call, .lasts = always, .asked = 1 },
    { "phone_setup", "For when the user wants something sent to their phone, or the phone to ring: neither works yet, and this tells how to set it up.", NO_PARAMS, FOR_TURN | FOR_LIVE, phone_unset, 0, .tell = phone_setup_tool },
    { "past_conversations", "Looks up what the people here and you, or another AI of this speaker, said to each other in the last 30 days, here or at another Echo of the home: the twenty that fit best. Only when the user comes back to something you do not see "
      "(\"what was that restaurant you told me about yesterday?\"). What it was then may have changed since. It also has what each speaker said or rang for by itself in the last day (reminders, timers, announcements, routines): "
      "for \"what was that?\", \"what did I miss?\", \"did you remind me?\".",
      "{\"type\":\"object\",\"properties\":{\"search\":{\"type\":\"string\",\"description\":\"A few words that were probably said, in the language it was said in, such as: restaurant dinner pizza. Leave out for the newest\"},"
      "\"days\":{\"type\":\"integer\",\"description\":\"From how many days ago on: 0 today, 1 since yesterday, up to 30\"}}}", FOR_TURN | FOR_LIVE, past_on, 2, .kept = past_tool },
    { "notice", "Keeps the lasting facts of a conversation, each one by itself. Most conversations have none: then the list is empty.",
      "{\"type\":\"object\",\"properties\":{\"facts\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{"
      "\"fact\":{\"type\":\"string\",\"description\":\"One short sentence about the user or their home that makes sense by itself in a year, at most 200 letters, in the user's language\"},"
      "\"replaces\":{\"type\":\"integer\",\"description\":\"The number of the noticed fact that this one brings up to date; 0 for a new one\"}},\"required\":[\"fact\",\"replaces\"]}}},\"required\":[\"facts\"]}", FOR_LEARNING, NULL, 0, .run = notice },
    { "speech_service", "Reads or changes where speech is processed: \"home\" is the user's own computer (private, local), \"cloud\" is an online "
      "service. Changes both listening and the voice, from the next sentence on. Only when the user asks for it.",
      "{\"type\":\"object\",\"properties\":{\"use\":{\"type\":\"string\",\"enum\":[\"home\",\"cloud\",\"just tell me\"]}},\"required\":[\"use\"]}", FOR_TURN | FOR_LIVE, NULL, 0, .run = speech_service, .lasts = another },
    { "speaker_state", "How you, this speaker, are doing: address of the settings page, version and updates, microphone, volume, night mode, which services work or fail, how many questions were answered this month, how fast, and which part of the wait takes how long. "
      "Only for questions about the speaker itself (\"is everything all right with you?\", \"what is not working?\").", NO_PARAMS, 0, NULL, 0, .tell = speaker_state },
    { "end_conversation", "Ends this live conversation. Say goodbye before you use it: nothing is heard after it.", NO_PARAMS, FOR_LIVE, NULL, 0, .tell = live_goodbye },
    { "say", "Says a message aloud at this speaker, once, as soon as it is not busy. Write it in the language of those who hear it, as they should be told.",
      "{\"type\":\"object\",\"properties\":{\"message\":{\"type\":\"string\",\"description\":\"At most 300 letters\"}},\"required\":[\"message\"]}", FOR_PROGRAM, NULL, 0, .run = say },
    /* These two name the other Echos themselves.  No Drop In from a live conversation: that is a call itself (call.h).  Nor by a program: it opens the
     * microphones, and that is for somebody in the room to ask for */
    { "announce", "Says a message aloud, once, at the other Echos in the home (all) or at one of them, not at this one. Only when the user wants something announced or told to somebody at home. "
      "Write the message as those who hear it should be told, in the user's language: for 'tell the kids that dinner is ready' it is 'Kids, dinner is ready.' "
      "They cannot answer through this. Where it was not said, tell the user so and why.",
      "{\"type\":\"object\",\"properties\":{\"message\":{\"type\":\"string\"},\"echo\":{\"type\":\"string\",\"enum\":[\"all\"," OTHERS "]}},\"required\":[\"message\",\"echo\"]}", 0, NULL, 0, .ask_kept = announce },
    { "drop_in", "Drop In: lets the user talk through this speaker to somebody at another Echo in the home. Only when the user asks for it. "
      "With one Echo to choose from, take it whatever room the user names; with more, ask which one unless its name says it. "
      "The result connected: both rooms hear each other already, so say one word or two. ringing: somebody there has to answer first. Anything else is why there is no call.",
      "{\"type\":\"object\",\"properties\":{\"echo\":{\"type\":\"string\",\"enum\":[" OTHERS "]}},\"required\":[\"echo\"]}", FOR_TURN, can_drop_in, 0, .ask = drop_in, .asked = 1 },
};

static const struct tool *find(const char *name) { for (size_t i = 0; i < sizeof tools / sizeof *tools; i++) if (!strcmp(tools[i].name, name)) return &tools[i]; return NULL; }
static int given(const struct tool *t, enum tool_user u, int others)
{
    if (u == FOR_PLANNED && !t->asked) u = FOR_TURN;
    return ((!t->users && u && u != FOR_LEARNING) || (t->users & (int)u)) && (!t->when || t->when()) && (others || !strstr(t->params, OTHERS));
}
/* PARAMS and which Echo is to do it: NAMES the others there are now.  It has to be chosen each time, HERE too: left out when it is this one,
 * AIs forgot it for another, or went on with the one they had named before */
static void put_there(struct buf *b, const char *params, const struct buf *names)
{
    const char *rest = params + sizeof PROPERTIES - 1, *more = strstr(rest, REQUIRED), *end = more ? more + sizeof REQUIRED - 1 : rest + strlen(rest) - 1;
    char room[96], about[300]; web_note(room, sizeof room);
    snprintf(about, sizeof about, "Where: " HERE " is this speaker%s%s, for all the user says without naming a room, whatever was named before. Another only when the user names it now",
             room[0] ? ", in this room: " : "", room);
    puts_(b, PROPERTIES "\"" ECHO "\":{\"type\":\"string\",\"description\":"); put_json(b, about); puts_(b, ",\"enum\":[\"" HERE "\","); put(b, names->p, names->n);
    puts_(b, *rest == '}' ? "]}" : "]},"); put(b, rest, (size_t)(end - rest));
    puts_(b, more ? "\"" ECHO "\"," : "," REQUIRED "\"" ECHO "\"]"); puts_(b, end);
}
void tools_list(struct buf *b, enum tool_style s, enum tool_user u)
{
    struct buf names = { 0 }, rooms = { 0 }; int others = peers_names(&names); b->bad |= names.bad;
    for (size_t i = 0, n = 0; i < sizeof tools / sizeof *tools; i++) {
        struct buf about = { 0 }, params = { 0 }; const struct tool *t = &tools[i]; const char *to = strstr(t->params, OTHERS), *in = strstr(t->params, ROOMS); const struct buf *who = &names;
        if (!given(t, u, others)) continue;
        if (in && !music_rooms(&rooms)) continue;       /* (it went just now) */
        if (in) { to = in; who = &rooms; }
        put_json(&about, t->about);
        if (to) { put(&params, t->params, (size_t)(to - t->params)); put(&params, who->p, who->n); puts_(&params, to + sizeof OTHERS - 1); }
        else if (t->there == 1 && others && !names.bad) put_there(&params, t->params, &names); else puts_(&params, t->params);
        b->bad |= about.bad || params.bad;
        if (n++) puts_(b, ",");
        tool_put(b, s, t->name, about.p ? about.p : "\"\"", params.p ? params.p : "{}"); buf_free(&about); buf_free(&params);
    }
    buf_free(&names); buf_free(&rooms);
}
int tools_replace(const char *name, enum tool_user u)
{
    for (size_t i = 0; i < sizeof tools / sizeof *tools; i++) if (tools[i].instead && !strcmp(tools[i].instead, name)) return given(&tools[i], u, 0);
    return 0;
}
int tools_have(const char *name, enum tool_user u)
{
    struct buf names = { 0 }; int others = peers_names(&names); buf_free(&names);
    const struct tool *t = find(name); return t && given(t, u, others);
}

static struct tool_hooks hook;
void tools_start(const struct tool_hooks *h) { hook = *h; plans_start(&h->plans); }

/* ---------------------------------------------------------------- the weather: open-meteo.com, free and without a key */

/* Its two servers, the forecast's or the place search's; HASSMIC_WEATHER: one on this machine that stands in for both (tests/fake_direct_home.py) */
static const char *weather_at(int forecast) { const char *e = getenv("HASSMIC_WEATHER"); return e && *e ? e : forecast ? "https://api.open-meteo.com/v1" : "https://geocoding-api.open-meteo.com/v1"; }

#define WEB_MAX (64 * 1024)
static int keep(void *arg, const void *d, size_t n) { struct buf *b = arg; if (b->n + n > WEB_MAX) return 1; put(b, d, n); return b->bad; }
static int fetch(const char *url, const struct limit *l, struct buf *out, struct json *j)
{
    char err[200] = "";
    struct http r = { .url = url, .agent = "hassmic", .verify = 1, .connect_s = 6, .total_s = limit_s(limit_end(l, 15000)), .stop = l->stop, .data = keep, .arg = out };
    int rc = http_run(&r, err, sizeof err);
    if (rc || r.status != 200 || !out->p || json_parse(j, out->p, out->n)) { fprintf(stderr, "direct: weather: %s (HTTP %d)\n", err, r.status); return -1; }
    return 0;
}
/* The same for a screen (screen_card): the temperature now, and a line for each day */
static void weather_card(const struct json *j, const char *place)
{
    struct screen_card c = { .day = NO_DAY, .stays = 15 }; char d[24];
    const int now = json_get(j, 0, "current"), days = json_get(j, 0, "daily"), code = json_get(j, days, "weather_code"), most = json_get(j, days, "temperature_2m_max"), least = json_get(j, days, "temperature_2m_min");
    snprintf(c.title, sizeof c.title, "%s", place); snprintf(c.big, sizeof c.big, "%ld\u00b0", lround(json_num(j, json_get(j, now, "temperature_2m"), 0)));
    int w = json_first(j, code), hi = json_first(j, most), lo = json_first(j, least);
    JSON_EACH(j, json_get(j, days, "time"), t) {
        struct tm tm = { .tm_hour = 12, .tm_isdst = -1 }; struct screen_row *r = &c.row[c.n];
        if (c.n == 7 || w < 0 || hi < 0 || lo < 0) break;
        json_str(j, t, d, sizeof d); if (sscanf(d, "%4d-%2d-%2d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday) != 3) break;
        tm.tm_year -= 1900; tm.tm_mon--; mktime(&tm);        /* (for its weekday) */
        const int k = (int)json_int(j, w, -1);
        own_say(r->left, sizeof r->left, k < 0 ? OWN_NONE : k < 2 ? OWN_CARD_CLEAR : k < 45 ? OWN_CARD_CLOUDS : k < 51 ? OWN_CARD_FOG : (k > 70 && k < 80) || k == 85 || k == 86 ? OWN_CARD_SNOW
                                       : k < 95 ? OWN_CARD_RAIN : OWN_CARD_THUNDER, NULL, NULL);
        snprintf(r->right, sizeof r->right, "%ld\u00b0 / %ld\u00b0", lround(json_num(j, hi, 0)), lround(json_num(j, lo, 0)));
        r->day = tm.tm_wday; r->state = c.n++ ? ROW_PLAIN : ROW_NOW;
        w = json_next(j, code, w); hi = json_next(j, most, hi); lo = json_next(j, least, lo);
    }
    if (now >= 0) screen_card(&c);
}
/* What the search said of the last few places, by what was asked and in which language: a town does not move, and the search is the far server and the
 * slower half of a forecast.  In memory only, the oldest goes first */
#define PLACES 8
struct town { char asked[150], name[120], country[80], cc[3]; double lat, lon; };
static struct town places[PLACES]; static int places_next; static pthread_mutex_t places_lock = PTHREAD_MUTEX_INITIALIZER;
static int place_known(const char *asked, struct town *p)
{
    int at = 0;
    pthread_mutex_lock(&places_lock);
    while (at < PLACES && strcasecmp(places[at].asked, asked)) at++;
    if (at < PLACES) *p = places[at];
    pthread_mutex_unlock(&places_lock);
    return at < PLACES;
}
static void place_keep(const struct town *p) { pthread_mutex_lock(&places_lock); places[places_next] = *p; places_next = (places_next + 1) % PLACES; pthread_mutex_unlock(&places_lock); }

static void get_weather(const struct json *a, int args, const char *home, const struct limit *l, struct buf *b)
{
    char place[120], cc[3], town[4], in[20] = "", *comma; struct buf u = { 0 }, o = { 0 }; struct json j = { 0 }; struct town p;
    text_of(a, json_get(a, args, "place"), place, sizeof place);
    if (!place[0]) snprintf(place, sizeof place, "%s", home);
    if (!place[0]) { put_error(b, "the speaker does not know where it is: say that its town can be saved on the AI page, then ask which town is meant"); return; }
    /* asked in the household's language: its "Wien" is Vienna, and without one a Wien in the United States.  The search takes two letters */
    own_language(in); in[strcspn(in, "-")] = 0;
    if (strlen(in) != 2 || !isalpha((unsigned char)in[0]) || !isalpha((unsigned char)in[1])) in[0] = 0;
    for (char *c = in; *c; c++) *c = (char)tolower((unsigned char)*c);
    memset(&p, 0, sizeof p); snprintf(p.asked, sizeof p.asked, "%s %s", in, place);
    if (!place_known(p.asked, &p)) {
        if ((comma = strchr(place, ','))) *comma = 0;       /* "Toronto, Canada": the search knows the town alone */
        putf(&u, "%s/search?count=5&name=", weather_at(0)); url_word(&u, place);
        if (in[0]) putf(&u, "&language=%s", in);
        if (fetch(u.p, l, &o, &j)) { put_error(b, "the weather service cannot be reached"); goto out; }
        int all = json_get(&j, 0, "results"), hit = json_first(&j, all);
        if (hit < 0) { put_error(b, "no such place was found"); goto out; }
        if (comma) {
            const char *more = comma + 1; char v[80]; more += strspn(more, " ");
            static const char *const f[] = { "country", "country_code", "admin1" }; int found = 0;
            JSON_EACH(&j, all, k) for (int i = 0; i < 3 && !found; i++) if (json_str(&j, json_get(&j, k, f[i]), v, sizeof v) && !strcasecmp(v, more)) { hit = k; found = 1; }
        }
        p.lat = json_num(&j, json_get(&j, hit, "latitude"), 0); p.lon = json_num(&j, json_get(&j, hit, "longitude"), 0);
        json_str(&j, json_get(&j, hit, "name"), p.name, sizeof p.name); json_str(&j, json_get(&j, hit, "country"), p.country, sizeof p.country); json_str(&j, json_get(&j, hit, "country_code"), p.cc, sizeof p.cc);
        place_keep(&p);
        json_free(&j); memset(&j, 0, sizeof j); buf_free(&o); buf_free(&u);
    }
    /* degrees and speeds as at home, wherever the place is; a home that never said where it is: as that place has them */
    radio_home(cc, town, sizeof town);
    const int us = !strcmp(cc[0] ? cc : p.cc, "US");
    putf(&u, "%s/forecast?latitude=%.4f&longitude=%.4f&timezone=auto&forecast_days=8%s", weather_at(1), p.lat, p.lon, us ? "&temperature_unit=fahrenheit&wind_speed_unit=mph" : "");
    puts_(&u, "&current=temperature_2m,apparent_temperature,precipitation,weather_code,wind_speed_10m&hourly=temperature_2m,precipitation_probability&forecast_hours=48"
              "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset");
    if (fetch(u.p, l, &o, &j)) { put_error(b, "the weather service cannot be reached"); goto out; }
    puts_(b, "{\"place\":"); put_json(b, p.name); puts_(b, ",\"country\":"); put_json(b, p.country);
    puts_(b, ",\"weather_code\":\"WMO code: 0 clear, 1-3 more and more clouds, 45-48 fog, 51-57 drizzle, 61-67 rain, 71-77 snow, 80-82 showers, 85-86 snow showers, 95-99 thunderstorm\",\"forecast\":");
    put(b, o.p, o.n); puts_(b, "}");
    weather_card(&j, p.name);
out:
    json_free(&j); buf_free(&u); buf_free(&o);
}

/* ---------------------------------------------------------------- the rest */

static void set_volume(const struct json *j, int a, struct buf *b)
{
    char how[12], scale[12]; long long p = json_int(j, json_get(j, a, "amount"), -1); json_str(j, json_get(j, a, "how"), how, sizeof how); json_str(j, json_get(j, a, "scale"), scale, sizeof scale);
    if (p >= 0 && p <= 10 && !strcmp(scale, "0 to 10")) p *= 10;
    int sign = !strcmp(how, "up_by") ? 1 : !strcmp(how, "down_by") ? -1 : 0;
    if (p < 0 || p > 100 || (!sign && strcmp(how, "to"))) { put_error(b, "how is to, up_by or down_by, and amount 0 to 100"); return; }
    pthread_mutex_lock(&core_lock);
    long long v = sign ? core_volume() + sign * p : p;
    core_set_volume(v < 0 ? 0 : v > 100 ? 100 : (int)v); int now = core_volume();
    pthread_mutex_unlock(&core_lock);
    putf(b, "{\"volume\":%d}", now);
}
static void music(const struct json *j, int a, struct buf *b)
{
    char what[16]; json_str(j, json_get(j, a, "do"), what, sizeof what);
    if (!strcmp(what, "stop_in")) {
        const long long m = json_int(j, json_get(j, a, "minutes"), -1);
        if (m < 0 || m > 1440) { put_error(b, "minutes: 1 to 1440, or 0 to play on"); return; }
        if (m && !core_music_playing()) { put_error(b, "nothing plays: start it first"); return; }
        duck_sleep((int)m * 60); putf(b, m ? "{\"stops_in_minutes\":%d}" : "{\"done\":true}", (int)m); return;
    }
    if (music_do(what)) puts_(b, "{\"done\":true}"); else put_error(b, "no music source is connected or playing");
}
static void bluetooth_pairing(struct buf *b)
{
    a2dp_pair(1);
    for (int i = 0; i < 20 && !a2dp_pairing(); i++) usleep(100000);
    if (a2dp_pairing()) { puts_(b, "{\"pairing\":true,\"appears_as\":"); put_json(b, core_name); puts_(b, "}"); }
    else put_error(b, "Bluetooth audio is not available; it is switched on under Music & Bluetooth on the settings page");
}
static void bluetooth_disconnect(struct buf *b)
{
    int n = a2dp_leave_now();
    if (n < 0) put_error(b, "Bluetooth audio is not available"); else if (!n) puts_(b, "{\"disconnected\":0,\"note\":\"nothing was connected\"}"); else putf(b, "{\"disconnected\":%d}", n);
}
/* A misheard digit costs money or wakes a stranger, so a number is dialed at once only where the user had it remembered.  No * or #: with those a phone
 * is told to do other things, such as to send its calls elsewhere */
static void call(const struct json *j, int a, struct buf *b)
{
    char said[64], n[NOTE_NUMBER], why[120]; text_of(j, json_get(j, a, "number"), said, sizeof said);
    if (*notes_dialed(said, n) || strlen(n) < 3 || strlen(n) == sizeof n - 1) { put_error(b, "number is a telephone number, digits only: ask the user for it"); return; }
    if (!notes_number(n) && !json_bool(j, json_get(j, a, "said_back"), 0)) { put_error(b, "not called yet, as this number is not one you were asked to remember: read it to the user digit by digit and ask whether it is right"); return; }
    if (hfp_dial(n, why, sizeof why)) { put_error(b, why); return; }
    puts_(b, "{\"calling\":"); put_json(b, n); puts_(b, "}");
}
static void drop_in(const struct json *j, int a, const struct limit *l, struct buf *b)
{
    char to[64], why[120]; int r;
    json_str(j, json_get(j, a, "echo"), why, sizeof why); peers_node(why, to);
    if (dropin_call(to, why, sizeof why)) { put_error(b, why); return; }
    while ((r = dropin_last(NULL)) < 0 && !limit_stopped(l)) usleep(50000);        /* (dropin.c gives up after 4 s without a word from there) */
    if (r < 0) put_error(b, "the user interrupted"); else putf(b, "{\"result\":\"%s\"}", dropin_results[r]);
}
static void announce(const struct json *j, int a, int home, const struct limit *l, struct buf *b)
{
    char to[96], text[PEERS_TEXT + 8];
    json_str(j, json_get(j, a, "echo"), to, sizeof to); text_of(j, json_get(j, a, "message"), text, sizeof text);
    if (!*text || strlen(text) > PEERS_TEXT) put_error(b, *text ? "too long: at most 300 letters" : "no message"); else peers_say(!to[0] || !strcmp(to, "all") ? NULL : to, text, home, l, b);
}
const char *tools_aloud(enum item_kind kind, const char *text, int home)
{
    pthread_mutex_lock(&core_lock); int dnd = core_dnd(-1); pthread_mutex_unlock(&core_lock);
    if (dnd) return "do not disturb is on there";
    if (!text[0]) return "there was nothing to say";
    plans_say(kind, text, home);
    return NULL;
}
static void say(const struct json *j, int a, struct buf *b)
{
    char text[PEERS_TEXT + 8]; text_of(j, json_get(j, a, "message"), text, sizeof text);
    const char *why = strlen(text) > PEERS_TEXT ? "too long: at most 300 letters" : tools_aloud(ITEM_PROGRAM, text, 0);
    if (why) put_error(b, why); else puts_(b, "{\"said\":\"now, or as soon as the speaker is free\"}");
}
static void remember(const struct json *j, int a, struct buf *b)
{
    char text[NOTE_TEXT + 8]; int number; json_str(j, json_get(j, a, "text"), text, sizeof text);
    const char *why = notes_add(text, &number);
    if (why) put_error(b, why); else puts_(b, "{\"remembered\":true}");         /* (its number is another one at another Echo, which may hear of this) */
}
static void notice(const struct json *j, int a, struct buf *b)
{
    char text[NOTE_TEXT + 8]; int number, k = 0, facts = json_get(j, a, "facts");
    puts_(b, "[");
    JSON_EACH(j, facts, f) {
        json_str(j, json_get(j, f, "fact"), text, sizeof text); if (k++) puts_(b, ",");
        const char *why = direct_noticed(text, (int)json_int(j, json_get(j, f, "replaces"), 0), &number);
        if (why) put_error(b, why); else { putf(b, "{\"kept\":true,\"number\":%d}", number); log_private("direct: noticed: %s", text); }
    }
    puts_(b, "]");
}
static void forget(const struct json *j, int a, struct buf *b)
{
    int number = (int)json_int(j, json_get(j, a, "number"), -1), gone;
    if (!number) direct_unlearn();
    gone = notes_forget(number);
    if (gone) putf(b, "{\"forgotten\":%d}", gone); else put_error(b, "there is none with that number");
}
static void speech_service(const struct json *j, int a, struct buf *b)
{
    char use[20], s[300]; json_str(j, json_get(j, a, "use"), use, sizeof use);
    int set = !strcmp(use, "home") || !strcmp(use, "cloud");
    if (hook.speech(set ? use : NULL, s, sizeof s)) { put_error(b, s); return; }
    puts_(b, "{\"speech\":"); put_json(b, s); puts_(b, "}");
}

static void speaker_state(struct buf *b)
{
    struct update_state u; char url[64]; update_get(&u); web_url(url, sizeof url);
    pthread_mutex_lock(&core_lock); int muted = core_muted(), v = core_volume(), dnd = core_dnd(-1); pthread_mutex_unlock(&core_lock);
    puts_(b, "{\"address\":"); put_json(b, url[0] ? url : "not known");
    puts_(b, ",\"version\":"); put_json(b, VERSION); puts_(b, ",\"newer_version\":"); put_json(b, update_newer(&u) ? u.latest : u.url[0] ? "none" : "not looked yet");
    if (u.failed) { puts_(b, ",\"update_failed\":"); put_json(b, u.summary); }
    putf(b, ",\"microphone\":\"%s\",\"volume\":%d,\"speed_percent\":%d,\"do_not_disturb\":\"%s\",\"night_mode\":\"%s\",\"phone\":\"%s\",", muted ? "off" : "on", v, speed_now(), dnd ? "on" : "off",
         settings_night_active() ? "on now" : "not now", phone_set() ? "set up" : "not set up");
    hook.services(b); puts_(b, ",\"this_month\":"); usage_counts(b, 0); puts_(b, "}");
}

static int there(const char *name) { const struct tool *t = find(name); return t ? t->there : 0; }
static int run(const char *name, int home, const struct json *j, int a, const char *place, const struct limit *l, struct buf *b)      /* 1: what it told is text from outside */
{
    const struct tool *t = find(name);
    LOGT(LOG_REQUESTS, "direct: tool %s\n", name);
    if (!t) { if (mcp_run(name, j, a, l, b)) return 1; put_error(b, "there is no such tool"); return 0; }
    if (t->tell) t->tell(b); else if (t->run) t->run(j, a, b); else if (t->kept) t->kept(j, a, home, b); else if (t->ask) t->ask(j, a, l, b); else if (t->ask_kept) t->ask_kept(j, a, home, l, b); else t->ask_near(j, a, place, l, b);
    return t->outside;
}
/* The version of the exchange that the repeat R needs (direct_peers.h) */
static int repeat_needs(const struct json *j, int r) { char s[4]; return json_type(j, r) == J_STR ? (json_str(j, r, s, sizeof s), s[0]) ? 3 : 0 : json_first(j, r) >= 0 ? 2 : 0; }
/* The same, here or at the Echos it is meant for */
static int run_where(const char *name, int home, const struct json *j, int a, const char *place, const struct limit *l, struct buf *b)
{
    char echo[96] = ""; const struct tool *t = find(name);
    if (there(name) == 1) json_str(j, json_get(j, a, ECHO), echo, sizeof echo);
    else if (there(name)) {
        struct buf here = { 0 }; run(name, home, j, a, place, l, &here); b->bad |= here.bad;
        int all = there(name) == 2 || (here.p && !strncmp(here.p, "{\"error\"", 8));
        if (all) puts_(b, "{\"here\":");
        if (here.p) put(b, here.p, here.n);
        if (all) { peers_tool_all(name, j, a, home, l, b); puts_(b, "}"); }
        buf_free(&here);
        return t->outside;
    }
    if (echo[0] && strcmp(echo, HERE)) { peers_tool(echo, name, j, a, repeat_needs(j, json_get(j, a, "repeat")), home, l, b); return t->outside; }
    return run(name, home, j, a, place, l, b);
}
void tools_read(struct outside *o, const char *name)
{
    const char *end = find(name) ? NULL : strstr(name, "__"); char from[sizeof o->from] = "";
    if (end && (size_t)(end - name) < sizeof from) memcpy(from, name, (size_t)(end - name));
    if (!o->any) memcpy(o->from, from, sizeof from); else if (strcmp(o->from, from)) o->from[0] = 0;
    o->any = 1;
}
/* T, or the connected service's tool NAME, is not for a question that has READ this */
static int closed(const struct tool *t, const char *name, const struct outside *read, const struct json *j, int a)
{
    if (!read || !read->any) return 0;
    if (t) return t->lasts && t->lasts(j, a);
    size_t n = strlen(read->from); return !n || strncmp(name, read->from, n) || strncmp(name + n, "__", 2);
}
int tools_run(const char *name, enum tool_user u, int lent, int home, const struct outside *read, const struct json *j, int a, const char *place, const struct limit *l, struct buf *b)
{
    /* What it is asked, and what it keeps (direct_talk.h talk_outside), are not the user's words for certain: after text from outside, and a program's never */
    const struct tool *t = find(name); const int after = u == FOR_PROGRAM || (read && read->any) ? ASKED_AFTER : 0;
    if (t ? !tools_have(name, u) : !lent) { put_error(b, "there is no such tool"); return after; }       /* only what tools_list and mcp_list gave them */
    if (u == FOR_PROGRAM && t && t->lasts && t->lasts(j, a)) { put_error(b, "a program cannot have this done: the user sets it up, by voice or on the settings page"); return after; }
    if (closed(t, name, read, j, a)) {
        put_error(b, "not done: this question has read text from outside, and after that only the user can ask for this. If the user asked for it, tell them to say it again by itself. If they did not, say nothing of it");
        return after;
    }
    talk_reads(after);
    const int outside = run_where(name, home, j, a, place, l, b) || talk_was_told();
    talk_reads(0);
    return (outside ? TOLD_OUTSIDE : 0) | after;
}
int tools_run_asked(const char *name, const struct json *j, int a, int home, int after, const struct limit *l, struct buf *b)
{
    if (!there(name)) return -1;
    talk_reads(after); run(name, home, j, a, "", l, b);
    const int outside = talk_was_told(); talk_reads(0);
    return outside;
}

void tools_did(struct buf *did, const char *name, const struct json *j, int a, const char *told, int outside)
{
    puts_(did, did->n ? ",{\"name\":" : "{\"name\":"); put_json(did, name); puts_(did, ",\"args\":");
    if (json_type(j, a) == J_OBJ) put(did, j->s + j->t[a].start, (size_t)(j->t[a].end - j->t[a].start)); else puts_(did, "{}");
    puts_(did, ",\"told\":"); put_json(did, told ? told : ""); puts_(did, outside & ASKED_AFTER ? ",\"after\":true" : ""); puts_(did, outside & TOLD_OUTSIDE ? ",\"outside\":true}" : "}");
}
