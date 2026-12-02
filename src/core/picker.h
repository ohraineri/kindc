#ifndef KINDC_CORE_PICKER_H
#define KINDC_CORE_PICKER_H

typedef enum { PICK_FILES, PICK_FOLDER } PickMode;

typedef void (*PickDone)(void *ctx, char **paths, int count);

int picker_available(void);
const char *picker_tool(void);
int picker_busy(void);
int picker_open(PickMode mode, const char *title, const char *start, PickDone done, void *ctx);
int picker_poll(void);
void picker_cancel(void);

#endif
