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

#include "linux_kvm.h"
#include "meshcore/meshdefines.h"
#include "microstack/ILibParsers.h"
#include "microstack/ILibAsyncSocket.h"
#include "microstack/ILibAsyncServerSocket.h"
#include "microstack/ILibProcessPipe.h"
#include <sys/wait.h>
#include <limits.h>
#include <time.h>

#include <sys/ipc.h>
#include <sys/shm.h>
#include <X11/extensions/XShm.h>
#include <X11/keysym.h>
#include <X11/Xlib.h>
#include <dlfcn.h>

#if !defined(_FREEBSD)
	#include <sys/prctl.h>
#endif

#include "linux_events.h"
#include "linux_compression.h"

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
extern uint32_t crc32c(uint32_t crc, const unsigned char* buf, uint32_t len);
extern char* g_ILibCrashDump_path;

typedef struct kvm_keydata
{
	int delay;
	uint8_t up;
	uint16_t data;
}kvm_keydata;

typedef enum KVM_MouseCursors
{
	KVM_MouseCursor_NOCHANGE = -1,
	KVM_MouseCursor_ARROW = 0,
	KVM_MouseCursor_APPSTARTING = 1,
	KVM_MouseCursor_CROSS = 2,
	KVM_MouseCursor_HAND = 3,
	KVM_MouseCursor_HELP = 4,
	KVM_MouseCursor_IBEAM = 5,
	KVM_MouseCursor_NO = 6,
	KVM_MouseCursor_SIZEALL = 7,
	KVM_MouseCursor_SIZENESW = 8,
	KVM_MouseCursor_SIZENS = 9,
	KVM_MouseCursor_SIZENWSE = 10,
	KVM_MouseCursor_SIZEWE = 11,
	KVM_MouseCursor_UPARROW = 12,
	KVM_MouseCursor_WAIT = 13,
	KVM_MouseCursor_NONE = 14,
	KVM_MouseCursor_NOTALLOWED = 15
}KVM_MouseCursors;

typedef struct _XkbStateNotifyEvent 
{
	int 			type;				/* XkbAnyEvent */
	unsigned long 	serial;				/* # of last req processed by server */
	int 			send_event;			/* is this from a SendEvent request? */
	void			*display;			/* Display the event was read from */
	uint64_t 		time;				/* milliseconds */
	int 			xkb_type;			/* XkbStateNotify */
	int 			device;				/* device ID */
	unsigned int 	changed;			/* mask of changed state components */
	int 			group;				/* keyboard group */
	int 			base_group;			/* base keyboard group */
	int 			latched_group;		/* latched keyboard group */
	int 			locked_group;		/* locked keyboard group */
	unsigned int	mods;				/* modifier state */
	unsigned int 	base_mods;			/* base modifier state */
	unsigned int	latched_mods;		/* latched modifiers */
	unsigned int	locked_mods;		/* locked modifiers */
	int 			compat_state;		/* compatibility state */
	unsigned char	grab_mods;			/* mods used for grabs */
	unsigned char	compat_grab_mods;	/* grab mods for non-XKB clients */
	unsigned char	lookup_mods;		/* mods sent to clients */
	unsigned char	compat_lookup_mods; /* mods sent to non-XKB clients */
	int 			ptr_buttons;		/* pointer button state */
	char			keycode;			/* keycode that caused the change */
	char 			event_type;			/* KeyPress or KeyRelease */
	char 			req_major;			/* Major opcode of request */
	char 			req_minor;			/* Minor opcode of request */
} XkbStateNotifyEvent;

int curcursor = KVM_MouseCursor_HELP;
int SLAVELOG = 0;

int SCREEN_NUM = 0;
int SCREEN_WIDTH = 0;
int SCREEN_HEIGHT = 0;
int SCREEN_DEPTH = 0;
int TILE_WIDTH = 0;
int TILE_HEIGHT = 0;
int TILE_WIDTH_COUNT = 0;
int TILE_HEIGHT_COUNT = 0;
int COMPRESSION_RATIO = 0;
int SCALING_FACTOR = 1024;		// Scaling factor, 1024 = 100%
int SCALING_FACTOR_NEW = 1024;	// Desired scaling factor, 1024 = 100%
int FRAME_RATE_TIMER = 0;
struct tileInfo_t **g_tileInfo = NULL;
pthread_t kvmthread = (pthread_t)NULL;
Display *eventdisplay = NULL;
int g_remotepause = 0;
int g_pause = 0;
int g_restartcount = 0;
int g_totalRestartCount = 0;
int g_shutdown = 0;
int change_display = 0;
pid_t g_slavekvm = 0;
int master2slave[2];
int slave2master[2];
char CURRENT_XDISPLAY[256];
int CURRENT_DISPLAY_ID = -1;

FILE *logFile = NULL;
int g_enableEvents = 0;
extern int gRemoteMouseRenderDefault;

int remoteMouseX = 0, remoteMouseY = 0;

extern void* tilebuffer;
extern char **environ;
struct timespec inputtime;
uint32_t inputcounter = 0;
int SHIFT_STATE = 0;

typedef struct x11ext_struct
{
	void *xext_lib;
	Bool(*XShmDetach)(Display *d, XShmSegmentInfo *si);
	Bool(*XShmGetImage)(Display *dis, Drawable d, XImage *image, int x, int y, unsigned long plane_mask);
	Bool(*XShmAttach)(Display *d, XShmSegmentInfo *si);
	XImage*(*XShmCreateImage)(Display *display, Visual *visual, unsigned int depth, int format, char *data, XShmSegmentInfo *shminfo, unsigned int width, unsigned int height);
}x11ext_struct;
x11ext_struct *x11ext_exports = NULL;
extern x11tst_struct *x11tst_exports;
x11_struct *x11_exports = NULL;

typedef struct xfixes_struct
{
	void *xfixes_lib;
	Bool(*XFixesSelectCursorInput)(Display *d, Window w, int i);
	Bool(*XFixesQueryExtension)(Display *d, int *eventbase, int *errorbase);
	void*(*XFixesGetCursorImage)(Display *d);
	void*(*XFixesGetCursorImageAndName)(Display *d);
}xfixes_struct;
xfixes_struct *xfixes_exports = NULL;
xkb_struct *xkb_exports = NULL;

void kvm_keyboard_unmap_unicode_key(Display *display, int keycode)
{
	// Delete a keymapping that we created previously
	KeySym keysym_list[] = { 0 };
	x11_exports->XChangeKeyboardMapping(display, keycode, 1, keysym_list, 1);
	x11_exports->XSync(display, 0);
}
int kvm_keyboard_update_map_unicode_key(Display *display, uint16_t unicode, int keycode)
{
	char unicodestring[6];

	// Convert the unicode character to something xorg will understand
	if (sprintf_s(unicodestring, sizeof(unicodestring), "U%04X", unicode) < 0) { return(keycode); }

	// Map the unicode character to one of the unused keys above
	KeySym sym = x11_exports->XStringToKeysym(unicodestring);
	KeySym keysym_list[] = { sym, sym };
	x11_exports->XChangeKeyboardMapping(display, keycode, 2, keysym_list, 1);
	x11_exports->XSync(display, 0);
	return(keycode);
}
int kvm_keyboard_map_unicode_key(Display *display, uint16_t unicode, int *alreadyExists)
{
	KeySym *keysyms = NULL;
	int keysyms_per_keycode = 0;
	int keycode_low, keycode_high;
	int empty_keycode = 0;
	int i, j, keycodeIndex;
	char unicodestring[6];
	if (alreadyExists != NULL) { *alreadyExists = 0; }

	// Convert the unicode character to something xorg will understand
	if (sprintf_s(unicodestring, sizeof(unicodestring), "U%04X", unicode) < 0) { return(0); }

	x11_exports->XDisplayKeycodes(display, &keycode_low, &keycode_high);
	keysyms = x11_exports->XGetKeyboardMapping(display, keycode_low, keycode_high - keycode_low, &keysyms_per_keycode);

	KeySym sym = x11_exports->XStringToKeysym(unicodestring);

	for (i = keycode_low; i <= keycode_high; i++)
	{
		keycodeIndex = (i - keycode_low) * keysyms_per_keycode;
		if (keysyms[keycodeIndex] == sym) { if (alreadyExists != NULL) { *alreadyExists = 1; } empty_keycode = i; break; }
		if (empty_keycode == 0)
		{
			for (j = 0; j < keysyms_per_keycode; j++)
			{
				if (keysyms[keycodeIndex + j] != 0) { break; }
			}
			if (j == keysyms_per_keycode) { empty_keycode = i; }
		}
	}

	x11_exports->XFree(keysyms);

	if (empty_keycode > 0)
	{
		KeySym keysym_list[] = { sym, sym };
		x11_exports->XChangeKeyboardMapping(display, empty_keycode, 2, keysym_list, 1);
		x11_exports->XSync(display, 0);
	}

	return(empty_keycode);
}

void kvm_server_sighandler(int sig, siginfo_t *siginfo, void *context)
{
	g_shutdown = 1;
}

void kvm_send_resolution()
{
	char buffer[10];
	((unsigned short*)buffer)[0] = (unsigned short)htons((unsigned short)MNG_KVM_SCREENSize);	// Write the type
	((unsigned short*)buffer)[1] = (unsigned short)htons((unsigned short)8);					// Write the size
	((unsigned short*)buffer)[2] = (unsigned short)htons((unsigned short)SCREEN_WIDTH);			// Width
	((unsigned short*)buffer)[3] = (unsigned short)htons((unsigned short)SCREEN_HEIGHT);		// Height
	ignore_result(write(slave2master[1], buffer, 8));
}

void kvm_send_display_list()
{
	char buffer[1024];
	int screen_count = 1;
	int i;

	if (x11_exports != NULL && eventdisplay != NULL) { screen_count = x11_exports->XScreenCount(eventdisplay); }

	((unsigned short*)buffer)[0] = (unsigned short)htons((unsigned short)MNG_KVM_DISPLAYS);		// Write the type
	((unsigned short*)buffer)[1] = (unsigned short)htons((unsigned short)(4 + (screen_count * 2)));	// Write the size
	buffer[4] = (unsigned char)screen_count;													// Count
	buffer[5] = (unsigned char)CURRENT_DISPLAY_ID;												// Current Display
	for (i = 0; i < screen_count; ++i) { ((unsigned short*)buffer)[3 + i] = (unsigned short)htons((unsigned short)i); }
	ignore_result(write(slave2master[1], buffer, 4 + (screen_count * 2)));
}

int kvm_init(int displayNo)
{
	int opcode, event_base, error_base, major, minor;
	int first_event, first_error;

	if (x11_exports == NULL)
	{
		if ((x11_exports = (x11_struct*)malloc(sizeof(x11_struct))) == NULL) ILIBCRITICALEXIT(254);
		memset(x11_exports, 0, sizeof(x11_struct));
		x11_exports->x11_lib = dlopen("libX11.so.6", RTLD_LAZY);
		if (x11_exports->x11_lib == NULL) { free(x11_exports); x11_exports = NULL; return(-1); }

		((void**)x11_exports)[1] = (void*)dlsym(x11_exports->x11_lib, "XOpenDisplay");
		((void**)x11_exports)[2] = (void*)dlsym(x11_exports->x11_lib, "XCloseDisplay");
		((void**)x11_exports)[3] = (void*)dlsym(x11_exports->x11_lib, "XFlush");
		((void**)x11_exports)[4] = (void*)dlsym(x11_exports->x11_lib, "XKeysymToKeycode");
		((void**)x11_exports)[5] = (void*)dlsym(x11_exports->x11_lib, "XQueryExtension");
		((void**)x11_exports)[6] = (void*)dlsym(x11_exports->x11_lib, "XConnectionNumber");
		((void**)x11_exports)[7] = (void*)dlsym(x11_exports->x11_lib, "XGetAtomName");
		((void**)x11_exports)[8] = (void*)dlsym(x11_exports->x11_lib, "XNextEvent");
		((void**)x11_exports)[9] = (void*)dlsym(x11_exports->x11_lib, "XPending");
		((void**)x11_exports)[10] = (void*)dlsym(x11_exports->x11_lib, "XRootWindow");
		((void**)x11_exports)[11] = (void*)dlsym(x11_exports->x11_lib, "XSync");
		((void**)x11_exports)[12] = (void*)dlsym(x11_exports->x11_lib, "XFree");
		((void**)x11_exports)[13] = (void*)dlsym(x11_exports->x11_lib, "XSelectInput");
		((void**)x11_exports)[14] = (void*)dlsym(x11_exports->x11_lib, "XGetWindowAttributes");
		((void**)x11_exports)[15] = (void*)dlsym(x11_exports->x11_lib, "XChangeWindowAttributes");
		((void**)x11_exports)[16] = (void*)dlsym(x11_exports->x11_lib, "XQueryPointer");
		((void**)x11_exports)[17] = (void*)dlsym(x11_exports->x11_lib, "XDisplayKeycodes");
		((void**)x11_exports)[18] = (void*)dlsym(x11_exports->x11_lib, "XGetKeyboardMapping");
		((void**)x11_exports)[19] = (void*)dlsym(x11_exports->x11_lib, "XStringToKeysym");
		((void**)x11_exports)[20] = (void*)dlsym(x11_exports->x11_lib, "XChangeKeyboardMapping");
		((void**)x11_exports)[21] = (void*)dlsym(x11_exports->x11_lib, "XScreenCount");
	}

	if (x11tst_exports == NULL)
	{
		if ((x11tst_exports = (x11tst_struct*)malloc(sizeof(x11tst_struct))) == NULL) ILIBCRITICALEXIT(254);
		memset(x11tst_exports, 0, sizeof(x11tst_struct));
		x11tst_exports->x11tst_lib = dlopen("libXtst.so.6", RTLD_LAZY);
		if (x11tst_exports->x11tst_lib == NULL) { free(x11tst_exports); x11tst_exports = NULL; return(-1); }

		((void**)x11tst_exports)[1] = (void*)dlsym(x11tst_exports->x11tst_lib, "XTestFakeMotionEvent");
		((void**)x11tst_exports)[2] = (void*)dlsym(x11tst_exports->x11tst_lib, "XTestFakeButtonEvent");
		((void**)x11tst_exports)[3] = (void*)dlsym(x11tst_exports->x11tst_lib, "XTestFakeKeyEvent");
		((void**)x11tst_exports)[4] = (void*)dlsym(x11tst_exports->x11tst_lib, "XFlush");
		((void**)x11tst_exports)[5] = (void*)dlsym(x11tst_exports->x11tst_lib, "XKeysymToKeycode");
	}

	if (x11ext_exports == NULL)
	{
		if ((x11ext_exports = (x11ext_struct*)malloc(sizeof(x11ext_struct))) == NULL) ILIBCRITICALEXIT(254);
		memset(x11ext_exports, 0, sizeof(x11ext_struct));
		x11ext_exports->xext_lib = dlopen("libXext.so.6", RTLD_LAZY);
		if (x11ext_exports->xext_lib == NULL) { free(x11ext_exports); x11ext_exports = NULL; return(-1); }

		((void**)x11ext_exports)[1] = (void*)dlsym(x11ext_exports->xext_lib, "XShmDetach");
		((void**)x11ext_exports)[2] = (void*)dlsym(x11ext_exports->xext_lib, "XShmGetImage");
		((void**)x11ext_exports)[3] = (void*)dlsym(x11ext_exports->xext_lib, "XShmAttach");
		((void**)x11ext_exports)[4] = (void*)dlsym(x11ext_exports->xext_lib, "XShmCreateImage");
	}

	if (xfixes_exports == NULL)
	{
		if ((xfixes_exports = (xfixes_struct*)malloc(sizeof(xfixes_struct))) == NULL) ILIBCRITICALEXIT(254);
		memset(xfixes_exports, 0, sizeof(xfixes_struct));
		xfixes_exports->xfixes_lib = dlopen("libXfixes.so.3", RTLD_LAZY);
		if (xfixes_exports->xfixes_lib == NULL) { free(xfixes_exports); xfixes_exports = NULL; }
		else
		{
			((void**)xfixes_exports)[1] = (void*)dlsym(xfixes_exports->xfixes_lib, "XFixesSelectCursorInput");
			((void**)xfixes_exports)[2] = (void*)dlsym(xfixes_exports->xfixes_lib, "XFixesQueryExtension");
			((void**)xfixes_exports)[3] = (void*)dlsym(xfixes_exports->xfixes_lib, "XFixesGetCursorImage");
			((void**)xfixes_exports)[4] = (void*)dlsym(xfixes_exports->xfixes_lib, "XFixesGetCursorImageAndName");
		}
	}

	if (xkb_exports == NULL)
	{
		if ((xkb_exports = (xkb_struct*)malloc(sizeof(xkb_struct))) == NULL) ILIBCRITICALEXIT(254);
		memset(xkb_exports, 0, sizeof(xkb_struct));
		xkb_exports->xkb_lib = dlopen("libX11.so.6", RTLD_LAZY);
		if (xkb_exports->xkb_lib == NULL) { free(xkb_exports); xkb_exports = NULL; }
		else
		{
			((void**)xkb_exports)[1] = (void*)dlsym(xkb_exports->xkb_lib, "XkbGetState");
			((void**)xkb_exports)[2] = (void*)dlsym(xkb_exports->xkb_lib, "XkbLockModifiers");
			((void**)xkb_exports)[3] = (void*)dlsym(xkb_exports->xkb_lib, "XkbQueryExtension");
			((void**)xkb_exports)[4] = (void*)dlsym(xkb_exports->xkb_lib, "XkbSelectEvents");
		}
	}

	sprintf_s(CURRENT_XDISPLAY, sizeof(CURRENT_XDISPLAY), ":%d", (int)displayNo);
	CURRENT_DISPLAY_ID = displayNo;
	eventdisplay = x11_exports->XOpenDisplay(CURRENT_XDISPLAY);

	if (eventdisplay == NULL) {
		char tmpBuff[4096];
		sprintf_s(tmpBuff, sizeof(tmpBuff), "XOpenDisplay(%s) failed, using XAUTHORITY: %s", CURRENT_XDISPLAY, getenv("XAUTHORITY"));
		if (logFile) { fprintf(logFile, "XOpenDisplay(%s) failed, using XAUTHORITY: %s\n", CURRENT_XDISPLAY, getenv("XAUTHORITY")); fflush(logFile); }
		return -1;
	}

	SCREEN_NUM = DefaultScreen(eventdisplay);
	SCREEN_WIDTH = DisplayWidth(eventdisplay, SCREEN_NUM);
	SCREEN_HEIGHT = DisplayHeight(eventdisplay, SCREEN_NUM);
	SCREEN_DEPTH = DefaultDepth(eventdisplay, SCREEN_NUM);

	if (logFile) { fprintf(logFile, "SLAVE/KVM Initialized: %d x %d x %d bpp\n", SCREEN_WIDTH, SCREEN_HEIGHT, SCREEN_DEPTH); fflush(logFile); }

	TILE_WIDTH = 128;
	TILE_HEIGHT = 128;
	TILE_HEIGHT_COUNT = SCREEN_HEIGHT / TILE_HEIGHT;
	TILE_WIDTH_COUNT = SCREEN_WIDTH / TILE_WIDTH;

	reset_tile_info(0);

	if (!x11_exports->XQueryExtension(eventdisplay, "MIT-SHM", &opcode, &event_base, &error_base)) return -1;
	if (!x11ext_exports->XShmQueryExtension(eventdisplay)) return -1;

	x11_exports->XSync(eventdisplay, 0);
	return 0;
}

int kvm_fetch_currentCursor(Display *display)
{
	int cursor = curcursor;
	if (xfixes_exports != NULL)
	{
		XFixesCursorImage *ci = (XFixesCursorImage*)xfixes_exports->XFixesGetCursorImage(display);
		if (ci != NULL)
		{
			if (ci->name != NULL)
			{
				if (strcmp(ci->name, "bottom_left_corner") == 0 || strcmp(ci->name, "sw-resize") == 0) { cursor = KVM_MouseCursor_SIZENESW; }
				if (strcmp(ci->name, "bottom_right_corner") == 0 || strcmp(ci->name, "se-resize") == 0) { cursor = KVM_MouseCursor_SIZENWSE; }
				if (strcmp(ci->name, "bottom_side") == 0) { cursor = KVM_MouseCursor_SIZENS; }
				if (strcmp(ci->name, "fleur") == 0) { cursor = KVM_MouseCursor_SIZEALL; }
				if (strcmp(ci->name, "hand1") == 0 || strcmp(ci->name, "pointer") == 0) { cursor = KVM_MouseCursor_HAND; }
				if (strcmp(ci->name, "hand2") == 0) { cursor = KVM_MouseCursor_HAND; }
				if (strcmp(ci->name, "left_ptr") == 0) { cursor = KVM_MouseCursor_ARROW; }
				if (strcmp(ci->name, "left_side") == 0 || strcmp(ci->name, "w-resize") == 0 || strcmp(ci->name, "e-resize") == 0) { cursor = KVM_MouseCursor_SIZEWE; }
				if (strcmp(ci->name, "right_side") == 0) { cursor = KVM_MouseCursor_SIZEWE; }
				if (strcmp(ci->name, "top_left_corner") == 0 || strcmp(ci->name, "nw-resize") == 0) { cursor = KVM_MouseCursor_SIZENWSE; }
				if (strcmp(ci->name, "top_right_corner") == 0 || strcmp(ci->name, "ne-resize") == 0) { cursor = KVM_MouseCursor_SIZENESW; }
				if (strcmp(ci->name, "top_side") == 0) { cursor = KVM_MouseCursor_SIZENS; }
				if (strcmp(ci->name, "watch") == 0) { cursor = KVM_MouseCursor_WAIT; }
				if (strcmp(ci->name, "top_side") == 0 || strcmp(ci->name, "n-resize") == 0 || strcmp(ci->name, "s-resize") == 0) { cursor = KVM_MouseCursor_SIZENS; }
				if (strcmp(ci->name, "xterm") == 0 || strcmp(ci->name, "ibeam") == 0 || strcmp(ci->name, "text") == 0) { cursor = KVM_MouseCursor_IBEAM; }
			}
			x11_exports->XFree(ci);
		}
	}
	return(cursor);
}

void* kvm_server_mainloop(void* parm)
{
	int maxsleep;
	Window rr, cr;
	int rx, ry, wx, wy, rs;
	unsigned int mr;
	char *cimage;

	int x, y, height, width, r, c;
	int sentHideCursor = 0;
	long long desktopsize = 0;
	long long tilesize = 0;

	void *desktop = NULL;
	XImage *image = NULL;
	eventdisplay = NULL;
	Display *imagedisplay = NULL, *cursordisplay = NULL;
	void *buf = NULL;
	int event_base = 0, error_base = 0, cursor_descriptor = -1;
	int kbevent_base = 0;
	ssize_t written;
	XShmSegmentInfo shminfo;
	default_JPEG_error_handler = kvm_server_jpegerror;

	struct timeval tv;
	fd_set readset;
	fd_set errorset;
	fd_set writeset;
	XEvent XE;

	unsigned short currentDisplayId = 0;
	int isWayland = 0;

	if (logFile) { fprintf(logFile, "Checking $DISPLAY and $WAYLAND_DISPLAY\n"); fflush(logFile); }
	for (char **env = environ; *env; ++env)
	{
		int envLen = (int)strnlen_s(*env, INT_MAX);
		int i = ILibString_IndexOf(*env, envLen, "=", 1);
		if (i > 0)
		{
			if (i == 7 && strncmp("DISPLAY", *env, 7) == 0)
			{
				currentDisplayId = (unsigned short)atoi(*env + i + 2);
				if (logFile) { fprintf(logFile, "ENV[DISPLAY] = %s\n", *env + i + 2); fflush(logFile); }
			}
			if (i == 15 && strncmp("WAYLAND_DISPLAY", *env, 15) == 0)
			{
				isWayland = 1;
				if (logFile) { fprintf(logFile, "ENV[WAYLAND_DISPLAY] = %s\n", *env + i + 2); fflush(logFile); }
			}
		}
	}

	if (isWayland)
	{
		extern void uinput_init();
		uinput_init();
	}

	// Init the kvm
	if (logFile) { fprintf(logFile, "Before kvm_init(%d).\n", currentDisplayId); fflush(logFile); }
	if (kvm_init(currentDisplayId) != 0 && !isWayland) { return (void*)-1; }
	kvm_send_display_list();
	//fprintf(logFile, "After kvm_init.\n"); fflush(logFile);

	g_shutdown = 0;

	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_sigaction = kvm_server_sighandler;
	sigemptyset(&action.sa_mask);
	action.sa_flags = SA_SIGINFO;
	ignore_result(sigaction(SIGTERM, &action, NULL));

	int ptr = 0;
	int ptr2 = 0;
	int len = 0;
	char pchRequest2[30000];
	ssize_t cbBytesRead = 0;

	char *pw_node_env = getenv("MESH_PIPEWIRE_NODE");
	int pw_node_id = pw_node_env ? atoi(pw_node_env) : 0;
	
	if (pw_node_id > 0)
	{
		if (logFile) fprintf(logFile, "KVM: Selecting Wayland/PipeWire capture backend (Node ID: %d)\n", pw_node_id);
		extern int pw_client_init();
		extern int pw_client_start_streaming(uint32_t node_id);
		if (!pw_client_init() || !pw_client_start_streaming(pw_node_id)) {
			if (logFile) fprintf(logFile, "KVM Critical: PipeWire initialization failed. Closing session.\n");
			g_shutdown = 1;
		}
	}
	else if (!isWayland)
	{
		if (logFile) fprintf(logFile, "KVM: Selecting X11/XShm capture backend\n");
	}
	else
	{
		if (logFile) fprintf(logFile, "KVM Critical: Running on Wayland but no PipeWire node provided. Capture unavailable.\n");
		g_shutdown = 1;
	}

	while (!g_shutdown) 
	{
		for (r = 0; r < TILE_HEIGHT_COUNT; r++) 
		{
			for (c = 0; c < TILE_WIDTH_COUNT; c++) 
			{
				g_tileInfo[r][c].flag = TILE_TODO;
#ifdef KVM_ALL_TILES
				g_tileInfo[r][c].crc = 0xFF;
#endif
			}
		}
		
		if (pw_node_id == 0)
		{
			// X11 Path
			CheckDesktopSwitch(1);
			imagedisplay = x11_exports->XOpenDisplay(CURRENT_XDISPLAY);
			if (imagedisplay == NULL) { g_shutdown = 1; break; }

			if (DisplayWidth(imagedisplay, CURRENT_DISPLAY_ID) != SCREEN_WIDTH ||
				DisplayHeight(imagedisplay, CURRENT_DISPLAY_ID) != SCREEN_HEIGHT ||
				DefaultDepth(imagedisplay, CURRENT_DISPLAY_ID) != SCREEN_DEPTH)
			{
				SCREEN_HEIGHT = DisplayHeight(imagedisplay, CURRENT_DISPLAY_ID);
				SCREEN_WIDTH = DisplayWidth(imagedisplay, CURRENT_DISPLAY_ID);
				SCREEN_DEPTH = DefaultDepth(imagedisplay, CURRENT_DISPLAY_ID);
				if (logFile) { fprintf(logFile, "SLAVE/KVM Resolution Changed: %d x %d x %d bpp\n", SCREEN_WIDTH, SCREEN_HEIGHT, SCREEN_DEPTH); fflush(logFile); }
				kvm_send_resolution();
				reset_tile_info(TILE_HEIGHT_COUNT);
				TILE_HEIGHT_COUNT = SCREEN_HEIGHT / TILE_HEIGHT;
				TILE_WIDTH_COUNT = SCREEN_WIDTH / TILE_WIDTH;
				x11_exports->XCloseDisplay(imagedisplay);
				continue;
			}

			image = x11ext_exports->XShmCreateImage(imagedisplay,
				DefaultVisual(imagedisplay, SCREEN_NUM),
				SCREEN_DEPTH,
				ZPixmap, NULL, &shminfo, SCREEN_WIDTH, SCREEN_HEIGHT);
			shminfo.shmid = shmget(IPC_PRIVATE, image->bytes_per_line * image->height, IPC_CREAT | 0777);
			shminfo.shmaddr = image->data = shmat(shminfo.shmid, 0, 0);
			shminfo.readOnly = False;
			x11ext_exports->XShmAttach(imagedisplay, &shminfo);
			x11ext_exports->XShmGetImage(imagedisplay, RootWindowOfScreen(ScreenOfDisplay(imagedisplay, CURRENT_DISPLAY_ID)), image, 0, 0, AllPlanes);

			if (image == NULL) { g_shutdown = 1; }
			else {
				getScreenBuffer((char **)&desktop, &desktopsize, image);
				x11ext_exports->XShmDetach(imagedisplay, &shminfo);
				XDestroyImage(image);
				shmdt(shminfo.shmaddr);
				shmctl(shminfo.shmid, IPC_RMID, 0);
			}
			x11_exports->XCloseDisplay(imagedisplay);
		}
		else
		{
			// PipeWire Path
			void *pw_data;
			int pw_w, pw_h, pw_s, pw_f;
			extern int pw_client_get_frame(void **data, int *width, int *height, int *stride, int *format);
			if (pw_client_get_frame(&pw_data, &pw_w, &pw_h, &pw_s, &pw_f))
			{
				if (pw_w != SCREEN_WIDTH || pw_h != SCREEN_HEIGHT)
				{
					SCREEN_WIDTH = pw_w;
					SCREEN_HEIGHT = pw_h;
					if (logFile) { fprintf(logFile, "SLAVE/KVM PipeWire Resolution Changed: %d x %d\n", SCREEN_WIDTH, SCREEN_HEIGHT); fflush(logFile); }
					kvm_send_resolution();
					reset_tile_info(TILE_HEIGHT_COUNT);
					TILE_HEIGHT_COUNT = SCREEN_HEIGHT / TILE_HEIGHT;
					TILE_WIDTH_COUNT = SCREEN_WIDTH / TILE_WIDTH;
					continue;
				}
				getScreenBufferFromPipeWire((char **)&desktop, &desktopsize, pw_data, pw_w, pw_h, pw_s, pw_f);
			}
			else { g_shutdown = 1; }
		}

		if (g_shutdown) break;

		for (r = 0; r < TILE_HEIGHT_COUNT; r++) {
			for (c = 0; c < TILE_WIDTH_COUNT; c++) {
				height = TILE_HEIGHT * r;
				width = TILE_WIDTH * c;

				if (g_shutdown) { c = TILE_WIDTH_COUNT; r = TILE_HEIGHT_COUNT; break; }

				if (g_tileInfo[r][c].flag == TILE_SENT || g_tileInfo[r][c].flag == TILE_DONT_SEND) {
					continue;
				}

				getTileAt(width, height, &buf, &tilesize, desktop, desktopsize, r, c);

				if (buf && !g_shutdown)
				{
					written = write(slave2master[1], buf, tilesize);
					fsync(slave2master[1]);
					free(buf);
					if (written == -1) { g_shutdown = 1; break; }
				}
			}
		}
	}

	if (logFile) { fprintf(logFile, "KVM Slave shutting down...\n"); fflush(logFile); }
	
	extern void uinput_close();
	extern void pw_client_cleanup();
	uinput_close();
	pw_client_cleanup();

	if (desktop != NULL) free(desktop);
	if (g_tileInfo != NULL) 
	{
		for (r = 0; r < TILE_HEIGHT_COUNT; r++) free(g_tileInfo[r]);
		free(g_tileInfo);
	}
	return (void*)0;
}

void* kvm_relay_readSink(void *pipe, char *buffer, int bufferLen, int *interrupted)
{
	ILibKVM_WriteHandler writeHandler = (ILibKVM_WriteHandler)((void**)ILibMemory_Extra(pipe))[0];
	void *reserved = ((void**)ILibMemory_Extra(pipe))[1];
	void *chain = ((void**)ILibMemory_Extra(pipe))[2];

	UNREFERENCED_PARAMETER(chain);
	UNREFERENCED_PARAMETER(interrupted);

	return((void*)(uint64_t)writeHandler(buffer, bufferLen, reserved));
}

void kvm_relay_brokenPipeSink_2(void *chain, void *user)
{
	UNREFERENCED_PARAMETER(chain);
	UNREFERENCED_PARAMETER(user);
	kvm_cleanup();
}

void kvm_relay_brokenPipeSink(void *sender)
{
	void *chain = ((void**)ILibMemory_Extra(sender))[2];

	if (g_slavekvm != 0)
	{
		int r;
		waitpid(g_slavekvm, &r, WNOHANG);
		g_slavekvm = 0;
	}

	ILibLifeTime_AddEx(ILibGetBaseTimer(chain), sender, 4000, kvm_relay_brokenPipeSink_2, NULL);	
}

void* kvm_relay_restart(int paused, void *processPipeMgr, ILibKVM_WriteHandler writeHandler, void *reserved, int uid, char* authToken, char *dispid, int pipewire_node)
{
	int r;
	int count = 0;
	ILibProcessPipe_Pipe slave_out;

	if (g_slavekvm != 0) 
	{
		kill(g_slavekvm, SIGKILL);
		waitpid(g_slavekvm, &r, 0);
		g_slavekvm = 0;
	}

	r = pipe(slave2master);
	r = pipe(master2slave);

	// Two Phase is ok here, because all our fork/vfork calls always happen on the same thread
	fcntl(slave2master[0], F_SETFD, FD_CLOEXEC);
	fcntl(slave2master[1], F_SETFD, FD_CLOEXEC);
	fcntl(master2slave[0], F_SETFD, FD_CLOEXEC);
	fcntl(master2slave[1], F_SETFD, FD_CLOEXEC);

	slave_out = ILibProcessPipe_Pipe_CreateFromExistingWithExtraMemory(processPipeMgr, slave2master[0], 3 * sizeof(void*));	
	((void**)ILibMemory_Extra(slave_out))[0] = writeHandler;
	((void**)ILibMemory_Extra(slave_out))[1] = reserved;
	((void**)ILibMemory_Extra(slave_out))[2] = ((ILibChain_Link*)processPipeMgr)->ParentChain;

	UNREFERENCED_PARAMETER(r);
	do
	{
		g_slavekvm = fork();
		if (g_slavekvm == -1 && paused == 0) sleep(2); // If we can't launch the child process, retry in a little while.
	}
	while (g_slavekvm == -1 && paused == 0 && ++count < 10);
	if (g_slavekvm == -1) return(NULL);

	if (g_slavekvm == 0) //slave
	{
		close(slave2master[0]);
		close(master2slave[1]);

		if (SLAVELOG != 0) { logFile = fopen("/tmp/slave", "w"); }
		if (uid != 0) { ignore_result(setuid(uid)); }

		if (g_ILibCrashDump_path != NULL)
		{
#if !defined(_FREEBSD)
			prctl(PR_SET_DUMPABLE, 1);
			if (logFile) { fprintf(logFile, "SLAVE/KVM DUMPABLE: %s\n", prctl(PR_GET_DUMPABLE, 0)?"YES":"NO"); fflush(logFile); }
#endif
		}
		else
		{
			if (logFile) { fprintf(logFile, "SLAVE/KVM CoreDumps DISABLED\n"); fflush(logFile); }
		}


		//fprintf(logFile, "Starting kvm_server_mainloop\n");
		if (authToken != NULL) { setenv("XAUTHORITY", authToken, 1); }
		if (dispid != NULL) { setenv("DISPLAY", dispid, 1); }
		if (pipewire_node > 0)
		{
			char pw_buf[16];
			snprintf(pw_buf, 16, "%d", pipewire_node);
			setenv("MESH_PIPEWIRE_NODE", pw_buf, 1);
		}

		kvm_server_mainloop((void*)0);
		exit(0);
		return(NULL);
	}
	else 
	{ //master
		close(slave2master[1]);
		close(master2slave[0]);
		logFile = fopen("/tmp/master", "w");
		char tmp[255];
		sprintf_s(tmp, sizeof(tmp), "Child KVM (pid=%d)", g_slavekvm);

		// We will asyncronously read from the pipe, so we can just return
		ILibProcessPipe_Pipe_AddPipeReadHandler(slave_out, 65535, kvm_relay_readSink);
		ILibProcessPipe_Pipe_SetBrokenPipeHandler(slave_out, kvm_relay_brokenPipeSink);
		ILibProcessPipe_Pipe_ResetMetadata(slave_out, tmp);
		return(slave_out);
	}
}


// Setup the KVM session. Return 1 if ok, 0 if it could not be setup.
void* kvm_relay_setup(void *processPipeMgr, ILibKVM_WriteHandler writeHandler, void *reserved, int uid, char *authToken, char *dispid, int pipewire_node)
{
	if (kvmthread != (pthread_t)NULL || g_slavekvm != 0) return 0;
	g_restartcount = 0;
	return kvm_relay_restart(1, processPipeMgr, writeHandler, reserved, uid, authToken, dispid, pipewire_node);
}

// Force a KVM reset & refresh
void kvm_relay_reset()
{
	char buffer[4];
	((unsigned short*)buffer)[0] = (unsigned short)htons((unsigned short)MNG_KVM_REFRESH);	// Write the type
	((unsigned short*)buffer)[1] = (unsigned short)htons((unsigned short)4);				// Write the size
	kvm_relay_feeddata(buffer, 4);
}

// Clean up the KVM session.
void kvm_cleanup()
{
	int code;
	g_shutdown = 1;

	if (master2slave[1] != 0 && g_slavekvm != 0) 
	{ 
		kill(g_slavekvm, SIGTERM); 
		waitpid(g_slavekvm, &code, 0);
		g_slavekvm = 0; 
	}
	g_totalRestartCount = 0;
}
