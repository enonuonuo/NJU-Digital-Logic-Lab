#ifndef LAB12_KEYBOARD_H
#define LAB12_KEYBOARD_H

#define KEY_TYPE_CHAR       0u
#define KEY_TYPE_ENTER      1u
#define KEY_TYPE_BACKSPACE  2u
#define KEY_TYPE_LEFT       3u
#define KEY_TYPE_UP         4u
#define KEY_TYPE_RIGHT      5u
#define KEY_TYPE_DOWN       6u
#define KEY_TYPE_ESCAPE     7u

// Returns 1 when an event was read, or 0 when the FIFO is empty.
int keyboard_read_event(unsigned int *key_type, unsigned int *key_ascii);

#endif
