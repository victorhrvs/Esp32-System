#ifndef PC_HID_INPUT_H
#define PC_HID_INPUT_H

#include <windows.h>

void pc_hid_input_init(void);
void pc_hid_input_deinit(void);
void pc_hid_input_poll(HWND hwnd);

#endif /* PC_HID_INPUT_H */
