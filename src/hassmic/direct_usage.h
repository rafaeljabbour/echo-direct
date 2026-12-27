/* This month, for the Overview: how much each AI was used, which is what a bill of its service comes from, and how well questions were answered.
 * Counts and times only, no words, and they leave the Echo only where the user asks an AI how it is (speaker_state).  Not counted while the clock is not set */
#ifndef DIRECT_USAGE_H
#define DIRECT_USAGE_H
struct buf;
void usage_add(const char *name, int questions, long live_s);   /* NAME: the AI, as shown */
void usage_put(struct buf *b);  /* [{name, questions, live_s}], the most used first; [] in a month without any */

/* A question or a routine is over.  NAME: the AI that answered, NULL none did.  FIRST_MS: from the user's last word to the Echo's first, 0: nobody waited, or it
 * said nothing.  WAITED: the Echo was busy with something else first.  WHAT: why PART's service left it without an answer, or without the end of one; NULL: all is well */
void usage_asked(const char *name, long first_ms, int waited, const char *part, const char *what);
void usage_failed(const char *part, const char *what);     /* a service failed, whether or not another one stood in.  In memory: written with the next question */
/* Where the wait for the first word goes.  The first four follow each other and make the whole of it: the pause until the request counts as over, without the time that
 * the words took; the words, from the recording to its text; the AI, to its first sentence; the voice, to its first sound.  The upload of the recording is inside the
 * words' time, and the speaker's comes after the wait that is counted: until it took the first sound */
#define USAGE_PAUSE "end_of_request_pause"
#define USAGE_UPLOAD "upload_of_recording"
#define USAGE_WORDS "speech_to_text"
#define USAGE_ANSWER "ai_first_sentence"
#define USAGE_VOICE "voice_first_sound"
#define USAGE_SPEAKER "speaker_start"
/* PART took MS this time, with BY's service ("": it is the Echo's own).  What it usually takes is kept, no single time.  In memory: written with the next question */
void usage_took(const char *part, const char *by, long ms);
/* {questions, unanswered, waited, usual_first_word_ms: [from, to] (one number twice when it is known, 0 for no such end, [] unknown),
 * failed: [{part, what, times, unanswered}], wait_parts: [{part, by (not the Echo's own), usual_ms, times}] in their order}.  EACH: with first, how many waits were up to 1.5, 2.5, 4, 6, 10 s and more, and the last 32 of them */
void usage_counts(struct buf *b, int each);
#endif
