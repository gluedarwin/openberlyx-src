#ifndef OB_VOICE
#define OB_VOICE
void voice_toggle(void);
const char *voice_status(void);
void voice_poll(void);
void speech(const char *text);
#endif
