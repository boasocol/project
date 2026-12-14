#ifndef CUSTOM_KEYS_H
#define CUSTOM_KEYS_H

/* 默认编译兼容版。定制三键固件通过编译参数启用。 */
#ifndef CUSTOM_KEYS
#define CUSTOM_KEYS 0
#endif

#ifndef CUSTOM_SIMPLE
#define CUSTOM_SIMPLE 0
#endif

#if CUSTOM_KEYS
#define CUSTOM_KEY_S    KEY_ID_2
#define CUSTOM_KEY_UP   KEY_ID_3
#define CUSTOM_KEY_DOWN KEY_ID_1
#define CUSTOM_S_LONG_MS 2000u
#define CUSTOM_ALARM_IDLE_MS 5000u
#endif

#endif
