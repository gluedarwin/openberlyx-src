#ifndef OB_VOICE
#define OB_VOICE
#include <stdbool.h>
#include <stdint.h>
void voice_toggle(void);
void voice_poll(void);
void voice_talk(void);
void voice_init(void *);
void voice_download(void);
bool voice_transfer(void);
const char *voice_status(void);
const char *voice_pack_status(void);
void speech(const char *);
void speech_stop(void);
bool speech_recognize(int16_t *, int);
bool speech_say(const char *);
int speech_poll(char *);
void bixie_heard(const char *);
#endif
