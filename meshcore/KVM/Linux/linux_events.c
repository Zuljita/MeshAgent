/*   
Copyright 2010 - 2011 Intel Corporation

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

   http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
*/

#include "linux_events.h"
#include "microstack/ILibParsers.h"
#include "meshcore/meshdefines.h"
#include <linux/uinput.h>
#include <fcntl.h>

int g_uinput_fd = -1;

struct uinput_keymap_t {
	unsigned short keycode;
	unsigned char vk;
};

static struct uinput_keymap_t g_uinput_keymap[] = {
	{ KEY_BACKSPACE,    VK_BACK },
	{ KEY_TAB,          VK_TAB },
	{ KEY_ENTER,        VK_RETURN },
	{ KEY_ESC,          VK_ESCAPE },
	{ KEY_SPACE,        VK_SPACE },
	{ KEY_PAGEUP,       VK_PRIOR },
	{ KEY_PAGEDOWN,     VK_NEXT },
	{ KEY_END,          VK_END },
	{ KEY_HOME,         VK_HOME },
	{ KEY_LEFT,         VK_LEFT },
	{ KEY_UP,           VK_UP },
	{ KEY_RIGHT,        VK_RIGHT },
	{ KEY_DOWN,         VK_DOWN },
	{ KEY_INSERT,       VK_INSERT },
	{ KEY_DELETE,       VK_DELETE },
	{ KEY_0,            VK_0 },
	{ KEY_1,            VK_1 },
	{ KEY_2,            VK_2 },
	{ KEY_3,            VK_3 },
	{ KEY_4,            VK_4 },
	{ KEY_5,            VK_5 },
	{ KEY_6,            VK_6 },
	{ KEY_7,            VK_7 },
	{ KEY_8,            VK_8 },
	{ KEY_9,            VK_9 },
	{ KEY_A,            VK_A },
	{ KEY_B,            VK_B },
	{ KEY_C,            VK_C },
	{ KEY_D,            VK_D },
	{ KEY_E,            VK_E },
	{ KEY_F,            VK_F },
	{ KEY_G,            VK_G },
	{ KEY_H,            VK_H },
	{ KEY_I,            VK_I },
	{ KEY_J,            VK_J },
	{ KEY_K,            VK_K },
	{ KEY_L,            VK_L },
	{ KEY_M,            VK_M },
	{ KEY_N,            VK_N },
	{ KEY_O,            VK_O },
	{ KEY_P,            VK_P },
	{ KEY_Q,            VK_Q },
	{ KEY_R,            VK_R },
	{ KEY_S,            VK_S },
	{ KEY_T,            VK_T },
	{ KEY_U,            VK_U },
	{ KEY_V,            VK_V },
	{ KEY_W,            VK_W },
	{ KEY_X,            VK_X },
	{ KEY_Y,            VK_Y },
	{ KEY_Z,            VK_Z },
	{ KEY_LEFTMETA,     VK_LWIN },
	{ KEY_RIGHTMETA,    VK_RWIN },
	{ KEY_COMPOSE,      VK_APPS },
	{ KEY_KP0,          VK_NUMPAD0 },
	{ KEY_KP1,          VK_NUMPAD1 },
	{ KEY_KP2,          VK_NUMPAD2 },
	{ KEY_KP3,          VK_NUMPAD3 },
	{ KEY_KP4,          VK_NUMPAD4 },
	{ KEY_KP5,          VK_NUMPAD5 },
	{ KEY_KP6,          VK_NUMPAD6 },
	{ KEY_KP7,          VK_NUMPAD7 },
	{ KEY_KP8,          VK_NUMPAD8 },
	{ KEY_KP9,          VK_NUMPAD9 },
	{ KEY_KPASTERISK,   VK_MULTIPLY },
	{ KEY_KPPLUS,       VK_ADD },
	{ KEY_KPMINUS,      VK_SUBTRACT },
	{ KEY_KPDOT,        VK_DECIMAL },
	{ KEY_KPSLASH,      VK_DIVIDE },
	{ KEY_F1,           VK_F1 },
	{ KEY_F2,           VK_F2 },
	{ KEY_F3,           VK_F3 },
	{ KEY_F4,           VK_F4 },
	{ KEY_F5,           VK_F5 },
	{ KEY_F6,           VK_F6 },
	{ KEY_F7,           VK_F7 },
	{ KEY_F8,           VK_F8 },
	{ KEY_F9,           VK_F9 },
	{ KEY_F10,          VK_F10 },
	{ KEY_F11,          VK_F11 },
	{ KEY_F12,          VK_F12 },
	{ KEY_F13,          VK_F13 },
	{ KEY_F14,          VK_F14 },
	{ KEY_F15,          VK_F15 },
	{ KEY_F16,          VK_F16 },
	{ KEY_F17,          VK_F17 },
	{ KEY_F18,          VK_F18 },
	{ KEY_F19,          VK_F19 },
	{ KEY_F20,          VK_F20 },
	{ KEY_F21,          VK_F21 },
	{ KEY_F22,          VK_F22 },
	{ KEY_F23,          VK_F23 },
	{ KEY_F24,          VK_F24 },
	{ KEY_NUMLOCK,      VK_NUMLOCK },
	{ KEY_SCROLLLOCK,   VK_SCROLL },
	{ KEY_LEFTSHIFT,    VK_LSHIFT },
	{ KEY_RIGHTSHIFT,   VK_RSHIFT },
	{ KEY_LEFTCTRL,     VK_LCONTROL },
	{ KEY_RIGHTCTRL,    VK_RCONTROL },
	{ KEY_LEFTALT,      VK_LMENU },
	{ KEY_RIGHTALT,     VK_RMENU },
	{ KEY_CAPSLOCK,     VK_CAPITAL },
};
static const int g_uinput_keymapLen = sizeof(g_uinput_keymap) / sizeof(struct uinput_keymap_t);

void uinput_init()
{
	struct uinput_user_dev uidev;
	int i;

	g_uinput_fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
	if (g_uinput_fd < 0) return;

	ioctl(g_uinput_fd, UI_SET_EVBIT, EV_KEY);
	for (i = 0; i < g_uinput_keymapLen; i++) ioctl(g_uinput_fd, UI_SET_KEYBIT, g_uinput_keymap[i].keycode);
	
	ioctl(g_uinput_fd, UI_SET_KEYBIT, BTN_LEFT);
	ioctl(g_uinput_fd, UI_SET_KEYBIT, BTN_RIGHT);
	ioctl(g_uinput_fd, UI_SET_KEYBIT, BTN_MIDDLE);

	ioctl(g_uinput_fd, UI_SET_EVBIT, EV_ABS);
	ioctl(g_uinput_fd, UI_SET_ABSBIT, ABS_X);
	ioctl(g_uinput_fd, UI_SET_ABSBIT, ABS_Y);
	ioctl(g_uinput_fd, UI_SET_EVBIT, EV_REL);
	ioctl(g_uinput_fd, UI_SET_RELBIT, REL_WHEEL);

	memset(&uidev, 0, sizeof(uidev));
	snprintf(uidev.name, UINPUT_MAX_NAME_SIZE, "MeshCentral Virtual Input");
	uidev.id.bustype = BUS_USB;
	uidev.id.vendor  = 0x1;
	uidev.id.product = 0x1;
	uidev.id.version = 1;
	uidev.absmin[ABS_X] = 0;
	uidev.absmax[ABS_X] = 32767;
	uidev.absmin[ABS_Y] = 0;
	uidev.absmax[ABS_Y] = 32767;

	if (write(g_uinput_fd, &uidev, sizeof(uidev)) < 0) { close(g_uinput_fd); g_uinput_fd = -1; return; }
	if (ioctl(g_uinput_fd, UI_DEV_CREATE) < 0) { close(g_uinput_fd); g_uinput_fd = -1; return; }
}

void uinput_close()
{
	if (g_uinput_fd >= 0)
	{
		ioctl(g_uinput_fd, UI_DEV_DESTROY);
		close(g_uinput_fd);
		g_uinput_fd = -1;
	}
}

static const int g_keymapLen = 96; // Modify this when you change anything in g_keymap.
extern int change_display;
x11tst_struct *x11tst_exports = NULL;
extern void kvm_keyboard_unmap_unicode_key(Display *display, int keycode);
extern int kvm_keyboard_map_unicode_key(Display *display, uint16_t unicode, int *alreadyExists);
extern int kvm_keyboard_update_map_unicode_key(Display *display, uint16_t unicode, int keycode);
extern int SHIFT_STATE;
extern xkb_struct *xkb_exports;
extern x11_struct *x11_exports;
extern FILE *logFile;
extern int slave2master[2];

#define g_keyboardMapCount 8
int g_keyboardMap[g_keyboardMapCount] = { 0 };
int g_keyboardMapIndex = 0;

static struct keymap_t g_keymap[] = {
	{ XK_BackSpace,        VK_BACK },
	{ XK_Tab,              VK_TAB },
	{ XK_Clear,            VK_CLEAR },
	{ XK_Return,           VK_RETURN },
	{ XK_Pause,            VK_PAUSE },
	{ XK_Escape,           VK_ESCAPE },
	{ XK_Delete,           VK_DELETE },
	{ XK_Home,             VK_HOME },
	{ XK_Left,             VK_LEFT },
	{ XK_Up,               VK_UP },
	{ XK_Right,            VK_RIGHT },
	{ XK_Down,             VK_DOWN },
	{ XK_Page_Up,          VK_PRIOR },
	{ XK_Page_Down,        VK_NEXT },
	{ XK_End,              VK_END },
	{ XK_Select,           VK_SELECT },
	{ XK_Print,            VK_SNAPSHOT },
	{ XK_Execute,          VK_EXECUTE },
	{ XK_Insert,           VK_INSERT },
	{ XK_Help,             VK_HELP },
	{ XK_Break,            VK_CANCEL },
	{ XK_F1,               VK_F1 },
	{ XK_F2,               VK_F2 },
	{ XK_F3,               VK_F3 },
	{ XK_F4,               VK_F4 },
	{ XK_F5,               VK_F5 },
	{ XK_F6,               VK_F6 },
	{ XK_F7,               VK_F7 },
	{ XK_F8,               VK_F8 },
	{ XK_F9,               VK_F9 },
	{ XK_F10,              VK_F10 },
	{ XK_F11,              VK_F11 },
	{ XK_F12,              VK_F12 },
	{ XK_F13,              VK_F13 },
	{ XK_F14,              VK_F14 },
	{ XK_F15,              VK_F15 },
	{ XK_F16,              VK_F16 },
	{ XK_F17,              VK_F17 },
	{ XK_F18,              VK_F18 },
	{ XK_F19,              VK_F19 },
	{ XK_F20,              VK_F20 },
	{ XK_F21,              VK_F21 },
	{ XK_F22,              VK_F22 },
	{ XK_F23,              VK_F23 },
	{ XK_F24,              VK_F24 },
	{ XK_KP_Tab,           VK_TAB },
	{ XK_KP_Enter,         VK_RETURN },
	{ XK_KP_F1,            VK_F1 },
	{ XK_KP_F2,            VK_F2 },
	{ XK_KP_F3,            VK_F3 },
	{ XK_KP_F4,            VK_F4 },
	{ XK_KP_Home,          VK_HOME },
	{ XK_KP_End,           VK_END },
	{ XK_KP_Page_Up,       VK_PRIOR },
	{ XK_KP_Page_Down,     VK_NEXT },
	{ XK_KP_Begin,         VK_CLEAR },
	{ XK_KP_Insert,        VK_INSERT },
	{ XK_KP_Delete,        VK_DELETE },
	{ XK_KP_Multiply,      VK_MULTIPLY },
	{ XK_KP_Add,           VK_ADD },
	{ XK_KP_Separator,     VK_SEPARATOR },
	{ XK_KP_Subtract,      VK_SUBTRACT },
	{ XK_KP_Decimal,       VK_DECIMAL },
	{ XK_KP_Divide,        VK_DIVIDE },
	{ XK_KP_0,             VK_NUMPAD0 },
	{ XK_KP_1,             VK_NUMPAD1 },
	{ XK_KP_2,             VK_NUMPAD2 },
	{ XK_KP_3,             VK_NUMPAD3 },
	{ XK_KP_4,             VK_NUMPAD4 },
	{ XK_KP_5,             VK_NUMPAD5 },
	{ XK_KP_6,             VK_NUMPAD6 },
	{ XK_KP_7,             VK_NUMPAD7 },
	{ XK_KP_8,             VK_NUMPAD8 },
	{ XK_KP_9,             VK_NUMPAD9 },
	{ XK_Shift_L,          VK_SHIFT },
	{ XK_Shift_R,          VK_SHIFT },
	{ XK_Control_L,        VK_CONTROL },
	{ XK_Control_R,        VK_CONTROL },
	{ XK_Alt_L,            VK_MENU },
	{ XK_Alt_R,            VK_MENU },
	{ XK_Super_L,          VK_LWIN },
	{ XK_Super_R,          VK_RWIN },
	{ XK_Menu,             VK_APPS },
	{ XK_Kanji,            VK_KANJI },
	{ XK_Kana_Shift,       VK_KANA },
	{ XK_colon,			   VK_OEM_1 },
	{ XK_plus,		 	   VK_OEM_PLUS },
	{ XK_comma,			   VK_OEM_COMMA },
	{ XK_minus,		 	   VK_OEM_MINUS },
	{ XK_period, 		   VK_OEM_PERIOD },
	{ XK_slash, 	       VK_OEM_2  },
	{ XK_grave, 		   VK_OEM_3 },
	{ XK_bracketleft, 	   VK_OEM_4 },
	{ XK_backslash,		   VK_OEM_5 },
	{ XK_bracketright,	   VK_OEM_6 },
	{ XK_apostrophe,	   VK_OEM_7 }
};

extern int SCREEN_WIDTH;
extern int SCREEN_HEIGHT;

void MouseAction(double absX, double absY, int button, short wheel, Display *display)
{
	if (change_display) {
		return;
	}
	
	if (button == 0x88) {
		// Double click, do nothing on Linux.
		return;
	}

	if (g_uinput_fd >= 0)
	{
		struct input_event ev[6];
		int i = 0;
		int width = SCREEN_WIDTH;
		int height = SCREEN_HEIGHT;

		if (display != NULL)
		{
			width = DisplayWidth(display, DefaultScreen(display));
			height = DisplayHeight(display, DefaultScreen(display));
		}

		memset(ev, 0, sizeof(ev));

		ev[i].type = EV_ABS;
		ev[i].code = ABS_X;
		ev[i].value = (int)((absX * 32767) / (double)(width > 0 ? width : 1));
		i++;

		ev[i].type = EV_ABS;
		ev[i].code = ABS_Y;
		ev[i].value = (int)((absY * 32767) / (double)(height > 0 ? height : 1));
		i++;

		if (button != 0)
		{
			int btn = 0;
			int down = 1;
			switch (button)
			{
				case MOUSEEVENTF_LEFTDOWN: btn = BTN_LEFT; break;
				case MOUSEEVENTF_RIGHTDOWN: btn = BTN_RIGHT; break;
				case MOUSEEVENTF_MIDDLEDOWN: btn = BTN_MIDDLE; break;
				case MOUSEEVENTF_LEFTUP: btn = BTN_LEFT; down = 0; break;
				case MOUSEEVENTF_RIGHTUP: btn = BTN_RIGHT; down = 0; break;
				case MOUSEEVENTF_MIDDLEUP: btn = BTN_MIDDLE; down = 0; break;
			}
			if (btn != 0)
			{
				ev[i].type = EV_KEY;
				ev[i].code = btn;
				ev[i].value = down;
				i++;
			}
		}

		if (wheel != 0)
		{
			ev[i].type = EV_REL;
			ev[i].code = REL_WHEEL;
			ev[i].value = (wheel > 0 ? 1 : -1);
			i++;
		}

		ev[i].type = EV_SYN;
		ev[i].code = SYN_REPORT;
		ev[i].value = 0;
		i++;

		write(g_uinput_fd, ev, sizeof(struct input_event) * i);
		return;
	}

	if (!x11tst_exports->XTestFakeMotionEvent(display, -1, absX, absY, CurrentTime )) { return; }

	if (button != 0) {
		int mouseDown = 1;

		switch (button) {
			case MOUSEEVENTF_LEFTDOWN:
				button = 1;
				break;
			case MOUSEEVENTF_RIGHTDOWN:
				button = 3;
				break;
			case MOUSEEVENTF_MIDDLEDOWN:
				button = 2;
				break;
			case MOUSEEVENTF_LEFTUP:
				button = 1;
				mouseDown = 0;
				break;
			case MOUSEEVENTF_RIGHTUP:
				button = 3;
				mouseDown = 0;
				break;
			case MOUSEEVENTF_MIDDLEUP:
				button = 2;
				mouseDown = 0;
				break;
			default:
				break;
		}

		if (!x11tst_exports->XTestFakeButtonEvent(display, button, mouseDown, CurrentTime)) { return; }
	}
	else if (wheel != 0) {
		if (wheel > 0) {
			button = Button4;
		}
		else {
			button = Button5;
		}

		if (!x11tst_exports->XTestFakeButtonEvent(display, button, True, CurrentTime)) { return; }
		x11tst_exports->XFlush(display);

		if (!x11tst_exports->XTestFakeButtonEvent(display, button, False, CurrentTime)) { return; }
	}

	x11tst_exports->XFlush(display);
}


void KeyAction(unsigned char vk, int up, Display *display) 
{
	int i = 0;
	unsigned int keysym = 0;
	unsigned int keycode = 0;
	if (up == 4) { up = 0; }

	if (g_uinput_fd >= 0)
	{
		unsigned short code = 0;
		for (i = 0; i < g_uinput_keymapLen; i++)
		{
			if (g_uinput_keymap[i].vk == vk)
			{
				code = g_uinput_keymap[i].keycode;
				break;
			}
		}
		if (code != 0)
		{
			struct input_event ev[2];
			memset(ev, 0, sizeof(ev));
			ev[0].type = EV_KEY;
			ev[0].code = code;
			ev[0].value = !up;
			ev[1].type = EV_SYN;
			ev[1].code = SYN_REPORT;
			ev[1].value = 0;
			write(g_uinput_fd, ev, sizeof(ev));
		}
		if (vk == VK_SHIFT) { SHIFT_STATE = !up; }
		return;
	}

	if (up && (vk == 0x14 || vk == 0x90 || vk == 0x91))
	{
		XkbStateRec ptr;
		xkb_exports->XkbGetState(display, XkbUseCoreKbd, &ptr);

		switch (vk)
		{
			case 0x14: // CAPS LOCK
				xkb_exports->XkbLockModifiers(display, XkbUseCoreKbd, LockMask, (ptr.mods & 2) == 2 ? 0 : 2);
				break;
			case 0x90: // NUM LOCK
				xkb_exports->XkbLockModifiers(display, XkbUseCoreKbd, Mod2Mask, (ptr.mods & 16) == 16 ? 0 : 16);
				break;
			case 0x91: // SCROLL LOCK
				xkb_exports->XkbLockModifiers(display, XkbUseCoreKbd, Mod3Mask, (ptr.mods & 32) == 32 ? 0 : 32);
				break;
		}
		x11_exports->XSync(display, 0);	// Sync with XServer
		xkb_exports->XkbGetState(display, XkbUseCoreKbd, &ptr);
		char buffer[5];
		((unsigned short*)buffer)[0] = (unsigned short)htons((unsigned short)MNG_KVM_KEYSTATE);		// Write the type
		((unsigned short*)buffer)[1] = (unsigned short)htons((unsigned short)5);					// Write the size
		buffer[4] = (((ptr.mods & 16) == 16) | (((ptr.mods & 32) == 32) << 1) | (((ptr.mods & 2) == 2) << 2));
		ignore_result(write(slave2master[1], buffer, sizeof(buffer)));
	}

	if (change_display)
	{
		return;
	}

	for (i = 0; i < g_keymapLen; i++) 
	{
		if (g_keymap[i].vk == vk) 
		{
			keysym = g_keymap[i].keysym;
			break;
		}
	}
	if (keysym == 0) 
	{
		keycode = x11tst_exports->XKeysymToKeycode(display, vk);
	}
	else 
	{
		keycode = x11tst_exports->XKeysymToKeycode(display, keysym);
	}

	//printf("%x %x %d %d\n", keysym, vk, keycode, up);
	if (keycode != 0) 
	{
		//ILIBLOGMESSAGEX("VK: %u [%d]", vk, up);

		if (!x11tst_exports->XTestFakeKeyEvent(display, keycode, !up, 0)) { return; }
		x11tst_exports->XFlush(display);
		if (vk == VK_SHIFT) { SHIFT_STATE = !up; }
	}
}
void KeyActionUnicode_UNMAP_ALL(Display *display)
{
	int i;
	for (i = 0; i < g_keyboardMapCount; ++i)
	{
		if (g_keyboardMap[i] != 0) 
		{
			kvm_keyboard_unmap_unicode_key(display, g_keyboardMap[i]);
			g_keyboardMap[i] = 0; 
		}
	}
	g_keyboardMapIndex = 0;
}
void KeyActionUnicode(uint16_t unicode, int up, Display *display)
{
	if (change_display) { return; }

	if (up == 0)
	{
		int exists = 0;
		int mapping = 0;

		// Check if a primary mapping already exists
		mapping = kvm_keyboard_map_unicode_key(display, unicode, &exists);
		if (exists == 0)
		{
			if (g_keyboardMap[g_keyboardMapIndex] != 0)
			{
				mapping = g_keyboardMap[g_keyboardMapIndex] = kvm_keyboard_update_map_unicode_key(display, unicode, g_keyboardMap[g_keyboardMapIndex]);	// Create a key mapping on an unmapped key
			}
			else
			{
				mapping = g_keyboardMap[g_keyboardMapIndex] = kvm_keyboard_map_unicode_key(display, unicode, NULL);	// Create a key mapping on an unmapped key
			}
		}
		if (mapping > 0)
		{
			x11tst_exports->XTestFakeKeyEvent(display, mapping, 1, 0);
			x11tst_exports->XTestFakeKeyEvent(display, mapping, 0, 15);
			x11tst_exports->XFlush(display);
			
			if (exists == 0)
			{
				if (++g_keyboardMapIndex >= g_keyboardMapCount)
				{
					g_keyboardMapIndex = 0;
				}
			}
		}
	}
}
